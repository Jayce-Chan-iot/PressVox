#include "lcd.h"
#include "board_pins.h"
#include "app_config.h"
#include "ws_client.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_gc9a01.h"
#include "esp_lvgl_port.h"
#include "lvgl.h"
#include "lcd_ui.h"

static const char *TAG = "lcd";
static QueueHandle_t s_lcd_queue = NULL;

#define LCD_H_RES 240
#define LCD_V_RES 240
#define LCD_SPI_HOST      SPI3_HOST  /* Xiaozhi uses SPI3 to avoid PSRAM/DMA conflicts */
#define LCD_PCLK_HZ       (40 * 1000 * 1000)
#define LVGL_BUF_LINES    20

static esp_lcd_panel_io_handle_t s_panel_io = NULL;
static esp_lcd_panel_handle_t    s_panel    = NULL;

// ============================================================================
// Backlight — 25kHz PWM (matches xiaozhi: avoids inductor whine)
// ============================================================================
static void lcd_backlight_init(void) {
    ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 25000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));

    ledc_channel_config_t ch = {
        .gpio_num = DISPLAY_BL_IO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .duty = 1023,  // 100% brightness
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&ch));
    ESP_LOGI(TAG, "Backlight PWM on GPIO %d @ 25kHz", DISPLAY_BL_IO);
}

// ============================================================================
// GC9A01 panel init via esp_lcd framework (matches xiaozhi)
// ============================================================================
static void lcd_panel_init(void) {
    // 1. SPI bus — SPI3_HOST like xiaozhi
    ESP_LOGI(TAG, "Initialize SPI bus (SPI3_HOST)");
    spi_bus_config_t buscfg = {
        .mosi_io_num = DISPLAY_MOSI_IO,
        .miso_io_num = -1,
        .sclk_io_num = DISPLAY_SCLK_IO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_H_RES * LCD_V_RES * sizeof(uint16_t),
    };
    ESP_ERROR_CHECK(spi_bus_initialize(LCD_SPI_HOST, &buscfg, SPI_DMA_CH_AUTO));

    // 2. Panel IO (SPI transport)
    ESP_LOGI(TAG, "Install panel IO (SPI mode 0, %d MHz)", LCD_PCLK_HZ / 1000000);
    esp_lcd_panel_io_spi_config_t io_config = {
        .cs_gpio_num = DISPLAY_CS_IO,
        .dc_gpio_num = DISPLAY_DC_IO,
        .spi_mode = 0,
        .pclk_hz = LCD_PCLK_HZ,
        .trans_queue_depth = 1,
        .on_color_trans_done = NULL,
        .user_ctx = NULL,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .flags = {
            .dc_low_on_data = 0,
            .octal_mode = 0,
            .quad_mode = 0,
            .sio_mode = 0,
            .lsb_first = 0,
            .cs_high_active = 0,
        },
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(LCD_SPI_HOST, &io_config, &s_panel_io));

    // 3. GC9A01 panel driver — BGR endian like xiaozhi
    ESP_LOGI(TAG, "Install GC9A01 panel driver (BGR endian, mirror_x=true)");
    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = DISPLAY_RST_IO,
        .rgb_endian = LCD_RGB_ENDIAN_BGR,
        .bits_per_pixel = 16,
        .flags = {
            .reset_active_high = 0,
        },
        .vendor_config = NULL,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_gc9a01(s_panel_io, &panel_config, &s_panel));

    // 4. Init sequence — mirror xiaozhi order
    ESP_ERROR_CHECK(esp_lcd_panel_reset(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(s_panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(s_panel, true, false));

    // 5. Draw white screen before turning on (prevents random-data flash)
    uint16_t *white_buf = heap_caps_malloc(LCD_H_RES * sizeof(uint16_t), MALLOC_CAP_DMA);
    if (white_buf) {
        memset(white_buf, 0xFF, LCD_H_RES * sizeof(uint16_t));
        for (int y = 0; y < LCD_V_RES; y++) {
            esp_lcd_panel_draw_bitmap(s_panel, 0, y, LCD_H_RES, y + 1, white_buf);
        }
        free(white_buf);
    }

    // 6. Turn display on
    esp_err_t err = esp_lcd_panel_disp_on_off(s_panel, true);
    if (err == ESP_ERR_NOT_SUPPORTED) {
        ESP_LOGW(TAG, "Panel does not support disp_on_off; assuming ON");
    } else {
        ESP_ERROR_CHECK(err);
    }

    ESP_LOGI(TAG, "GC9A01 panel ready");
}

// ============================================================================
// LVGL port init — matches xiaozhi SpiLcdDisplay constructor
// ============================================================================
static void lvgl_port_setup(void) {
    ESP_LOGI(TAG, "Initialize LVGL core");
    lv_init();

    ESP_LOGI(TAG, "Initialize LVGL port (tasks, mutex, DMA)");
    lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    port_cfg.task_priority = 1;
#if CONFIG_SOC_CPU_CORES_NUM > 1
    port_cfg.task_affinity = 1;
#endif
    ESP_ERROR_CHECK(lvgl_port_init(&port_cfg));

    ESP_LOGI(TAG, "Add display to LVGL port (swap_bytes=1, buff_dma=1)");
    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = s_panel_io,
        .panel_handle = s_panel,
        .control_handle = NULL,
        .buffer_size = (uint32_t)(LCD_H_RES * LVGL_BUF_LINES),
        .double_buffer = false,
        .trans_size = 0,
        .hres = LCD_H_RES,
        .vres = LCD_V_RES,
        .monochrome = false,
        .rotation = {
            .swap_xy = false,
            .mirror_x = true,
            .mirror_y = false,
        },
        .color_format = LV_COLOR_FORMAT_RGB565,
        .flags = {
            .buff_dma = 1,
            .buff_spiram = 0,
            .sw_rotate = 0,
            .swap_bytes = 1,
            .full_refresh = 0,
            .direct_mode = 0,
        },
    };

    lv_display_t *disp = lvgl_port_add_disp(&disp_cfg);
    if (disp == NULL) {
        ESP_LOGE(TAG, "lvgl_port_add_disp failed");
        abort();
    }

    // Theme: set screen bg in lcd_ui_init instead of lv_theme_default_init,
    // which is too heavy and triggers WDT when called from app_main task.
    lv_display_set_default(disp);
    ESP_LOGI(TAG, "LVGL port ready");
}

// ============================================================================
// Public API
// ============================================================================
void lcd_init(QueueHandle_t lcd_queue) {
    s_lcd_queue = lcd_queue;

    // Order matches xiaozhi: SPI → Panel → Backlight → LVGL port → UI
    lcd_panel_init();
    lcd_backlight_init();
    lvgl_port_setup();

    // Create UI widgets (must hold LVGL lock since lvgl_port task is running)
    if (lvgl_port_lock(-1)) {
        lcd_ui_init();
        lvgl_port_unlock();
    } else {
        ESP_LOGE(TAG, "Failed to acquire LVGL lock for UI init");
    }

    ESP_LOGI(TAG, "LCD + LVGL fully initialized");
}

void lcd_task(void *arg) {
    while (1) {
        // Process LCD update queue (non-blocking poll)
        lcd_update_t upd;
        while (xQueueReceive(s_lcd_queue, &upd, 0) == pdTRUE) {
            // Lock LVGL before touching widgets (lvgl_port owns the LVGL task)
            if (lvgl_port_lock(pdMS_TO_TICKS(100))) {
                switch (upd.type) {
                case LCD_UPDATE_WINDOW:
                    lcd_ui_update_window(upd.window_name);
                    break;
                case LCD_UPDATE_TOKENS:
                    lcd_ui_update_tokens(upd.tokens.session_total,
                                         upd.tokens.daily_total,
                                         upd.tokens.daily_limit);
                    break;
                case LCD_UPDATE_RECORDING:
                    lcd_ui_set_recording(upd.recording);
                    break;
                }
                lvgl_port_unlock();
            }
        }

        // lvgl_port task handles lv_timer_handler(); we just poll the queue
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
