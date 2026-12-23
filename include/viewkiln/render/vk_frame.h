#ifndef VK_RENDER_FRAME_H
#define VK_RENDER_FRAME_H

#include "viewkiln/core/vk_core.h"

#if VK_ENABLE_FRAME_PLAN
/* Scratch borrowed for one immutable draw. Entries are in preorder.
 * Bounds are exact. The scale and pivot are scheduling hints only. */
typedef struct {
    vk_gui_rect_t bounds;
    uint32_t node, end;
    int32_t pivot_y2, scale_y;
} vk_frame_layer_t;

typedef struct vk_render_frame {
    vk_frame_layer_t *layers;
    size_t capacity, count;
    uint16_t *coverage;
    size_t coverage_count;
    uint32_t width, height;
    bool preparing, indexed;
} vk_render_frame_t;

/* Conservative 16 x 16 cell coverage packed into four nibbles.
 * Unknown coverage always intersects. Only used inside the viewport. */
#define VK_FRAME_EMPTY 0xff00u
static inline uint16_t vk_frame_key(const vk_render_frame_t *frame, vk_gui_rect_t b)
{
    int64_t right = (int64_t)b.x + b.w - 1, bottom = (int64_t)b.y + b.h - 1;
    uint32_t w = frame->width, h = frame->height;
    if(!w || !h || b.w <= 0 || b.h <= 0 || right < 0 || bottom < 0 ||
       b.x >= (int64_t)w || b.y >= (int64_t)h) return 0xffu;
    uint32_t x = b.x < 0 ? 0u : (uint32_t)b.x, y = b.y < 0 ? 0u : (uint32_t)b.y;
    uint32_t r = right >= w ? w - 1 : (uint32_t)right;
    uint32_t d = bottom >= h ? h - 1 : (uint32_t)bottom;
    return (uint16_t)((x * 16 / w << 12) | (y * 16 / h << 8) |
                      (r * 16 / w << 4) | (d * 16 / h));
}

static inline bool vk_frame_misses(unsigned a, unsigned b)
{
    return a == VK_FRAME_EMPTY || (a >> 12) > ((b >> 4) & 15) || (b >> 12) > ((a >> 4) & 15) ||
           ((a >> 8) & 15) > (b & 15) || ((b >> 8) & 15) > (a & 15);
}

static inline uint16_t vk_frame_union(unsigned a, unsigned b)
{
    if(a == VK_FRAME_EMPTY) return (uint16_t)b;
    if(b == VK_FRAME_EMPTY) return (uint16_t)a;
    unsigned out = 0;
    for(unsigned m = 1; m < 65536; m <<= 4) {
        unsigned u = a & (15 * m), v = b & (15 * m);
        out |= m >= 256 ? (u < v ? u : v) : (u > v ? u : v);
    }
    return (uint16_t)out;
}
#endif
#endif
