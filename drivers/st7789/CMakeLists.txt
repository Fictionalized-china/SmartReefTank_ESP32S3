idf_component_register(
    SRCS "st7789.c"
    INCLUDE_DIRS "."
    REQUIRES driver esp_driver_spi esp_driver_gpio
)
