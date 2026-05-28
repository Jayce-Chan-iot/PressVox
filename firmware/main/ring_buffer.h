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
