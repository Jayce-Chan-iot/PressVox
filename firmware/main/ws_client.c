#include "ws_client.h"
#include "app_config.h"
#include "wifi_mgr.h"
#include "ring_buffer.h"
#include "esp_websocket_client.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include "cJSON.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "ws";

static esp_websocket_client_handle_t s_client = NULL;
static bool s_recording = false;
static bool s_was_recording = false;   // auto-resume after reconnect
static uint32_t s_session_id = 1;
static ws_audio_read_cb_t s_audio_read_cb = NULL;
static ws_audio_reset_cb_t s_audio_reset_cb = NULL;
static QueueHandle_t s_cmd_queue = NULL;
static QueueHandle_t s_led_queue = NULL;
static QueueHandle_t s_lcd_queue = NULL;

static void send_json(const char *json_str) {
    if (s_client && esp_websocket_client_is_connected(s_client)) {
        esp_websocket_client_send_text(s_client, json_str, strlen(json_str), pdMS_TO_TICKS(1000));
        ESP_LOGI(TAG, "TX: %s", json_str);
    }
}

static void notify_lcd_recording(bool recording) {
    if (s_lcd_queue) {
        lcd_update_t upd = { .type = LCD_UPDATE_RECORDING, .recording = recording };
        xQueueSend(s_lcd_queue, &upd, 0);
    }
}

static void handle_text(const char *data, int len) {
    cJSON *root = cJSON_ParseWithLength(data, len);
    if (!root) return;

    cJSON *type = cJSON_GetObjectItem(root, "type");
    if (!type || !cJSON_IsString(type)) {
        cJSON_Delete(root);
        return;
    }

    const char *type_str = type->valuestring;

    if (strcmp(type_str, "status") == 0) {
        cJSON *state = cJSON_GetObjectItem(root, "state");
        if (!state || !cJSON_IsString(state)) {
            cJSON_Delete(root);
            return;
        }

        if (strcmp(state->valuestring, "recording") == 0) {
            s_recording = true;
            s_was_recording = true;
            led_event_t evt = LED_SET_RECORDING;
            xQueueSend(s_led_queue, &evt, 0);
            notify_lcd_recording(true);
            ESP_LOGI(TAG, "State: RECORDING");
        } else if (strcmp(state->valuestring, "transcribing") == 0) {
            s_recording = false;
            s_was_recording = false;
            led_event_t evt = LED_SET_TRANSCRIBING;
            xQueueSend(s_led_queue, &evt, 0);
            notify_lcd_recording(false);
            ESP_LOGI(TAG, "State: TRANSCRIBING");
        }
    } else if (strcmp(type_str, "partial_result") == 0) {
        cJSON *text = cJSON_GetObjectItem(root, "text");
        if (text && cJSON_IsString(text)) {
            ESP_LOGI(TAG, "Partial: %s", text->valuestring);
        }
    } else if (strcmp(type_str, "result") == 0) {
        cJSON *text = cJSON_GetObjectItem(root, "text");
        if (text && cJSON_IsString(text)) {
            ESP_LOGI(TAG, "Result: %s", text->valuestring);
        }
        s_recording = false;
        led_event_t evt = LED_SET_IDLE;
        xQueueSend(s_led_queue, &evt, 0);
        notify_lcd_recording(false);
    } else if (strcmp(type_str, "window_info") == 0) {
        cJSON *name = cJSON_GetObjectItem(root, "name");
        if (s_lcd_queue) {
            lcd_update_t upd = { .type = LCD_UPDATE_WINDOW };
            const char *n = (name && cJSON_IsString(name))
                            ? name->valuestring : "";
            strlcpy(upd.window_name, n, sizeof(upd.window_name));
            xQueueSend(s_lcd_queue, &upd, 0);
        }
    } else if (strcmp(type_str, "token_usage") == 0) {
        if (s_lcd_queue) {
            lcd_update_t upd = { .type = LCD_UPDATE_TOKENS };
            cJSON *st = cJSON_GetObjectItem(root, "session_total");
            cJSON *dt = cJSON_GetObjectItem(root, "daily_total");
            cJSON *dl = cJSON_GetObjectItem(root, "daily_limit");
            upd.tokens.session_total = (st && cJSON_IsNumber(st)) ? st->valueint : 0;
            upd.tokens.daily_total   = (dt && cJSON_IsNumber(dt)) ? dt->valueint : 0;
            upd.tokens.daily_limit   = (dl && cJSON_IsNumber(dl)) ? dl->valueint : 0;
            xQueueSend(s_lcd_queue, &upd, 0);
        }
    } else if (strcmp(type_str, "error") == 0) {
        cJSON *msg = cJSON_GetObjectItem(root, "message");
        ESP_LOGW(TAG, "Server error: %s",
                 (msg && cJSON_IsString(msg)) ? msg->valuestring : "unknown");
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
        // Auto-resume recording if we were recording before disconnect
        if (s_was_recording) {
            s_session_id++;
            ESP_LOGI(TAG, "Auto-resume recording → session %lu", (unsigned long)s_session_id);
            send_json("{\"type\":\"start\"}");
        }
        break;

    case WEBSOCKET_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "WebSocket disconnected");
        s_recording = false;  // stop sending, but keep s_was_recording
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
                    ws_audio_reset_cb_t audio_reset_cb,
                    QueueHandle_t cmd_queue,
                    QueueHandle_t led_queue,
                    QueueHandle_t lcd_queue) {
    s_audio_read_cb = audio_read_cb;
    s_audio_reset_cb = audio_reset_cb;
    s_cmd_queue = cmd_queue;
    s_led_queue = led_queue;
    s_lcd_queue = lcd_queue;
}

void ws_client_task(void *arg) {
    // Wait for WiFi
    ESP_LOGI(TAG, "Waiting for WiFi...");
    wifi_wait_connected(30000);

    connect_ws();

    TickType_t last_frame_tick = xTaskGetTickCount();
    TickType_t last_telemetry_tick = 0;
    const TickType_t frame_interval = pdMS_TO_TICKS(AUDIO_FRAME_MS); // 20ms

    while (1) {
        // Process command queue
        cmd_event_t cmd;
        if (xQueueReceive(s_cmd_queue, &cmd, 0) == pdTRUE) {
            switch (cmd) {
            case CMD_START:
                s_was_recording = true;
                s_session_id++;
                send_json("{\"type\":\"start\"}");
                break;
            case CMD_STOP:
                send_json("{\"type\":\"stop\"}");
                s_recording = false;
                s_was_recording = false;
                notify_lcd_recording(false);
                break;
            case CMD_AGENT:
                send_json("{\"type\":\"agent\",\"press\":\"enter\"}");
                s_recording = false;
                s_was_recording = false;
                notify_lcd_recording(false);
                break;
            case CMD_CANCEL:
                s_recording = false;
                s_was_recording = false;
                if (s_audio_reset_cb) s_audio_reset_cb();
                {
                    led_event_t evt = LED_SET_IDLE;
                    xQueueSend(s_led_queue, &evt, 0);
                }
                notify_lcd_recording(false);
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

        // Send telemetry every TELEMETRY_MS
        if (esp_websocket_client_is_connected(s_client) &&
            (xTaskGetTickCount() - last_telemetry_tick) * portTICK_PERIOD_MS >= TELEMETRY_MS) {
            int uptime_s = (int)(xTaskGetTickCount() * portTICK_PERIOD_MS / 1000);
            int rssi = 0;
            esp_wifi_sta_get_rssi(&rssi);
            char telemetry_json[128];
            snprintf(telemetry_json, sizeof(telemetry_json),
                     "{\"type\":\"telemetry\",\"uptime_s\":%d,\"wifi_rssi\":%d,\"fw_version\":\"%s\"}",
                     uptime_s, rssi, FW_VERSION);
            esp_websocket_client_send_text(s_client, telemetry_json, strlen(telemetry_json),
                                           pdMS_TO_TICKS(100));
            last_telemetry_tick = xTaskGetTickCount();
        }

        vTaskDelay(pdMS_TO_TICKS(5));  // ~200Hz polling
    }
}
