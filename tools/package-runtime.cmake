# Maintainer staging only. Stage a standalone SDK. Applications belong to the consumer.
cmake_minimum_required(VERSION 3.19)
if(NOT OUTPUT OR EXISTS "${OUTPUT}")
    message(FATAL_ERROR "Use -DOUTPUT=<new SDK directory>")
endif()
get_filename_component(sdk "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
file(COPY "${sdk}/LICENSE" "${sdk}/OFL.txt" "${sdk}/LICENSE-Apache-2.0.txt" "${sdk}/THIRD_PARTY_NOTICES.md"
    "${sdk}/README.md" "${sdk}/CMakeLists.txt" "${sdk}/sources.cmake" "${sdk}/sources.json"
    "${sdk}/include" "${sdk}/src" "${sdk}/backends" DESTINATION "${OUTPUT}"
    PATTERN "build" EXCLUDE PATTERN "*/src/workspace/README.md" EXCLUDE
    PATTERN "*/backends/README.md" EXCLUDE PATTERN "*.o" EXCLUDE)
file(COPY "${sdk}/hosts/describe" DESTINATION "${OUTPUT}/hosts"
    FILES_MATCHING PATTERN "*.c" PATTERN "CMakeLists.txt" PATTERN "build" EXCLUDE)
file(GLOB headers "${sdk}/hosts/*.h")
file(COPY ${headers} DESTINATION "${OUTPUT}/hosts")
foreach(name vk_host_vkp.c vk_host_vkp.h vk_sim.c)
    file(COPY "${sdk}/hosts/native/${name}" DESTINATION "${OUTPUT}/hosts/native")
endforeach()
file(COPY "${sdk}/ports/generic" DESTINATION "${OUTPUT}/ports"
    FILES_MATCHING PATTERN "*.c" PATTERN "*.h" PATTERN "CMakeLists.txt"
    PATTERN "build" EXCLUDE PATTERN "ui_bundle.h" EXCLUDE)
file(COPY "${sdk}/ports/esp32/components/viewkiln" DESTINATION "${OUTPUT}/ports/esp32/components")
