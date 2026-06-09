idf_component_register(
    SRCS "ble_task.c"
    INCLUDE_DIRS "."
    REQUIRES bt nvs_flash app protocol
)
