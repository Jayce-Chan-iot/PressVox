#include "es8311_audio.h"
#include "board_pins.h"
#include "app_config.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "driver/gpio.h"
#include "esp_codec_dev.h"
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
    audio_codec_i2s_cfg_t i2s_cfg = {
        .port = I2S_NUM_0,
        .rx_handle = s_rx_handle,
        .tx_handle = NULL,  // RX only for MVP
    };
    const audio_codec_data_if_t *data_if = audio_codec_new_i2s_data(&i2s_cfg);

    audio_codec_i2c_cfg_t i2c_ctrl = {
        .port = I2C_PORT,
        .addr = ES8311_I2C_ADDR,
        .bus_handle = s_i2c_bus,
    };
    const audio_codec_ctrl_if_t *ctrl_if = audio_codec_new_i2c_ctrl(&i2c_ctrl);

    const audio_codec_gpio_if_t *gpio_if = audio_codec_new_gpio();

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

// Called from audio_task: reads I2S DMA and pushes to ring buffer.
// Ring buffer is circular — old data is overwritten when full.
// WS Task only reads from ring buffer and sends during RECORDING state.
void audio_capture_task(void *arg) {
    while (1) {
        int ret = esp_codec_dev_read(s_dev, (void *)s_pcm_buf,
                                     AUDIO_SAMPLES_PER_FRAME * sizeof(int16_t));
        if (ret > 0 && s_frame_cb) {
            s_frame_cb((const uint8_t *)s_pcm_buf, AUDIO_BYTES_PER_FRAME, s_user_data);
        }
    }
}
