idf_component_register(
    SRCS "cloud_task.c"
    INCLUDE_DIRS "."
    EMBED_TXTFILES "../../certificates/root_cert.pem"
    REQUIRES
        freertos
        nvs_flash
        esp_wifi
        esp_event
        esp_netif
        esp_http_client
        esp_http_server
        esp-tls
        app
        ble
        protocol
        actuator
)
