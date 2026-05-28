# PressVox ESP32-S3 固件 MVP 实施计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 基于 Moji 小智衍生版 (ESP32-S3 + ES8311) 实现语音输入器固件，跑通"按键→I2S采集→WebSocket推流→服务端流式转写"闭环。

**Architecture:** ESP-IDF 项目，3 个 FreeRTOS 任务 (button/audio/ws) + 1 个 Wi-Fi 定时器。ES8311 通过 `esp_codec_dev` 组件管理，I2S DMA 采集到 Ring Buffer，WS Task 组装 binary 帧发送给服务端。

**Tech Stack:** ESP-IDF v5.x, C, esp_codec_dev component, esp_websocket_client, FreeRTOS

---

### Task 1: 项目脚手架

**Files:**
- Create: `firmware/CMakeLists.txt`
- Create: `firmware/main/CMakeLists.txt`
- Create: `firmware/main/board_pins.h`
- Create: `firmware/main/app_config.h`
- Create: `firmware/sdkconfig.defaults`

- [ ] **Step 1: 创建 ESP-IDF 项目目录结构**

```bash
cd d:/Claude\ code-proj/PressVox
mkdir -p firmware/main
```

- [ ] **Step 2: 编写 firmware/CMakeLists.txt**

```cmake
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(PressVox-esp32s3)
```

- [ ] **Step 3: 编写 firmware/main/CMakeLists.txt**

```cmake
idf_component_register(
    SRCS
        "main.c"
        "board_pins.h"
        "app_config.h"
        "ring_buffer.c"
        "wifi_mgr.c"
        "led.c"
        "button.c"
        "es8311_audio.c"
        "ws_client.c"
    INCLUDE_DIRS "."
    REQUIRES nvs_flash esp_wifi esp_websocket_client driver json
)
```

> 注意：每次添加新的 .c 文件后需要在 CMakeLists.txt 的 SRCS 中追加。本节只列出初始文件，后续 Task 创建新文件时一并更新。

- [ ] **Step 4: 编写 firmware/main/board_pins.h — 所有 GPIO 宏定义**

```c
#ifndef BOARD_PINS_H
#define BOARD_PINS_H

#include "driver/gpio.h"

// I2C - ES8311 control
#define I2C_SCL_IO          GPIO_NUM_4
#define I2C_SDA_IO          GPIO_NUM_5
#define I2C_PORT            I2C_NUM_0
#define ES8311_I2C_ADDR     0x18

// I2S - Audio data
#define I2S_MCLK_IO         GPIO_NUM_6
#define I2S_WS_IO           GPIO_NUM_12
#define I2S_BCLK_IO         GPIO_NUM_14
#define I2S_DIN_IO          GPIO_NUM_13   // ES8311 ADC → ESP32
#define I2S_DOUT_IO         GPIO_NUM_11   // ESP32 → ES8311 DAC (MVP unused)

// Amplifier (disabled for MVP)
#define PA_CTRL_IO          GPIO_NUM_9

// Button
#define BUTTON_IO           GPIO_NUM_0    // BOOT button, external pull-up

// LED
#define LED_IO              GPIO_NUM_21   // White LED, active high

// Display (not used in MVP)
#define DISPLAY_BL_IO       GPIO_NUM_3
#define DISPLAY_SCLK_IO     GPIO_NUM_16
#define DISPLAY_MOSI_IO     GPIO_NUM_17
#define DISPLAY_CS_IO       GPIO_NUM_15
#define DISPLAY_DC_IO       GPIO_NUM_7
#define DISPLAY_RST_IO      GPIO_NUM_18

#endif
```

- [ ] **Step 5: 编写 firmware/main/app_config.h — 硬编码配置**

```c
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

// Wi-Fi credentials (hardcoded for MVP)
#define WIFI_SSID           "YOUR_WIFI_SSID"
#define WIFI_PASSWORD       "YOUR_WIFI_PASSWORD"

// Server address
#define WS_SERVER_IP        "192.168.1.100"   // Replace with your PC IP
#define WS_SERVER_PORT      8765
#define WS_SERVER_PATH      "/ws"

// Audio parameters (must match protocol.md)
#define AUDIO_SAMPLE_RATE   16000
#define AUDIO_BIT_DEPTH     16
#define AUDIO_CHANNELS      1
#define AUDIO_FRAME_MS      20
#define AUDIO_SAMPLES_PER_FRAME  (AUDIO_SAMPLE_RATE * AUDIO_FRAME_MS / 1000)  // 320
#define AUDIO_BYTES_PER_FRAME    (AUDIO_SAMPLES_PER_FRAME * (AUDIO_BIT_DEPTH / 8)) // 640

// Ring buffer: 10 frames = 200ms audio
#define RING_BUF_FRAMES     10

// Button timing (ms)
#define BTN_DEBOUNCE_MS     50
#define BTN_DOUBLE_MS       500
#define BTN_LONG_PRESS_MS   2000

#endif
```

- [ ] **Step 6: 编写 firmware/sdkconfig.defaults**

```
CONFIG_FREERTOS_UNICORE=n
CONFIG_SPIRAM=y
CONFIG_SPIRAM_USE_CAPS_ALLOC=y
CONFIG_I2S_ISR_IRAM_SAFE=y
CONFIG_ESP_TASK_WDT_TIMEOUT_S=10
CONFIG_ESP_MAIN_TASK_STACK_SIZE=4096
CONFIG_ESP_WIFI_STATIC_RX_BUFFER_NUM=6
CONFIG_ESP_WIFI_DYNAMIC_RX_BUFFER_NUM=16
CONFIG_LWIP_MAX_SOCKETS=8
```

- [ ] **Step 7: 设置目标芯片并编译验证**

```bash
cd firmware
idf.py set-target esp32s3
idf.py build
```

Expected: 编译报错（找不到 main.c 等源文件），但项目结构正确，CMake 配置阶段通过。

---

### Task 2: Ring Buffer

**Files:**
- Create: `firmware/main/ring_buffer.c`
- Create: `firmware/main/ring_buffer.h`
- Modify: `firmware/main/CMakeLists.txt` (verify ring_buffer.c is in SRCS)

- [ ] **Step 1: 编写 ring_buffer.h**

```c
#ifndef RING_BUFFER_H
#define RING_BUFFER_H

#include <stdint.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"

typedef struct {
    uint8_t *buf;
    int capacity;
    int head;    // write position
    int tail;    // read position
    int count;   // available bytes
    portMUX_TYPE lock;
} RingBuffer;

void rb_init(RingBuffer *rb, uint8_t *storage, int capacity);
bool rb_write(RingBuffer *rb, const uint8_t *data, int len);
bool rb_read_exact(RingBuffer *rb, uint8_t *out, int len);
int  rb_available(RingBuffer *rb);
void rb_reset(RingBuffer *rb);

#endif
```

- [ ] **Step 2: 编写 ring_buffer.c**

```c
#include "ring_buffer.h"
#include <string.h>
#include "esp_log.h"

static const char *TAG = "ringbuf";

void rb_init(RingBuffer *rb, uint8_t *storage, int capacity) {
    rb->buf = storage;
    rb->capacity = capacity;
    rb->head = 0;
    rb->tail = 0;
    rb->count = 0;
    rb->lock = (portMUX_TYPE)portMUX_INITIALIZER_UNLOCKED;
}

bool rb_write(RingBuffer *rb, const uint8_t *data, int len) {
    portENTER_CRITICAL(&rb->lock);
    bool ok = false;
    if (rb->capacity - rb->count >= len) {
        for (int i = 0; i < len; i++) {
            rb->buf[rb->head] = data[i];
            rb->head = (rb->head + 1) % rb->capacity;
        }
        rb->count += len;
        ok = true;
    } else {
        ESP_LOGW(TAG, "buffer overflow: have=%d need=%d", rb->capacity - rb->count, len);
    }
    portEXIT_CRITICAL(&rb->lock);
    return ok;
}

bool rb_read_exact(RingBuffer *rb, uint8_t *out, int len) {
    portENTER_CRITICAL(&rb->lock);
    bool ok = false;
    if (rb->count >= len) {
        for (int i = 0; i < len; i++) {
            out[i] = rb->buf[rb->tail];
            rb->tail = (rb->tail + 1) % rb->capacity;
        }
        rb->count -= len;
        ok = true;
    }
    portEXIT_CRITICAL(&rb->lock);
    return ok;
}

int rb_available(RingBuffer *rb) {
    portENTER_CRITICAL(&rb->lock);
    int c = rb->count;
    portEXIT_CRITICAL(&rb->lock);
    return c;
}

void rb_reset(RingBuffer *rb) {
    portENTER_CRITICAL(&rb->lock);
    rb->head = 0;
    rb->tail = 0;
    rb->count = 0;
    portEXIT_CRITICAL(&rb->lock);
}
```

- [ ] **Step 3: 编译验证**

```bash
cd firmware && idf.py build
```

Expected: main.c 未定义但各模块编译通过（在 Task 9 创建 main.c 之前会有链接错误，属正常）。

---

### Task 3: Wi-Fi Manager

**Files:**
- Create: `firmware/main/wifi_mgr.c`
- Create: `firmware/main/wifi_mgr.h`
- Modify: `firmware/main/CMakeLists.txt` (add wifi_mgr.c to SRCS)

- [ ] **Step 1: 编写 wifi_mgr.h**

```c
#ifndef WIFI_MGR_H
#define WIFI_MGR_H

#include <stdbool.h>
#include "esp_err.h"

void wifi_init_sta(void);
bool wifi_is_connected(void);
esp_err_t wifi_wait_connected(int timeout_ms);

#endif
```

- [ ] **Step 2: 编写 wifi_mgr.c**

```c
#include "wifi_mgr.h"
#include "app_config.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include "nvs_flash.h"

static const char *TAG = "wifi";
static EventGroupHandle_t s_wifi_event_group;
#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1

static void event_handler(void *arg, esp_event_base_t base,
                          int32_t id, void *data) {
    if (base == WIFI_EVENT) {
        if (id == WIFI_EVENT_STA_START) {
            esp_wifi_connect();
        } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
            ESP_LOGW(TAG, "WiFi disconnected, retrying...");
            esp_wifi_connect();
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *evt = (ip_event_got_ip_t *)data;
        ESP_LOGI(TAG, "Got IP: " IPSTR, IP2STR(&evt->ip_info.ip));
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

void wifi_init_sta(void) {
    s_wifi_event_group = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &event_handler, NULL));

    wifi_config_t wifi_cfg = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASSWORD,
        },
    };
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "WiFi STA init done, connecting to %s", WIFI_SSID);
}

bool wifi_is_connected(void) {
    EventBits_t bits = xEventGroupGetBits(s_wifi_event_group);
    return (bits & WIFI_CONNECTED_BIT) != 0;
}

esp_err_t wifi_wait_connected(int timeout_ms) {
    EventBits_t bits = xEventGroupWaitBits(
        s_wifi_event_group,
        WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
        pdFALSE, pdFALSE,
        pdMS_TO_TICKS(timeout_ms));
    if (bits & WIFI_CONNECTED_BIT) return ESP_OK;
    return ESP_ERR_TIMEOUT;
}
```

- [ ] **Step 3: 编译验证**

```bash
idf.py build
```

---

### Task 4: LED 模块

**Files:**
- Create: `firmware/main/led.c`
- Create: `firmware/main/led.h`
- Modify: `firmware/main/CMakeLists.txt` (add led.c to SRCS)

- [ ] **Step 1: 编写 led.h**

```c
#ifndef LED_H
#define LED_H

typedef enum {
    LED_OFF = 0,
    LED_IDLE,           // slow blink 1Hz
    LED_WIFI_CONNECTING, // fast blink 3Hz
    LED_RECORDING,       // solid on
    LED_TRANSCRIBING,    // double blink per second
    LED_ERROR,           // fast blink 10Hz x5 then back to idle
    LED_DISCONNECTED,    // off 2s, flash once
} led_mode_t;

void led_init(void);
void led_set_mode(led_mode_t mode);
void led_task(void *arg);

#endif
```

- [ ] **Step 2: 编写 led.c**

```c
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
    led_state ? led_off() : led_on();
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
    TickType_t start = xTaskGetTickCount();
    int error_blinks = 0;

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
```

- [ ] **Step 3: 编译验证**

```bash
idf.py build
```

---

### Task 5: Button 模块

**Files:**
- Create: `firmware/main/button.c`
- Create: `firmware/main/button.h`
- Modify: `firmware/main/CMakeLists.txt` (add button.c to SRCS)

- [ ] **Step 1: 编写 button.h**

```c
#ifndef BUTTON_H
#define BUTTON_H

#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

typedef enum {
    BTN_EVT_SHORT = 0,
    BTN_EVT_DOUBLE,
    BTN_EVT_LONG,
    BTN_EVT_NONE,
} btn_event_t;

void button_init(QueueHandle_t cmd_queue);
void button_task(void *arg);

#endif
```

- [ ] **Step 2: 编写 button.c**

```c
#include "button.h"
#include "board_pins.h"
#include "app_config.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

static const char *TAG = "button";
static QueueHandle_t s_cmd_queue = NULL;
static volatile int64_t s_last_press_us = 0;
static volatile int64_t s_last_release_us = 0;
static volatile bool s_pressed = false;
static volatile bool s_pending_double = false;

static void IRAM_ATTR isr_handler(void *arg) {
    int64_t now = esp_timer_get_time();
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
        int64_t press_time = s_last_press_us;
        int64_t release_time = s_last_release_us;
        if (release_time <= press_time) continue;  // no new release event

        int64_t duration_ms = (release_time - press_time) / 1000;

        // Reset to avoid re-processing the same event
        s_last_release_us = 0;
        s_last_press_us = 0;

        // Debounce: ignore very short presses
        if (duration_ms < BTN_DEBOUNCE_MS) continue;

        btn_event_t evt;
        if (duration_ms >= BTN_LONG_PRESS_MS) {
            evt = BTN_EVT_LONG;
            ESP_LOGI(TAG, "LONG press (%lld ms)", duration_ms);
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
                ESP_LOGI(TAG, "SHORT press (%lld ms)", duration_ms);
            } else {
                continue;  // was a double-click, handled above
            }
        }

        xQueueSend(s_cmd_queue, &evt, 0);
    }
}
```

- [ ] **Step 3: 编译验证**

```bash
idf.py build
```

---

### Task 6: ES8311 音频模块

**Files:**
- Create: `firmware/main/es8311_audio.c`
- Create: `firmware/main/es8311_audio.h`
- Modify: `firmware/main/CMakeLists.txt`

- [ ] **Step 1: 添加 esp_codec_dev 依赖**

```bash
cd firmware
idf.py add-dependency "espressif/esp_codec_dev"
```

- [ ] **Step 2: 编写 es8311_audio.h**

```c
#ifndef ES8311_AUDIO_H
#define ES8311_AUDIO_H

#include <stdint.h>

// Callback for audio capture task to feed ring buffer
// Called every 20ms with 640 bytes of PCM data
typedef void (*audio_frame_cb_t)(const uint8_t *pcm, int len, void *user_data);

void es8311_init(audio_frame_cb_t cb, void *user_data);
void es8311_deinit(void);

#endif
```

- [ ] **Step 3: 编写 es8311_audio.c**

```c
#include "es8311_audio.h"
#include "board_pins.h"
#include "app_config.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "driver/gpio.h"
#include "esp_codec_dev_defaults.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "es8311";

static i2c_master_bus_handle_t s_i2c_bus = NULL;
static i2s_chan_handle_t s_rx_handle = NULL;
static esp_codec_dev_handle_t s_dev = NULL;
static audio_frame_cb_t s_frame_cb = NULL;
static void *s_user_data = NULL;
static int16_t s_pcm_buf[AUDIO_SAMPLES_PER_FRAME];

static void create_i2c_bus(void) {
    i2c_master_bus_config_t i2c_cfg = {
        .i2c_port = I2C_PORT,
        .sda_io_num = I2C_SDA_IO,
        .scl_io_num = I2C_SCL_IO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = 1,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_cfg, &s_i2c_bus));
}

static void create_i2s_rx(void) {
    i2s_chan_config_t chan_cfg = {
        .id = I2S_NUM_0,
        .role = I2S_ROLE_MASTER,
        .dma_desc_num = 4,
        .dma_frame_num = AUDIO_SAMPLES_PER_FRAME,
        .auto_clear_after_cb = true,
        .auto_clear_before_cb = false,
    };
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, NULL, &s_rx_handle));

    i2s_std_config_t std_cfg = {
        .clk_cfg = {
            .sample_rate_hz = AUDIO_SAMPLE_RATE,
            .clk_src = I2S_CLK_SRC_DEFAULT,
            .mclk_multiple = I2S_MCLK_MULTIPLE_256,
        },
        .slot_cfg = {
            .data_bit_width = I2S_DATA_BIT_WIDTH_16BIT,
            .slot_bit_width = I2S_SLOT_BIT_WIDTH_AUTO,
            .slot_mode = I2S_SLOT_MODE_MONO,
            .slot_mask = I2S_STD_SLOT_LEFT,
            .ws_width = I2S_DATA_BIT_WIDTH_16BIT,
            .ws_pol = false,
            .bit_shift = true,
        },
        .gpio_cfg = {
            .mclk = I2S_MCLK_IO,
            .bclk = I2S_BCLK_IO,
            .ws = I2S_WS_IO,
            .dout = I2S_DOUT_IO,
            .din = I2S_DIN_IO,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(s_rx_handle, &std_cfg));
    ESP_ERROR_CHECK(i2s_channel_enable(s_rx_handle));
    ESP_LOGI(TAG, "I2S RX initialized: %d Hz, %d bit, %d ch",
             AUDIO_SAMPLE_RATE, AUDIO_BIT_DEPTH, AUDIO_CHANNELS);
}

static void setup_codec_dev(void) {
    // I2S data interface
    audio_codec_i2s_cfg_t i2s_cfg = {
        .port = I2S_NUM_0,
        .rx_handle = s_rx_handle,
        .tx_handle = NULL,  // RX only for MVP
    };
    const audio_codec_data_if_t *data_if = audio_codec_new_i2s_data(&i2s_cfg);

    // I2C control interface
    audio_codec_i2c_cfg_t i2c_ctrl = {
        .port = I2C_PORT,
        .addr = ES8311_I2C_ADDR,
        .bus_handle = s_i2c_bus,
    };
    const audio_codec_ctrl_if_t *ctrl_if = audio_codec_new_i2c_ctrl(&i2c_ctrl);

    const audio_codec_gpio_if_t *gpio_if = audio_codec_new_gpio();

    // ES8311 codec config
    es8311_codec_cfg_t es8311_cfg = {
        .ctrl_if = ctrl_if,
        .gpio_if = gpio_if,
        .codec_mode = ESP_CODEC_DEV_WORK_MODE_ADC,
        .pa_pin = PA_CTRL_IO,
        .use_mclk = true,
        .hw_gain.pa_voltage = 5.0,
        .hw_gain.codec_dac_voltage = 3.3,
    };
    const audio_codec_if_t *codec_if = es8311_codec_new(&es8311_cfg);
    assert(codec_if != NULL);

    // Open device
    esp_codec_dev_cfg_t dev_cfg = {
        .dev_type = ESP_CODEC_DEV_TYPE_IN,
        .codec_if = codec_if,
        .data_if = data_if,
    };
    s_dev = esp_codec_dev_new(&dev_cfg);
    assert(s_dev != NULL);

    esp_codec_dev_sample_info_t fs = {
        .bits_per_sample = AUDIO_BIT_DEPTH,
        .channel = AUDIO_CHANNELS,
        .channel_mask = 0,
        .sample_rate = AUDIO_SAMPLE_RATE,
        .mclk_multiple = 0,
    };
    ESP_ERROR_CHECK(esp_codec_dev_open(s_dev, &fs));
    ESP_ERROR_CHECK(esp_codec_dev_set_in_gain(s_dev, 30.0));
    ESP_LOGI(TAG, "ES8311 codec device opened at I2C 0x%02X", ES8311_I2C_ADDR);
}

void es8311_init(audio_frame_cb_t cb, void *user_data) {
    s_frame_cb = cb;
    s_user_data = user_data;

    // Disable amplifier for MVP
    gpio_set_direction(PA_CTRL_IO, GPIO_MODE_OUTPUT);
    gpio_set_level(PA_CTRL_IO, 0);

    create_i2c_bus();
    create_i2s_rx();
    setup_codec_dev();

    ESP_LOGI(TAG, "ES8311 audio initialized");
}

void es8311_deinit(void) {
    if (s_dev) {
        esp_codec_dev_close(s_dev);
        s_dev = NULL;
    }
}

// Called from audio_task: always reads I2S DMA and pushes to ring buffer.
// Ring buffer is circular — old data is overwritten when full.
// WS Task only reads from ring buffer and sends during RECORDING state.
void audio_capture_task(void *arg) {
    while (1) {
        int ret = esp_codec_dev_read(s_dev, (void *)s_pcm_buf, AUDIO_SAMPLES_PER_FRAME * sizeof(int16_t));
        if (ret > 0 && s_frame_cb) {
            s_frame_cb((const uint8_t *)s_pcm_buf, AUDIO_BYTES_PER_FRAME, s_user_data);
        }
    }
}
```

- [ ] **Step 4: 编译验证**

```bash
idf.py build
```

---

### Task 7: WebSocket 客户端

**Files:**
- Create: `firmware/main/ws_client.c`
- Create: `firmware/main/ws_client.h`
- Modify: `firmware/main/CMakeLists.txt`

- [ ] **Step 1: 编写 ws_client.h**

```c
#ifndef WS_CLIENT_H
#define WS_CLIENT_H

#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

typedef enum {
    CMD_START = 0,
    CMD_STOP,
    CMD_AGENT,
    CMD_CANCEL,
} cmd_event_t;

typedef enum {
    LED_SET_IDLE = 0,
    LED_SET_RECORDING,
    LED_SET_TRANSCRIBING,
    LED_SET_ERROR,
    LED_SET_WIFI_CONNECTING,
    LED_SET_DISCONNECTED,
} led_event_t;

// Callback: get audio frame from ring buffer, returns bytes copied
typedef int (*ws_audio_read_cb_t)(uint8_t *buf, int max_len);

void ws_client_init(ws_audio_read_cb_t audio_read_cb,
                    QueueHandle_t cmd_queue,
                    QueueHandle_t led_queue);
void ws_client_task(void *arg);

#endif
```

- [ ] **Step 2: 编写 ws_client.c**

```c
#include "ws_client.h"
#include "app_config.h"
#include "wifi_mgr.h"
#include "ring_buffer.h"
#include "esp_websocket_client.h"
#include "esp_log.h"
#include "cJSON.h"
#include <string.h>

static const char *TAG = "ws";

static esp_websocket_client_handle_t s_client = NULL;
static bool s_recording = false;
static uint32_t s_session_id = 1;
static ws_audio_read_cb_t s_audio_read_cb = NULL;
static QueueHandle_t s_cmd_queue = NULL;
static QueueHandle_t s_led_queue = NULL;

static void send_json(const char *json_str) {
    if (s_client && esp_websocket_client_is_connected(s_client)) {
        esp_websocket_client_send_text(s_client, json_str, strlen(json_str), pdMS_TO_TICKS(1000));
        ESP_LOGI(TAG, "TX: %s", json_str);
    }
}

static void handle_text(const char *data, int len) {
    cJSON *root = cJSON_ParseWithLength(data, len);
    if (!root) return;

    cJSON *type = cJSON_GetObjectItem(root, "type");
    if (!type) { cJSON_Delete(root); return; }

    if (strcmp(type->valuestring, "status") == 0) {
        cJSON *state = cJSON_GetObjectItem(root, "state");
        if (!state) { cJSON_Delete(root); return; }

        if (strcmp(state->valuestring, "recording") == 0) {
            s_recording = true;
            led_event_t evt = LED_SET_RECORDING;
            xQueueSend(s_led_queue, &evt, 0);
            ESP_LOGI(TAG, "State: RECORDING");
        } else if (strcmp(state->valuestring, "transcribing") == 0) {
            s_recording = false;
            led_event_t evt = LED_SET_TRANSCRIBING;
            xQueueSend(s_led_queue, &evt, 0);
            ESP_LOGI(TAG, "State: TRANSCRIBING");
        }
    } else if (strcmp(type->valuestring, "partial_result") == 0) {
        cJSON *text = cJSON_GetObjectItem(root, "text");
        if (text) ESP_LOGI(TAG, "Partial: %s", text->valuestring);
    } else if (strcmp(type->valuestring, "result") == 0) {
        cJSON *text = cJSON_GetObjectItem(root, "text");
        if (text) ESP_LOGI(TAG, "Result: %s", text->valuestring);
        s_recording = false;
        led_event_t evt = LED_SET_IDLE;
        xQueueSend(s_led_queue, &evt, 0);
    } else if (strcmp(type->valuestring, "error") == 0) {
        cJSON *msg = cJSON_GetObjectItem(root, "message");
        ESP_LOGW(TAG, "Server error: %s", msg ? msg->valuestring : "unknown");
        led_event_t evt = LED_SET_ERROR;
        xQueueSend(s_led_queue, &evt, 0);
    }

    cJSON_Delete(root);
}

static void ws_event_handler(void *arg, esp_event_base_t base,
                              int32_t event_id, void *event_data) {
    esp_websocket_event_data_t *evt = (esp_websocket_event_data_t *)event_data;

    switch (event_id) {
    case WEBSOCKET_EVENT_CONNECTED:
        ESP_LOGI(TAG, "WebSocket connected");
        break;

    case WEBSOCKET_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "WebSocket disconnected");
        s_recording = false;
        {
            led_event_t e = LED_SET_DISCONNECTED;
            xQueueSend(s_led_queue, &e, 0);
        }
        break;

    case WEBSOCKET_EVENT_DATA:
        if (evt->op_code == 0x01) {  // text frame
            handle_text(evt->data_ptr, evt->data_len);
        }
        // Binary frames from server are not expected in current protocol
        break;

    case WEBSOCKET_EVENT_ERROR:
        ESP_LOGE(TAG, "WebSocket error");
        break;
    }
}

static void connect_ws(void) {
    char uri[128];
    snprintf(uri, sizeof(uri), "ws://%s:%d%s", WS_SERVER_IP, WS_SERVER_PORT, WS_SERVER_PATH);

    esp_websocket_client_config_t cfg = {
        .uri = uri,
        .reconnect_timeout_ms = 5000,
        .network_timeout_ms = 10000,
    };
    s_client = esp_websocket_client_init(&cfg);
    esp_websocket_register_events(s_client, WEBSOCKET_EVENT_ANY, ws_event_handler, NULL);
    esp_websocket_client_start(s_client);
}

static void send_audio_frames(void) {
    uint8_t pcm[AUDIO_BYTES_PER_FRAME];
    int read = s_audio_read_cb(pcm, AUDIO_BYTES_PER_FRAME);
    if (read != AUDIO_BYTES_PER_FRAME) return;

    // Assemble binary frame: [4B session_id LE][640B PCM]
    uint8_t frame[4 + AUDIO_BYTES_PER_FRAME];
    frame[0] = (s_session_id >> 0) & 0xFF;
    frame[1] = (s_session_id >> 8) & 0xFF;
    frame[2] = (s_session_id >> 16) & 0xFF;
    frame[3] = (s_session_id >> 24) & 0xFF;
    memcpy(frame + 4, pcm, AUDIO_BYTES_PER_FRAME);

    esp_websocket_client_send_bin(s_client, (const char *)frame,
                                   sizeof(frame), pdMS_TO_TICKS(100));
}

void ws_client_init(ws_audio_read_cb_t audio_read_cb,
                    QueueHandle_t cmd_queue,
                    QueueHandle_t led_queue) {
    s_audio_read_cb = audio_read_cb;
    s_cmd_queue = cmd_queue;
    s_led_queue = led_queue;
}

void ws_client_task(void *arg) {
    // Wait for WiFi
    ESP_LOGI(TAG, "Waiting for WiFi...");
    wifi_wait_connected(30000);

    connect_ws();

    TickType_t last_frame_tick = xTaskGetTickCount();
    const TickType_t frame_interval = pdMS_TO_TICKS(AUDIO_FRAME_MS); // 20ms

    while (1) {
        // Process command queue
        cmd_event_t cmd;
        if (xQueueReceive(s_cmd_queue, &cmd, 0) == pdTRUE) {
            switch (cmd) {
            case CMD_START:
                s_session_id++;
                send_json("{\"type\":\"start\"}");
                break;
            case CMD_STOP:
                send_json("{\"type\":\"stop\"}");
                s_recording = false;
                break;
            case CMD_AGENT:
                send_json("{\"type\":\"agent\",\"press\":\"short\"}");
                s_recording = false;
                break;
            case CMD_CANCEL:
                s_recording = false;
                {
                    led_event_t evt = LED_SET_IDLE;
                    xQueueSend(s_led_queue, &evt, 0);
                }
                ESP_LOGI(TAG, "Session cancelled");
                break;
            }
        }

        // Send audio frames when recording
        if (s_recording &&
            esp_websocket_client_is_connected(s_client) &&
            (xTaskGetTickCount() - last_frame_tick) >= frame_interval) {
            send_audio_frames();
            last_frame_tick = xTaskGetTickCount();
        }

        vTaskDelay(pdMS_TO_TICKS(5));  // ~200Hz polling
    }
}
```

> **依赖**: 需要 `cJSON` 组件用于 JSON 解析。在 ESP-IDF 中 cJSON 是内置组件，CMakeLists.txt 的 REQUIRES 无需单独声明。但需在 main/CMakeLists.txt 中添加 `json` 到 REQUIRES（如编译报错缺少 cJSON.h）。

- [ ] **Step 3: 编译验证**

```bash
idf.py build
```

---

### Task 8: main.c — 整体集成

**Files:**
- Create: `firmware/main/main.c`
- Modify: `firmware/main/CMakeLists.txt` (verify all .c files in SRCS)

- [ ] **Step 1: 编写 main.c**

```c
#include "app_config.h"
#include "board_pins.h"
#include "ring_buffer.h"
#include "wifi_mgr.h"
#include "led.h"
#include "button.h"
#include "es8311_audio.h"
#include "ws_client.h"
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

    // 6. ES8311 audio
    es8311_init(audio_frame_cb, NULL);

    // 7. Button
    button_init(cmd_queue);

    // 8. WebSocket client
    ws_client_init(ws_audio_read, cmd_queue, led_queue);

    // 9. Create tasks
    // Audio capture task: reads I2S DMA → ring buffer every 20ms
    xTaskCreate(audio_capture_task, "audio_cap", 4096, NULL, 10, NULL);

    // Button task: scans GPIO, detects press patterns
    xTaskCreate(button_task, "button", 3072, NULL, 5, NULL);

    // WebSocket task: connects, handles protocol, sends audio frames
    xTaskCreate(ws_client_task, "ws_client", 8192, NULL, 5, NULL);

    ESP_LOGI(TAG, "All tasks started. Ready.");
}
```

- [ ] **Step 2: 更新 CMakeLists.txt — 确认所有源文件**

确保 `firmware/main/CMakeLists.txt` 的 SRCS 包含：

```cmake
SRCS
    "main.c"
    "ring_buffer.c"
    "wifi_mgr.c"
    "led.c"
    "button.c"
    "es8311_audio.c"
    "ws_client.c"
REQUIRES nvs_flash esp_wifi esp_websocket_client driver json
```

- [ ] **Step 3: 编译验证**

```bash
cd firmware && idf.py build
```

Expected: 编译通过，生成 `build/PressVox-esp32s3.bin`。

---

### Task 9: 烧录与模块验证

**烧录硬件：** USB-C 连接电脑，CP210x 或 CH340 串口。

- [ ] **Step 1: 确认串口**

```bash
# Windows
mode COM3  # 或查看设备管理器

# 或使用 idf.py
idf.py monitor  # 按 Ctrl+] 退出
```

将 `app_config.h` 中的 `WIFI_SSID`、`WIFI_PASSWORD`、`WS_SERVER_IP` 改为实际值。

- [ ] **Step 2: 烧录**

```bash
cd firmware
idf.py -p COM3 flash monitor
```

Expected monitor 输出：

```
I (xxx) pressvox: === PressVox ESP32-S3 Firmware v1.0 ===
I (xxx) led: LED initialized on GPIO 21
I (xxx) wifi: WiFi STA init done, connecting to MyWiFi
I (xxx) wifi: Got IP: 192.168.1.42
I (xxx) es8311: I2S RX initialized: 16000 Hz, 16 bit, 1 ch
I (xxx) es8311: ES8311 codec device opened at I2C 0x18
I (xxx) button: Button initialized on GPIO 0
I (xxx) ws: Waiting for WiFi...
I (xxx) ws: WebSocket connected
I (xxx) pressvox: All tasks started. Ready.
```

- [ ] **Step 3: 按键测试**

按下按键，串口应输出：

```
I (xxx) button: SHORT press (200 ms)
```

LED 从慢闪变为常亮，再按一次变为双闪，再变为慢闪。

- [ ] **Step 4: 音频采集测试（ESP32 端）**

在服务端启动后（`cd server && python -m server.main`），按按键触发录音，串口应输出：

```
I (xxx) ws: TX: {"type":"start"}
I (xxx) ws: State: RECORDING
```

然后每 20ms 发送 binary 帧。服务端日志显示收到 PCM 数据。

---

### Task 10: 全链路集成测试

- [ ] **Step 1: 启动服务端**

```bash
cd server && pip install -r server/requirements.txt && python -m server.main
# 确认输出: Uvicorn running on ws://0.0.0.0:8765
```

- [ ] **Step 2: 将光标放到 VS Code Claude Code 输入框**

- [ ] **Step 3: 按 ESP32 按键 → 对麦克风说话 → 再按按键停止**

- [ ] **Step 4: 验证 Claude Code 输入框中出现转写文字**

- [ ] **Step 5: 双击按键 → 验证文字被发送给 Claude Code（自动按 Enter）**

- [ ] **Step 6: 验证 LED 状态**

| 操作 | LED 预期 |
|------|---------|
| 上电 | 慢闪 (IDLE) |
| 录音中 | 常亮 |
| 停止/Agent | 双闪 → 慢闪 |
| 拔掉服务端 | 灭 2s 闪 1 次 |

- [ ] **Step 7: 提交代码**

```bash
git add -A
git commit -m "feat: ESP32-S3 firmware MVP - single button voice input with ES8311 + WebSocket streaming"
```

---

## 附录 A: 故障排查

| 问题 | 检查项 |
|------|--------|
| ES8311 初始化失败 | I2C 扫描 `0x18` 是否有设备；检查 SDA/SCL 引脚焊接 |
| WiFi 连不上 | SSID 和密码是否正确；2.4GHz only（ESP32 不支持 5GHz） |
| WS 连不上 | PC 防火墙是否放行 8765 端口；PC 和 ESP32 是否在同一网段 |
| 转写没文字 | 麦克风接线是否正常；ES8311 `esp_codec_dev_set_in_gain` 增益值 |
| GPIO0 按键误触发 | 检查外接上拉电阻；启动时不要按按键 |

## 附录 B: 后续迭代入口

1. **配网**: SoftAP + Captive Portal（浏览器配网页）
2. **显示屏**: GC9A01 圆屏驱动 + LVGL 状态 UI
3. **Speaker**: AW88298/NS4150B 驱动，播放 AI 语音回复
4. **OTA**: esp_https_ota 固件远程升级
