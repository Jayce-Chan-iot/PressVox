#include "led.h"
#include "board_pins.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

static const char *TAG = "led";
static led_mode_t current_mode = LED_OFF;
static bool led_state = false;

static void led_on(void) {
    gpio_set_level(LED_IO, 1);
    led_state = true;
}

static void led_off(void) {
    gpio_set_level(LED_IO, 0);
    led_state = false;
}

static void led_toggle(void) {
    if (led_state) {
        led_off();
    } else {
        led_on();
    }
}

void led_init(void) {
    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << LED_IO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&cfg);
    led_off();
    ESP_LOGI(TAG, "LED initialized on GPIO %d", LED_IO);
}

void led_set_mode(led_mode_t mode) {
    current_mode = mode;
}

void led_task(void *arg) {
    while (1) {
        switch (current_mode) {
        case LED_OFF:
            led_off();
            vTaskDelay(pdMS_TO_TICKS(100));
            break;

        case LED_IDLE:
            led_toggle();
            vTaskDelay(pdMS_TO_TICKS(500));  // 1Hz
            break;

        case LED_WIFI_CONNECTING:
            led_toggle();
            vTaskDelay(pdMS_TO_TICKS(166));  // ~3Hz
            break;

        case LED_RECORDING:
            led_on();
            vTaskDelay(pdMS_TO_TICKS(100));
            break;

        case LED_TRANSCRIBING:
            // Double blink: on-off-on-off-pause
            led_on();
            vTaskDelay(pdMS_TO_TICKS(100));
            led_off();
            vTaskDelay(pdMS_TO_TICKS(100));
            led_on();
            vTaskDelay(pdMS_TO_TICKS(100));
            led_off();
            vTaskDelay(pdMS_TO_TICKS(700));
            break;

        case LED_ERROR:
            for (int i = 0; i < 5; i++) {
                led_on();
                vTaskDelay(pdMS_TO_TICKS(50));
                led_off();
                vTaskDelay(pdMS_TO_TICKS(50));
            }
            led_set_mode(LED_IDLE);  // auto-recover
            break;

        case LED_DISCONNECTED:
            led_off();
            vTaskDelay(pdMS_TO_TICKS(2000));
            led_on();
            vTaskDelay(pdMS_TO_TICKS(100));
            led_off();
            break;
        }
    }
}
