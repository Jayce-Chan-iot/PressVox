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

// LCD dashboard update types
typedef enum {
    LCD_UPDATE_WINDOW = 0,
    LCD_UPDATE_TOKENS,
    LCD_UPDATE_RECORDING,
} lcd_update_type_t;

typedef struct {
    lcd_update_type_t type;
    union {
        char window_name[64];
        struct {
            int session_total;
            int daily_total;
            int daily_limit;
        } tokens;
        bool recording;
    };
} lcd_update_t;

typedef int (*ws_audio_read_cb_t)(uint8_t *buf, int max_len);
typedef void (*ws_audio_reset_cb_t)(void);

void ws_client_init(ws_audio_read_cb_t audio_read_cb,
                    ws_audio_reset_cb_t audio_reset_cb,
                    QueueHandle_t cmd_queue,
                    QueueHandle_t led_queue,
                    QueueHandle_t lcd_queue);
void ws_client_task(void *arg);

#endif
