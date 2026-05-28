#ifndef LED_H
#define LED_H

typedef enum {
    LED_OFF = 0,
    LED_IDLE,            // slow blink 1Hz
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
