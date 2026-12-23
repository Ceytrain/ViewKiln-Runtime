/*
 * ViewKiln ESP32-S3 Xtensa LX7 PIE (128-bit SIMD) + SWAR RGB565 Accelerated Backend
 * - Pure CPU-instruction level (zero OS headers: works on ESP-IDF, NuttX, and bare-metal).
 * - Zero malloc, zero mutable file-scope globals, exact clip-intersection contract.
 */
#include "viewkiln/backend/vk_backend_esp32s3_pie.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>

static inline uint16_t vk_pie_rgba_to_565(uint32_t rgba)
{
    uint32_t r = (rgba >> 24) & 0xffu;
    uint32_t g = (rgba >> 16) & 0xffu;
    uint32_t b = (rgba >> 8) & 0xffu;
    return (uint16_t)(((r & 0xf8u) << 8) | ((g & 0xfcu) << 3) | (b >> 3));
}

static inline uint32_t vk_pie_spread565(uint16_t px)
{
    return ((uint32_t)px | ((uint32_t)px << 16)) & 0x07e0f81fu;
}

static inline uint16_t vk_pie_pack565(uint32_t sp)
{
    uint32_t m = sp & 0x07e0f81fu;
    return (uint16_t)(m | (m >> 16));
}

/* 1-multiply SWAR RGB565 blend: a5 in [0..32], src_pre = vk_pie_spread565(src) * a5 */
static inline uint16_t vk_pie_blend565_pre(uint16_t dst, uint32_t src_pre, uint32_t inv_a5)
{
    uint32_t d = vk_pie_spread565(dst);
    return vk_pie_pack565((src_pre + d * inv_a5) >> 5);
}

static inline uint16_t vk_pie_blend565_a8(uint16_t dst, uint32_t src_sp, uint8_t a8)
{
    uint32_t a5 = ((uint32_t)a8 + 4u) >> 3;
    if(a5 == 0u) return dst;
    if(a5 >= 32u) return vk_pie_pack565(src_sp);
    uint32_t d = vk_pie_spread565(dst);
    return vk_pie_pack565((src_sp * a5 + d * (32u - a5)) >> 5);
}

static bool vk_pie_clip_rect(const vk_fb_target_t *fb,
                             int32_t *x, int32_t *y, int32_t *w, int32_t *h)
{
    if(fb == NULL || fb->pixels == NULL || fb->clip_empty ||
       *w <= 0 || *h <= 0 || fb->clip_w <= 0 || fb->clip_h <= 0)
        return false;
    int32_t x0 = *x > fb->clip_x ? *x : fb->clip_x;
    int32_t y0 = *y > fb->clip_y ? *y : fb->clip_y;
    int32_t x1 = (*x + *w) < (fb->clip_x + fb->clip_w) ? (*x + *w) : (fb->clip_x + fb->clip_w);
    int32_t y1 = (*y + *h) < (fb->clip_y + fb->clip_h) ? (*y + *h) : (fb->clip_y + fb->clip_h);
    if(x0 < 0) x0 = 0;
    if(y0 < 0) y0 = 0;
    if(x1 > fb->w) x1 = fb->w;
    if(y1 > fb->h) y1 = fb->h;
    if(x1 <= x0 || y1 <= y0) return false;
    *x = x0;
    *y = y0;
    *w = x1 - x0;
    *h = y1 - y0;
    return true;
}

static inline void vk_pie_fill_row_opaque(uint16_t *dst, int32_t count, uint16_t c16)
{
#if defined(__XTENSA__) && defined(CONFIG_IDF_TARGET_ESP32S3)
    /* Align destination to 16-byte boundary for 128-bit PIE vector stores */
    while(count > 0 && (((uintptr_t)dst & 15u) != 0u)) {
        *dst++ = c16;
        count--;
    }
    int32_t n_vec = count >> 3; /* 8 RGB565 pixels per 128-bit store */
    if(n_vec > 0) {
        uint16_t c_val = c16;
        __asm__ volatile(
            "ee.vldbc.16 q0, %2\n"
            "loopnez %1, 1f\n"
            "ee.vst.128.ip q0, %0, 16\n"
            "1:\n"
            : "+r"(dst)
            : "r"(n_vec), "r"(&c_val)
            : "memory"
        );
        count &= 7;
    }
#endif
    uint32_t c32 = (uint32_t)c16 | ((uint32_t)c16 << 16);
    if(count > 0 && (((uintptr_t)dst & 2u) != 0u)) {
        *dst++ = c16;
        count--;
    }
    uint32_t *d32 = (uint32_t *)dst;
    int32_t pairs = count >> 1;
    for(int32_t i = 0; i < pairs; i++) d32[i] = c32;
    if((count & 1) != 0) dst[count - 1] = c16;
}

static void vk_pie_fill(void *self, int32_t x, int32_t y, int32_t w, int32_t h,
                        uint32_t rgba, uint8_t opa)
{
    vk_fb_target_t *fb = (vk_fb_target_t *)self;
    if(fb == NULL) return;
    uint32_t a = ((rgba & 0xffu) * (uint32_t)opa) / 255u;
    if(a == 0u) return;
    if(!vk_pie_clip_rect(fb, &x, &y, &w, &h)) return;

    uint16_t c16 = vk_pie_rgba_to_565(rgba);
    uint16_t *pixels = (uint16_t *)fb->pixels;
    int32_t stride = fb->stride;

    if(a >= 255u) {
        for(int32_t row = 0; row < h; row++) {
            vk_pie_fill_row_opaque(pixels + (size_t)(y + row) * (size_t)stride + x, w, c16);
        }
    } else {
        uint32_t a5 = (a + 4u) >> 3;
        if(a5 == 0u) return;
        if(a5 >= 32u) {
            for(int32_t row = 0; row < h; row++) {
                vk_pie_fill_row_opaque(pixels + (size_t)(y + row) * (size_t)stride + x, w, c16);
            }
            return;
        }
        uint32_t inv_a5 = 32u - a5;
        uint32_t src_pre = vk_pie_spread565(c16) * a5;
        for(int32_t row = 0; row < h; row++) {
            uint16_t *dst = pixels + (size_t)(y + row) * (size_t)stride + x;
            int32_t i = 0;
            for(; i + 3 < w; i += 4) {
                dst[i]     = vk_pie_blend565_pre(dst[i],     src_pre, inv_a5);
                dst[i + 1] = vk_pie_blend565_pre(dst[i + 1], src_pre, inv_a5);
                dst[i + 2] = vk_pie_blend565_pre(dst[i + 2], src_pre, inv_a5);
                dst[i + 3] = vk_pie_blend565_pre(dst[i + 3], src_pre, inv_a5);
            }
            for(; i < w; i++) {
                dst[i] = vk_pie_blend565_pre(dst[i], src_pre, inv_a5);
            }
        }
    }
}

static void vk_pie_blit_a8(void *self, int32_t dx, int32_t dy,
                           const uint8_t *mask, int32_t mw, int32_t mh, int32_t stride,
                           uint32_t rgba, uint8_t opa)
{
    vk_fb_target_t *fb = (vk_fb_target_t *)self;
    if(fb == NULL || mask == NULL) return;
    uint32_t base_a = ((rgba & 0xffu) * (uint32_t)opa) / 255u;
    if(base_a == 0u || mw <= 0 || mh <= 0 || stride < mw) return;

    int32_t x = dx, y = dy, w = mw, h = mh;
    if(!vk_pie_clip_rect(fb, &x, &y, &w, &h)) return;
    int32_t sx = x - dx;
    int32_t sy = y - dy;

    uint16_t c16 = vk_pie_rgba_to_565(rgba);
    uint32_t src_sp = vk_pie_spread565(c16);
    uint16_t *pixels = (uint16_t *)fb->pixels;
    int32_t fb_stride = fb->stride;

    if(base_a >= 255u) {
        for(int32_t row = 0; row < h; row++) {
            const uint8_t *m = mask + (size_t)(sy + row) * (size_t)stride + sx;
            uint16_t *dst = pixels + (size_t)(y + row) * (size_t)fb_stride + x;
            int32_t i = 0;
            for(; i + 3 < w; i += 4) {
                uint8_t m0 = m[i], m1 = m[i + 1], m2 = m[i + 2], m3 = m[i + 3];
                if((m0 | m1 | m2 | m3) == 0u) continue;
                if((m0 & m1 & m2 & m3) == 255u) {
                    dst[i] = c16; dst[i + 1] = c16; dst[i + 2] = c16; dst[i + 3] = c16;
                    continue;
                }
                if(m0 != 0u) dst[i]     = (m0 == 255u) ? c16 : vk_pie_blend565_a8(dst[i],     src_sp, m0);
                if(m1 != 0u) dst[i + 1] = (m1 == 255u) ? c16 : vk_pie_blend565_a8(dst[i + 1], src_sp, m1);
                if(m2 != 0u) dst[i + 2] = (m2 == 255u) ? c16 : vk_pie_blend565_a8(dst[i + 2], src_sp, m2);
                if(m3 != 0u) dst[i + 3] = (m3 == 255u) ? c16 : vk_pie_blend565_a8(dst[i + 3], src_sp, m3);
            }
            for(; i < w; i++) {
                uint8_t mv = m[i];
                if(mv == 0u) continue;
                dst[i] = (mv == 255u) ? c16 : vk_pie_blend565_a8(dst[i], src_sp, mv);
            }
        }
    } else {
        for(int32_t row = 0; row < h; row++) {
            const uint8_t *m = mask + (size_t)(sy + row) * (size_t)stride + sx;
            uint16_t *dst = pixels + (size_t)(y + row) * (size_t)fb_stride + x;
            for(int32_t i = 0; i < w; i++) {
                uint8_t mv = m[i];
                if(mv == 0u) continue;
                uint8_t a8 = (uint8_t)((mv * base_a + 127u) / 255u);
                if(a8 != 0u) dst[i] = vk_pie_blend565_a8(dst[i], src_sp, a8);
            }
        }
    }
}

static void vk_pie_blit_rgba(void *self, int32_t dx, int32_t dy,
                             const uint8_t *src, int32_t sw, int32_t sh, int32_t stride,
                             uint8_t opa)
{
    vk_fb_target_t *fb = (vk_fb_target_t *)self;
    if(fb == NULL || src == NULL) return;
    if(opa == 0u || sw <= 0 || sh <= 0 || stride < sw * 4) return;

    int32_t x = dx, y = dy, w = sw, h = sh;
    if(!vk_pie_clip_rect(fb, &x, &y, &w, &h)) return;
    int32_t sx = x - dx;
    int32_t sy = y - dy;

    uint16_t *pixels = (uint16_t *)fb->pixels;
    int32_t fb_stride = fb->stride;

    for(int32_t row = 0; row < h; row++) {
        const uint8_t *s = src + (size_t)(sy + row) * (size_t)stride + (size_t)sx * 4u;
        uint16_t *dst = pixels + (size_t)(y + row) * (size_t)fb_stride + x;
        for(int32_t i = 0; i < w; i++) {
            uint8_t sa = s[3];
            if(sa != 0u) {
                /* Packed image assets and RGB565 fallback strips are BGRA. */
                uint16_t c16 = (uint16_t)(((uint32_t)(s[2] & 0xf8u) << 8) |
                                          ((uint32_t)(s[1] & 0xfcu) << 3) |
                                          ((uint32_t)s[0] >> 3));
                uint8_t a8 = (opa >= 255u) ? sa : (uint8_t)(((uint32_t)sa * (uint32_t)opa + 127u) / 255u);
                if(a8 >= 255u) dst[i] = c16;
                else if(a8 != 0u) dst[i] = vk_pie_blend565_a8(dst[i], vk_pie_spread565(c16), a8);
            }
            s += 4;
        }
    }
}

static void vk_pie_set_clip(void *self, int32_t x, int32_t y, int32_t w, int32_t h)
{
    vk_fb_target_draw((vk_fb_target_t *)self).ops->set_clip(self, x, y, w, h);
}

static void vk_pie_clip_reset(void *self)
{
    vk_fb_target_draw((vk_fb_target_t *)self).ops->clip_reset(self);
}

static void vk_pie_blit_rgb565(void *self, int32_t dx, int32_t dy,
                               const uint8_t *src, int32_t sw, int32_t sh, int32_t stride,
                               uint8_t opa)
{
    vk_fb_target_t *fb = (vk_fb_target_t *)self;
    if(fb == NULL || src == NULL || opa == 0u || sw <= 0 || sh <= 0 || stride < sw * 2) return;

    int32_t x = dx, y = dy, w = sw, h = sh;
    if(!vk_pie_clip_rect(fb, &x, &y, &w, &h)) return;
    int32_t sx = x - dx;
    int32_t sy = y - dy;

    uint16_t *pixels = (uint16_t *)fb->pixels;
    int32_t fb_stride = fb->stride;

    for(int32_t row = 0; row < h; row++) {
        const uint8_t *s = src + (size_t)(sy + row) * (size_t)stride + (size_t)sx * 2u;
        uint16_t *dst = pixels + (size_t)(y + row) * (size_t)fb_stride + x;
        if(opa >= 255u) {
            memcpy(dst, s, (size_t)w * 2u);
        } else {
            for(int32_t i = 0; i < w; i++) {
                uint16_t c16 = (uint16_t)((uint16_t)s[i * 2] | ((uint16_t)s[i * 2 + 1] << 8));
                dst[i] = vk_pie_blend565_a8(dst[i], vk_pie_spread565(c16), opa);
            }
        }
    }
}

static void vk_pie_blit_rgb565a8(void *self, int32_t dx, int32_t dy,
                                 const uint8_t *rgb, int32_t rgb_stride,
                                 const uint8_t *alpha, int32_t alpha_stride,
                                 int32_t sw, int32_t sh, uint8_t opa)
{
    vk_fb_target_t *fb = (vk_fb_target_t *)self;
    if(fb == NULL || rgb == NULL || alpha == NULL || opa == 0u || sw <= 0 || sh <= 0) return;

    int32_t x = dx, y = dy, w = sw, h = sh;
    if(!vk_pie_clip_rect(fb, &x, &y, &w, &h)) return;
    int32_t sx = x - dx;
    int32_t sy = y - dy;

    uint16_t *pixels = (uint16_t *)fb->pixels;
    int32_t fb_stride = fb->stride;

    for(int32_t row = 0; row < h; row++) {
        const uint8_t *r = rgb + (size_t)(sy + row) * (size_t)rgb_stride + (size_t)sx * 2u;
        const uint8_t *a = alpha + (size_t)(sy + row) * (size_t)alpha_stride + (size_t)sx;
        uint16_t *dst = pixels + (size_t)(y + row) * (size_t)fb_stride + x;
        for(int32_t i = 0; i < w; i++) {
            uint8_t sa = a[i];
            if(sa == 0u) continue;
            uint8_t eff = (opa >= 255u) ? sa : (uint8_t)(((uint32_t)sa * (uint32_t)opa + 127u) / 255u);
            if(eff == 0u) continue;
            uint16_t c16 = (uint16_t)((uint16_t)r[i * 2] | ((uint16_t)r[i * 2 + 1] << 8));
            if(eff >= 255u) dst[i] = c16;
            else dst[i] = vk_pie_blend565_a8(dst[i], vk_pie_spread565(c16), eff);
        }
    }
}

static const vk_draw_ops_t vk_esp32s3_pie_ops = {
    .fill          = vk_pie_fill,
    .blit_a8       = vk_pie_blit_a8,
    .blit_rgba     = vk_pie_blit_rgba,
    .blit_rgb565   = vk_pie_blit_rgb565,
    .blit_rgb565a8 = vk_pie_blit_rgb565a8,
    .set_clip      = vk_pie_set_clip,
    .clip_reset    = vk_pie_clip_reset,
};

vk_draw_target_t vk_esp32s3_pie_target_draw(vk_fb_target_t *fb)
{
    if(fb == NULL) return (vk_draw_target_t){ .ops = NULL, .self = NULL };
    return (vk_draw_target_t){ .ops = &vk_esp32s3_pie_ops, .self = fb };
}
