idf_component_register(
    SRCS "acquire_task.c"
    INCLUDE_DIRS "."
    REQUIRES
        freertos
        esp_adc
        driver
        esp_driver_gpio
        app
        ble
        ds18b20
        ph_adc
        ds3231
)
