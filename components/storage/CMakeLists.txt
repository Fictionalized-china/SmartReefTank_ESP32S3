idf_component_register(
    SRCS "storage_task.c"
    INCLUDE_DIRS "."
    REQUIRES freertos nvs_flash app ds3231 at24c32
)
