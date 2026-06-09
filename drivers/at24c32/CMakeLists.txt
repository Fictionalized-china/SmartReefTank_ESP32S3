idf_component_register(
    SRCS "at24c32.c"
    INCLUDE_DIRS "."
    REQUIRES driver ds3231 esp_driver_i2c
)
