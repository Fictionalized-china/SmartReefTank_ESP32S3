idf_component_register(
    SRCS "timekeeper.c"
    INCLUDE_DIRS "."
    REQUIRES freertos lwip ds3231
)
