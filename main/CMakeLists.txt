idf_component_register(
    SRCS "cat01.cpp"
    INCLUDE_DIRS "."
    PRIV_REQUIRES
        esp_driver_gpio
        esp_event
        esp_http_server
        esp_netif
        esp_timer
        esp_wifi
        lwip
        nvs_flash
    EMBED_TXTFILES index.html script.js styles.css

)
