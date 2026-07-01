idf_component_register(SRCS "main.c"
                       INCLUDE_DIRS "."
                       REQUIRES esp_http_server esp_wifi nvs_flash sdmmc esp-sr esp_driver_i2s driver esp32-camera fatfs esp_psram esp_timer)
