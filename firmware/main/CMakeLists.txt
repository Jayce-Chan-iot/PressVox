idf_component_register(
    SRCS
        "main.c"
        "ring_buffer.c"
        "wifi_mgr.c"
        "led.c"
        "button.c"
        "es8311_audio.c"
        "ws_client.c"
        "lcd.c"
        "lcd_ui.c"
    INCLUDE_DIRS "."
    REQUIRES nvs_flash esp_wifi driver json
)
