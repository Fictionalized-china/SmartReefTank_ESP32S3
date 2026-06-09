# SmartReefTank ESP32-S3 V1.0
# Top-level CMakeLists.txt
cmake_minimum_required(VERSION 3.16)

# Apply standard dependencies for ESP components
set(EXTRA_COMPONENT_DIRS
    ${CMAKE_CURRENT_SOURCE_DIR}/components
    ${CMAKE_CURRENT_SOURCE_DIR}/drivers
)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(smartreeftank)
