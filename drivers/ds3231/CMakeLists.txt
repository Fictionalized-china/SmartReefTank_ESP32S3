idf_component_register(
    SRCS "ds3231.c"
    INCLUDE_DIRS "."
    REQUIRES driver esp_driver_i2c
)
