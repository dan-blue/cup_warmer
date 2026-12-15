idf_component_register(SRCS "main.c" "dashboard.c" "epaper.c" "demo_image.c" "status_display.c" "motor_driver.c" "temperature.c" "thermal_model.c"
                       EMBED_TXTFILES "dashboard.html"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_wifi esp_netif esp_event esp_http_server nvs_flash esp_hw_support esp_driver_gpio esp_driver_ledc esp_driver_spi esp_timer esp_rom freertos log)
