include("${CMAKE_CURRENT_LIST_DIR}/../../../../sources.cmake")
set(VK_MODULES asset core scene render motion interaction vm workspace)
if(NOT DEFINED CONFIG_VK_ENABLE_HMR OR CONFIG_VK_ENABLE_HMR)
    list(APPEND VK_MODULES transport)
endif()
vk_sources(VK_ENGINE_SRCS modules ${VK_MODULES})
if(DEFINED CONFIG_VK_ENABLE_HMR AND NOT CONFIG_VK_ENABLE_HMR)
    list(FILTER VK_ENGINE_SRCS EXCLUDE REGEX "/vk_host[.]c$")
endif()
vk_sources(VK_RENDERER backends software)
list(APPEND VK_ENGINE_SRCS ${VK_RENDERER})

if(IDF_TARGET STREQUAL "esp32s3")
    list(APPEND VK_ENGINE_SRCS
        "${VK_SDK_DIR}/backends/esp32s3_pie/vk_backend_esp32s3_pie.c"
    )
endif()

idf_component_register(
    SRCS ${VK_ENGINE_SRCS}
    INCLUDE_DIRS "${VK_SDK_DIR}/include" "${VK_SDK_DIR}"
)

if(DEFINED VK_ENABLE_SERIES AND NOT VK_ENABLE_SERIES)
    target_compile_definitions(${COMPONENT_LIB} PUBLIC VK_ENABLE_SERIES=0)
endif()

target_compile_options(${COMPONENT_LIB} PRIVATE -O3 -fno-strict-aliasing)
target_compile_definitions(${COMPONENT_LIB} PUBLIC VK_ENABLE_SHADOW_EFFECT=1)
