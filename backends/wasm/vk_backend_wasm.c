#include <stddef.h>
#include "viewkiln/backend/vk_backend_wasm.h"

void vk_backend_rgb565_to_rgba8888(const uint16_t *fb, int32_t w, int32_t h, uint8_t *rgba_out)
{
    if(fb == NULL || rgba_out == NULL || w <= 0 || h <= 0) return;

    int32_t count = w * h;
    for(int32_t i = 0; i < count; i++) {
        uint16_t c = fb[i];
        uint8_t r = (uint8_t)(((c >> 11) & 0x1F) * 255 / 31);
        uint8_t g = (uint8_t)(((c >> 5) & 0x3F) * 255 / 63);
        uint8_t b = (uint8_t)((c & 0x1F) * 255 / 31);
        rgba_out[i * 4 + 0] = r;
        rgba_out[i * 4 + 1] = g;
        rgba_out[i * 4 + 2] = b;
        rgba_out[i * 4 + 3] = 255u;
    }
}
