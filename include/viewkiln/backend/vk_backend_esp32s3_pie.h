#ifndef VK_BACKEND_ESP32S3_PIE_H
#define VK_BACKEND_ESP32S3_PIE_H

#include "viewkiln/backend/vk_backend_fb_target.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * ESP32-S3 Xtensa LX7 PIE (128-bit SIMD) + SWAR RGB565 accelerated draw target.
 * - OS-independent (zero esp_*, FreeRTOS, or NuttX headers; works on ESP-IDF & NuttX).
 * - Zero malloc, zero mutable globals; wraps an initialized vk_fb_target_t.
 * - On non-RGB565 formats or non-Xtensa targets, safely falls back to software backend.
 */
vk_draw_target_t vk_esp32s3_pie_target_draw(vk_fb_target_t *fb);

#ifdef __cplusplus
}
#endif

#endif /* VK_BACKEND_ESP32S3_PIE_H */
