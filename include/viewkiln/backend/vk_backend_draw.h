/* Backend drawing contract. */
#ifndef VK_BACKEND_DRAW_H
#define VK_BACKEND_DRAW_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

/* Row-major 2x2 coverage footprints, relative to the batch origin. */
typedef struct {
    int16_t x, y;
    uint8_t a[4];
} vk_coverage_t;

/* Optional caller-owned render scratch shared by tiles of one immutable
 * frame. Supply 8-byte aligned memory and reset used/hits before reuse. */
typedef struct {
    void *data;
    uint32_t capacity, used, hits;
} vk_draw_scratch_t;

/* Use a static const dispatch table. */
typedef struct {
    void (*fill)(void *self, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgba, uint8_t opa);
    void (*blit_a8)(void *self, int32_t dx, int32_t dy,
                    const uint8_t *mask, int32_t mw, int32_t mh, int32_t stride,
                    uint32_t rgba, uint8_t opa);
    /* Packed image bytes are B, G, R, A. The stride is measured in bytes. */
    void (*blit_rgba)(void *self, int32_t dx, int32_t dy,
                      const uint8_t *src, int32_t w, int32_t h, int32_t stride,
                      uint8_t opa);
    void (*blit_rgb565)(void *self, int32_t dx, int32_t dy,
                        const uint8_t *src, int32_t w, int32_t h, int32_t stride,
                        uint8_t opa);
    void (*blit_rgb565a8)(void *self, int32_t dx, int32_t dy,
                          const uint8_t *rgb, int32_t rgb_stride,
                          const uint8_t *alpha, int32_t alpha_stride,
                          int32_t w, int32_t h, uint8_t opa);
    void (*set_clip)(void *self, int32_t x, int32_t y, int32_t w, int32_t h);
    void (*clip_reset)(void *self);
    /* Optional. Consume in order, respecting the current clip. */
    void (*coverage)(void *self, int32_t ox, int32_t oy, const vk_coverage_t *points,
                     uint32_t count, uint32_t rgba);
    vk_draw_scratch_t *(*scratch)(void *self);
} vk_draw_ops_t;

typedef struct {
    const vk_draw_ops_t *ops;
    void *self;
} vk_draw_target_t;

static inline void vk_draw_fill(const vk_draw_target_t *t, int32_t x, int32_t y, int32_t w, int32_t h,
                                uint32_t rgba, uint8_t opa)
{
    if(t && t->ops && t->ops->fill) t->ops->fill(t->self, x, y, w, h, rgba, opa);
}

static inline void vk_draw_blit_a8(const vk_draw_target_t *t, int32_t dx, int32_t dy,
                                   const uint8_t *mask, int32_t mw, int32_t mh, int32_t stride,
                                   uint32_t rgba, uint8_t opa)
{
    if(t && t->ops && t->ops->blit_a8)
        t->ops->blit_a8(t->self, dx, dy, mask, mw, mh, stride, rgba, opa);
}

static inline void vk_draw_blit_rgba(const vk_draw_target_t *t, int32_t dx, int32_t dy,
                                     const uint8_t *src, int32_t w, int32_t h, int32_t stride,
                                     uint8_t opa)
{
    if(t && t->ops && t->ops->blit_rgba)
        t->ops->blit_rgba(t->self, dx, dy, src, w, h, stride, opa);
}

static inline void vk_draw_rgb565_to_bgra(uint16_t c16, uint8_t a, uint8_t *out4)
{
    uint32_t r = (uint32_t)((c16 >> 11) & 0x1Fu);
    uint32_t g = (uint32_t)((c16 >> 5) & 0x3Fu);
    uint32_t b = (uint32_t)(c16 & 0x1Fu);
    out4[0] = (uint8_t)((b << 3) | (b >> 2));
    out4[1] = (uint8_t)((g << 2) | (g >> 4));
    out4[2] = (uint8_t)((r << 3) | (r >> 2));
    out4[3] = a;
}

static inline void vk_draw_blit_rgb565(const vk_draw_target_t *t, int32_t dx, int32_t dy,
                                       const uint8_t *src, int32_t w, int32_t h, int32_t stride,
                                       uint8_t opa)
{
    if(!t || !t->ops || !src || w <= 0 || h <= 0 || opa == 0u) return;
    if(t->ops->blit_rgb565) {
        t->ops->blit_rgb565(t->self, dx, dy, src, w, h, stride, opa);
        return;
    }
    if(!t->ops->blit_rgba) return;
    uint8_t strip[64 * 4];
    for(int32_t row = 0; row < h; row++) {
        const uint8_t *srow = src + (size_t)row * (size_t)stride;
        for(int32_t x = 0; x < w; x += 64) {
            int32_t n = (w - x) < 64 ? (w - x) : 64;
            for(int32_t i = 0; i < n; i++) {
                const uint8_t *p = srow + (size_t)(x + i) * 2u;
                uint16_t c16 = (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
                vk_draw_rgb565_to_bgra(c16, 255u, strip + (size_t)i * 4u);
            }
            t->ops->blit_rgba(t->self, dx + x, dy + row, strip, n, 1, n * 4, opa);
        }
    }
}

static inline void vk_draw_blit_rgb565a8(const vk_draw_target_t *t, int32_t dx, int32_t dy,
                                         const uint8_t *rgb, int32_t rgb_stride,
                                         const uint8_t *alpha, int32_t alpha_stride,
                                         int32_t w, int32_t h, uint8_t opa)
{
    if(!t || !t->ops || !rgb || !alpha || w <= 0 || h <= 0 || opa == 0u) return;
    if(t->ops->blit_rgb565a8) {
        t->ops->blit_rgb565a8(t->self, dx, dy, rgb, rgb_stride, alpha, alpha_stride, w, h, opa);
        return;
    }
    if(!t->ops->blit_rgba) return;
    uint8_t strip[64 * 4];
    for(int32_t row = 0; row < h; row++) {
        const uint8_t *rrow = rgb + (size_t)row * (size_t)rgb_stride;
        const uint8_t *arow = alpha + (size_t)row * (size_t)alpha_stride;
        for(int32_t x = 0; x < w; x += 64) {
            int32_t n = (w - x) < 64 ? (w - x) : 64;
            for(int32_t i = 0; i < n; i++) {
                const uint8_t *p = rrow + (size_t)(x + i) * 2u;
                uint16_t c16 = (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
                vk_draw_rgb565_to_bgra(c16, arow[x + i], strip + (size_t)i * 4u);
            }
            t->ops->blit_rgba(t->self, dx + x, dy + row, strip, n, 1, n * 4, opa);
        }
    }
}

static inline void vk_draw_set_clip(const vk_draw_target_t *t, int32_t x, int32_t y, int32_t w, int32_t h)
{
    if(t && t->ops && t->ops->set_clip) t->ops->set_clip(t->self, x, y, w, h);
}

static inline void vk_draw_clip_reset(const vk_draw_target_t *t)
{
    if(t && t->ops && t->ops->clip_reset) t->ops->clip_reset(t->self);
}

#endif
