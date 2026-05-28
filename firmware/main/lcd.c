#include "lcd.h"
#include "board_pins.h"
#include "app_config.h"
#include "ws_client.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "lvgl.h"
#include "lcd_ui.h"

static const char *TAG = "lcd";
static QueueHandle_t s_lcd_queue = NULL;

#define LCD_H_RES 240
#define LCD_V_RES 240
#define LVGL_BUF_LINES 20
#define LVGL_TICK_MS 5

static spi_device_handle_t s_spi;

// ---------------------------------------------------------------------------
// SPI helpers
// ---------------------------------------------------------------------------
static inline void lcd_cs_low(void)  { gpio_set_level(DISPLAY_CS_IO, 0); }
static inline void lcd_cs_high(void) { gpio_set_level(DISPLAY_CS_IO, 1); }
static inline void lcd_dc_cmd(void)  { gpio_set_level(DISPLAY_DC_IO, 0); }
static inline void lcd_dc_data(void) { gpio_set_level(DISPLAY_DC_IO, 1); }

static void lcd_spi_send(const uint8_t *data, size_t len) {
    spi_transaction_t t = {
        .length = len * 8,
        .tx_buffer = data,
    };
    spi_device_transmit(s_spi, &t);
}

static void lcd_send_cmd(uint8_t cmd) {
    lcd_dc_cmd();
    lcd_cs_low();
    lcd_spi_send(&cmd, 1);
    lcd_cs_high();
}

static void lcd_send_data(const uint8_t *data, size_t len) {
    lcd_dc_data();
    lcd_cs_low();
    lcd_spi_send(data, len);
    lcd_cs_high();
}

static void lcd_send_byte(uint8_t byte) {
    lcd_send_data(&byte, 1);
}

// ---------------------------------------------------------------------------
// GC9A01 hardware init sequence
// ---------------------------------------------------------------------------
static void lcd_set_window(uint16_t xs, uint16_t ys, uint16_t xe, uint16_t ye) {
    lcd_send_cmd(0x2A);
    lcd_send_byte(xs >> 8);
    lcd_send_byte(xs & 0xFF);
    lcd_send_byte(xe >> 8);
    lcd_send_byte(xe & 0xFF);

    lcd_send_cmd(0x2B);
    lcd_send_byte(ys >> 8);
    lcd_send_byte(ys & 0xFF);
    lcd_send_byte(ye >> 8);
    lcd_send_byte(ye & 0xFF);

    lcd_send_cmd(0x2C);
}

static void lcd_gc9a01_init(void) {
    // Hardware reset
    gpio_set_level(DISPLAY_RST_IO, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(DISPLAY_RST_IO, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(DISPLAY_RST_IO, 1);
    vTaskDelay(pdMS_TO_TICKS(120));

    // Inter register enable 1 & 2
    lcd_send_cmd(0xFE);
    lcd_send_cmd(0xEF);

    // TE: scan frame sync
    lcd_send_cmd(0x35); lcd_send_byte(0x00);

    // Frame rate = 60Hz
    lcd_send_cmd(0xE8); lcd_send_byte(0x12); lcd_send_byte(0x00);

    // Power control
    lcd_send_cmd(0x64); lcd_send_byte(0x03);
    lcd_send_cmd(0x65); lcd_send_byte(0x06);
    lcd_send_cmd(0x66); lcd_send_byte(0x07);
    lcd_send_cmd(0x67); lcd_send_byte(0x20);
    lcd_send_cmd(0x68); lcd_send_byte(0x0D);

    // Pixel format: 16-bit RGB565
    lcd_send_cmd(0x3A); lcd_send_byte(0x05);

    // Memory access control
    lcd_send_cmd(0x36); lcd_send_byte(0x00);

    // Gamma
    lcd_send_cmd(0x26); lcd_send_byte(0x01);

    // Brightness
    lcd_send_cmd(0x51); lcd_send_byte(0xFF);

    // Display inversion on (per GC9A01 datasheet suggestion)
    lcd_send_cmd(0x21);

    // Sleep out
    lcd_send_cmd(0x11);
    vTaskDelay(pdMS_TO_TICKS(120));

    // Display on
    lcd_send_cmd(0x29);
    vTaskDelay(pdMS_TO_TICKS(20));

    ESP_LOGI(TAG, "GC9A01 init complete");
}

// ---------------------------------------------------------------------------
// Backlight PWM
// ---------------------------------------------------------------------------
static void lcd_backlight_init(void) {
    ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&timer);

    ledc_channel_config_t ch = {
        .gpio_num = DISPLAY_BL_IO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .duty = 512,  // 50%
        .hpoint = 0,
    };
    ledc_channel_config(&ch);
    ESP_LOGI(TAG, "Backlight PWM on GPIO %d", DISPLAY_BL_IO);
}

// ---------------------------------------------------------------------------
// LVGL display flush callback
// ---------------------------------------------------------------------------
static void lcd_lvgl_flush_cb(lv_display_t *disp, const lv_area_t *area,
                               uint8_t *px_map) {
    uint16_t w = area->x2 - area->x1 + 1;
    uint16_t h = area->y2 - area->y1 + 1;

    lcd_set_window(area->x1, area->y1, area->x2, area->y2);

    lcd_dc_data();
    lcd_cs_low();

    // SPI max transaction is 4092 bytes; chunk if needed
    size_t total = (size_t)w * h * 2;
    size_t offset = 0;
    while (offset < total) {
        size_t chunk = total - offset;
        if (chunk > 4092) chunk = 4092;
        lcd_spi_send(px_map + offset, chunk);
        offset += chunk;
    }

    lcd_cs_high();
    lv_display_flush_ready(disp);
}

// ---------------------------------------------------------------------------
// FreeRTOS tick source for LVGL
// ---------------------------------------------------------------------------
static void lvgl_tick_timer_cb(TimerHandle_t unused) {
    lv_tick_inc(LVGL_TICK_MS);
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------
void lcd_init(QueueHandle_t lcd_queue) {
    s_lcd_queue = lcd_queue;

    // 1. GPIO: CS, DC, RST
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << DISPLAY_CS_IO) | (1ULL << DISPLAY_DC_IO)
                      | (1ULL << DISPLAY_RST_IO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
    lcd_cs_high();

    // 2. SPI bus
    spi_bus_config_t bus = {
        .mosi_io_num = DISPLAY_MOSI_IO,
        .miso_io_num = -1,  // no read
        .sclk_io_num = DISPLAY_SCLK_IO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4092,
    };
    spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);

    // 3. SPI device
    spi_device_interface_config_t dev = {
        .mode = 0,
        .clock_speed_hz = 40 * 1000 * 1000,  // 40 MHz
        .spics_io_num = -1,  // manual CS
        .queue_size = 1,
    };
    spi_bus_add_device(SPI2_HOST, &dev, &s_spi);

    // 4. GC9A01 init
    lcd_gc9a01_init();

    // 5. Backlight
    lcd_backlight_init();

    // 6. LVGL init
    lv_init();

    // 7. Display
    static uint8_t lvgl_buf[LCD_H_RES * LVGL_BUF_LINES * 2];  // RGB565
    lv_display_t *disp = lv_display_create(LCD_H_RES, LCD_V_RES);
    lv_display_set_flush_cb(disp, lcd_lvgl_flush_cb);
    lv_display_set_buffers(disp, lvgl_buf, NULL, sizeof(lvgl_buf),
                           LV_DISPLAY_RENDER_MODE_PARTIAL);

    // 8. Tick source
    TimerHandle_t tick_timer = xTimerCreate(
        "lvgl_tick", pdMS_TO_TICKS(LVGL_TICK_MS), pdTRUE, NULL,
        lvgl_tick_timer_cb);
    xTimerStart(tick_timer, 0);

    // 9. Default theme
    lv_theme_default_init(disp, lv_palette_main(LV_PALETTE_BLUE),
                          lv_palette_main(LV_PALETTE_GREEN),
                          false, LV_FONT_DEFAULT);

    // 10. UI
    lcd_ui_init();

    ESP_LOGI(TAG, "LCD + LVGL ready");
}

void lcd_task(void *arg) {
    while (1) {
        // Process LCD update queue (non-blocking)
        lcd_update_t upd;
        while (xQueueReceive(s_lcd_queue, &upd, 0) == pdTRUE) {
            switch (upd.type) {
            case LCD_UPDATE_WINDOW:
                lcd_ui_update_window(upd.window_name);
                break;
            case LCD_UPDATE_TOKENS:
                lcd_ui_update_tokens(upd.tokens.session_total,
                                     upd.tokens.daily_total,
                                     upd.tokens.daily_limit);
                break;
            }
        }

        // LVGL timer handler (call every ~5ms)
        uint32_t delay = lv_timer_handler();
        if (delay > 100) delay = 100;
        if (delay < 1)  delay = 1;
        vTaskDelay(pdMS_TO_TICKS(delay));
    }
}
