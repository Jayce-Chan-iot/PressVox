#include "app_config.h"
#include "board_pins.h"
#include "ring_buffer.h"
#include "wifi_mgr.h"
#include "led.h"
#include "button.h"
#include "es8311_audio.h"
#include "ws_client.h"
#include "lcd.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

static const char *TAG = "pressvox";

// Ring buffer storage
static uint8_t ring_buf_storage[AUDIO_BYTES_PER_FRAME * RING_BUF_FRAMES];
static RingBuffer s_ring_buf;

// Queues
static QueueHandle_t cmd_queue;
static QueueHandle_t led_queue;
static QueueHandle_t lcd_queue;

// Audio frame callback: write PCM to ring buffer
static void audio_frame_cb(const uint8_t *pcm, int len, void *user_data) {
    rb_write(&s_ring_buf, pcm, len);
}

// Audio read callback for WS task: read PCM from ring buffer
static int ws_audio_read(uint8_t *buf, int max_len) {
    if (rb_read_exact(&s_ring_buf, buf, max_len)) {
        return max_len;
    }
    return 0;
}

// Audio reset callback for cancel: discard ring buffer
static void rb_reset_wrapper(void) {
    rb_reset(&s_ring_buf);
}

// LED control task: receives led_event_t from WS task, drives led
static void led_ctrl_task(void *arg) {
    while (1) {
        led_event_t evt;
        if (xQueueReceive(led_queue, &evt, portMAX_DELAY) == pdTRUE) {
            switch (evt) {
            case LED_SET_IDLE:            led_set_mode(LED_IDLE);            break;
            case LED_SET_RECORDING:       led_set_mode(LED_RECORDING);       break;
            case LED_SET_TRANSCRIBING:    led_set_mode(LED_TRANSCRIBING);    break;
            case LED_SET_ERROR:           led_set_mode(LED_ERROR);           break;
            case LED_SET_WIFI_CONNECTING: led_set_mode(LED_WIFI_CONNECTING); break;
            case LED_SET_DISCONNECTED:    led_set_mode(LED_DISCONNECTED);    break;
            }
        }
    }
}

void app_main(void) {
    ESP_LOGI(TAG, "=== PressVox ESP32-S3 Firmware v1.0 ===");

    // 1. NVS
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    // 2. Hardware basics
    led_init();
    led_set_mode(LED_WIFI_CONNECTING);
    rb_init(&s_ring_buf, ring_buf_storage, sizeof(ring_buf_storage));

    // 3. Queues
    cmd_queue = xQueueCreate(10, sizeof(cmd_event_t));
    led_queue = xQueueCreate(10, sizeof(led_event_t));
    lcd_queue = xQueueCreate(10, sizeof(lcd_update_t));

    // 4. LED visual task
    xTaskCreate(led_task, "led_task", 2048, NULL, 5, NULL);
    xTaskCreate(led_ctrl_task, "led_ctrl", 2048, NULL, 5, NULL);

    // 5. WiFi
    wifi_init_sta();
    ret = wifi_wait_connected(30000);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "WiFi connection timeout, restarting...");
        esp_restart();
    }
    led_set_mode(LED_IDLE);

    // 6. LCD + LVGL
    lcd_init(lcd_queue);
    xTaskCreate(lcd_task, "lcd_task", 8192, NULL, 4, NULL);

    // 7. ES8311 audio
    es8311_init(audio_frame_cb, NULL);

    // 8. Button
    button_init(cmd_queue);

    // 9. WebSocket client
    ws_client_init(ws_audio_read, rb_reset_wrapper, cmd_queue, led_queue, lcd_queue);

    // 10. Create tasks
    // Audio capture task: reads I2S DMA → ring buffer every 20ms
    xTaskCreate(audio_capture_task, "audio_cap", 4096, NULL, 10, NULL);

    // Button task: scans GPIO, detects press patterns
    xTaskCreate(button_task, "button", 3072, NULL, 5, NULL);

    // WebSocket task: connects, handles protocol, sends audio frames
    xTaskCreate(ws_client_task, "ws_client", 8192, NULL, 5, NULL);

    ESP_LOGI(TAG, "All tasks started. Ready.");
}
