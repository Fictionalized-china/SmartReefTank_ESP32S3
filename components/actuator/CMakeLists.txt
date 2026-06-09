idf_component_register(
    SRCS "actuator.c" "control_task.c"
    INCLUDE_DIRS "."
    REQUIRES freertos driver app ds3231 esp_driver_gpio protocol ble
)
