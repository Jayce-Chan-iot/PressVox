#include "button.h"
#include "ws_client.h"
#include "board_pins.h"
#include "app_config.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

static const char *TAG = "button";
static QueueHandle_t s_cmd_queue = NULL;
static volatile uint32_t s_last_press_us = 0;
static volatile uint32_t s_last_release_us = 0;
static volatile bool s_pressed = false;
static volatile bool s_pending_double = false;

static void IRAM_ATTR isr_handler(void *arg) {
    uint32_t now = (uint32_t)esp_timer_get_time();  // lower 32 bits, wraps ~71 min
    int level = gpio_get_level(BUTTON_IO);

    if (level == 0) {  // pressed (active low)
        s_pressed = true;
        s_last_press_us = now;
    } else {           // released
        s_pressed = false;
        s_last_release_us = now;
    }
}

void button_init(QueueHandle_t cmd_queue) {
    s_cmd_queue = cmd_queue;

    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << BUTTON_IO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_ANYEDGE,
    };
    gpio_config(&cfg);
    gpio_install_isr_service(0);
    gpio_isr_handler_add(BUTTON_IO, isr_handler, NULL);
    ESP_LOGI(TAG, "Button initialized on GPIO %d", BUTTON_IO);
}

void button_task(void *arg) {
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10));  // 10ms polling for debounce

        if (s_pressed) continue;  // wait for release to detect event

        // Check for a completed press-release cycle
        uint32_t press_time = s_last_press_us;
        uint32_t release_time = s_last_release_us;
        if (release_time <= press_time) continue;  // no new release event

        uint32_t duration_ms = (release_time - press_time) / 1000;

        // Reset to avoid re-processing the same event
        s_last_release_us = 0;
        s_last_press_us = 0;

        // Debounce: ignore very short presses
        if (duration_ms < BTN_DEBOUNCE_MS) continue;

        btn_event_t evt;
        if (duration_ms >= BTN_LONG_PRESS_MS) {
            evt = BTN_EVT_LONG;
            ESP_LOGI(TAG, "LONG press (%lu ms)", duration_ms);
        } else if (s_pending_double) {
            // Second press within double-click window
            evt = BTN_EVT_DOUBLE;
            s_pending_double = false;
            ESP_LOGI(TAG, "DOUBLE click");
        } else {
            // Single press — wait to see if double-click follows
            s_pending_double = true;
            vTaskDelay(pdMS_TO_TICKS(BTN_DOUBLE_MS));
            if (s_pending_double) {
                s_pending_double = false;
                evt = BTN_EVT_SHORT;
                ESP_LOGI(TAG, "SHORT press (%lu ms)", duration_ms);
            } else {
                continue;  // was a double-click, handled above
            }
        }

        // Map button event → command event
        cmd_event_t cmd;
        switch (evt) {
        case BTN_EVT_SHORT:  cmd = CMD_START;  break;
        case BTN_EVT_DOUBLE: cmd = CMD_AGENT;  break;
        case BTN_EVT_LONG:   cmd = CMD_CANCEL; break;
        default:             continue;
        }
        xQueueSend(s_cmd_queue, &cmd, 0);
    }
}
