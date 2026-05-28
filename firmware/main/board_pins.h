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

// Display
#define DISPLAY_BL_IO       GPIO_NUM_3
#define DISPLAY_SCLK_IO     GPIO_NUM_16
#define DISPLAY_MOSI_IO     GPIO_NUM_17
#define DISPLAY_CS_IO       GPIO_NUM_15
#define DISPLAY_DC_IO       GPIO_NUM_7
#define DISPLAY_RST_IO      GPIO_NUM_18

#endif
