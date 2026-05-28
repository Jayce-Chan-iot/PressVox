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
