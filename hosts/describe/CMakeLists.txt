cmake_minimum_required(VERSION 3.19)
project(viewkiln_describe C)
if(CMAKE_CROSSCOMPILING OR NOT VK_DEVICE_SOURCE)
    message(FATAL_ERROR "Use a native compiler and -DVK_DEVICE_SOURCE=/path/to/device.c")
endif()
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
string(REPLACE "\\" "/" VK_DEVICE_SOURCE "${VK_DEVICE_SOURCE}")
string(REPLACE "\\" "/" VK_DEVICE_INCLUDE "${VK_DEVICE_INCLUDE}")
add_subdirectory(../.. runtime EXCLUDE_FROM_ALL)
add_executable(vk_describe main.c ${VK_DEVICE_SOURCE})
target_compile_definitions(vk_describe PRIVATE VK_DEVICE_DESCRIBE=1)
target_include_directories(vk_describe PRIVATE ${VK_DEVICE_INCLUDE})
target_link_libraries(vk_describe PRIVATE viewkiln)

# Never replace the last valid file with an incomplete or invalid export.
add_custom_target(describe ALL
    COMMAND vk_describe vk.device.json.tmp
    COMMAND "${CMAKE_COMMAND}" -E rename vk.device.json.tmp vk.device.json
    BYPRODUCTS vk.device.json
    VERBATIM)
