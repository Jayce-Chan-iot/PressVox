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
