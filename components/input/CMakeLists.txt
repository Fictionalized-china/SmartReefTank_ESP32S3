idf_component_register(
    SRCS "input_task.c"
    INCLUDE_DIRS "."
    REQUIRES freertos driver app esp_driver_gpio
)
