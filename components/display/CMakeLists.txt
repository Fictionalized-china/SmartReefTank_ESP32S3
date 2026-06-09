idf_component_register(
    SRCS "display.c"
    INCLUDE_DIRS "."
    REQUIRES
        freertos
        driver
        app
        st7789
        ds3231
        input
        network
        actuator
        lvgl
)
