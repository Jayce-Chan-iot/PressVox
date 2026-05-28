#ifndef APP_CONFIG_H
#define APP_CONFIG_H

// =========================================================================
// Wi-Fi credentials — REPLACE WITH YOUR ACTUAL VALUES BEFORE FLASHING
// =========================================================================
#define WIFI_SSID           "YOUR_WIFI_SSID"
#define WIFI_PASSWORD       "YOUR_WIFI_PASSWORD"

// =========================================================================
// Server address — REPLACE WITH YOUR PC's IP ADDRESS
// =========================================================================
#define WS_SERVER_IP        "192.168.1.100"
#define WS_SERVER_PORT      8765
#define WS_SERVER_PATH      "/ws"

// =========================================================================
// Audio parameters (must match protocol.md)
// =========================================================================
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

// Firmware version + telemetry
#define FW_VERSION          "v1.0"
#define TELEMETRY_MS        5000    // telemetry send interval (ms)

#endif
