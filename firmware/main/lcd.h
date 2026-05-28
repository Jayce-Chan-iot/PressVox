#ifndef LCD_H
#define LCD_H

#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

void lcd_init(QueueHandle_t lcd_queue);
void lcd_task(void *arg);

#endif
