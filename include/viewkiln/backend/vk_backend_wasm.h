#ifndef VK_BACKEND_WASM_H
#define VK_BACKEND_WASM_H

#include <stdint.h>

/** Convert an RGB565 framebuffer into caller-provided RGBA8888 ImageData bytes (zero malloc). */
void vk_backend_rgb565_to_rgba8888(const uint16_t *fb, int32_t w, int32_t h, uint8_t *rgba_out);

#endif
