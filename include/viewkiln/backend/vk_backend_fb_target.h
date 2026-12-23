/* Caller-owned software framebuffer. */
#ifndef VK_BACKEND_FB_TARGET_H
#define VK_BACKEND_FB_TARGET_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "viewkiln/backend/vk_backend_draw.h"

/* Packed pixel formats */
typedef enum {
    VK_FB_FMT_RGB565    = 0,  /* 16-bit RGB565 */
    VK_FB_FMT_RGB888    = 1,  /* 24-bit packed RGB888 (R,G,B) */
    VK_FB_FMT_XRGB8888  = 2,  /* 32-bit XRGB8888 (0xFFRRGGBB / LE: B,G,R,X) */
    VK_FB_FMT_RGB332    = 3,  /* 8-bit RGB332 */
    VK_FB_FMT_GRAY8     = 4,  /* 8-bit gray */
    VK_FB_FMT_GRAY2     = 5,  /* 4 pixels per byte, MSB first */
    VK_FB_FMT_MONO1     = 6,  /* 8 pixels per byte, MSB first */
    VK_FB_FMT_PAL2_BWR  = 7,  /* Black, white and red */
    VK_FB_FMT_PAL2_BWRY = 8,  /* Black, white, red and yellow */
} vk_fb_format_t;

typedef struct {
    uint16_t *pixels;
    int32_t w, h, stride;
    int32_t clip_x, clip_y, clip_w, clip_h;
    bool clip_empty;
} vk_fb_target_t;

/* Bind RGB565 storage. */
void vk_fb_target_init(vk_fb_target_t *fb, uint16_t *pixels, int32_t w, int32_t h);

/* Borrow the draw interface. */
vk_draw_target_t vk_fb_target_draw(vk_fb_target_t *fb);

/* Multiformat software target */
typedef struct {
    uint8_t *pixels;
    int32_t w, h;
    size_t stride_bytes;
    vk_fb_format_t format;
    int32_t clip_x, clip_y, clip_w, clip_h;
    bool clip_empty;
    bool dither;              /* Monochrome dithering */
} vk_color_fb_target_t;

/* Normalize a format identifier. */
vk_fb_format_t vk_color_fb_normalize_format(uint32_t format);

/* Packed bytes per row */
size_t vk_color_fb_stride_bytes(vk_fb_format_t format, int32_t w);

/* Framebuffer byte count */
size_t vk_color_fb_buffer_bytes(vk_fb_format_t format, int32_t w, int32_t h);

/* Bind caller-owned storage. */
bool vk_color_fb_target_init(vk_color_fb_target_t *fb, void *pixels, size_t buffer_bytes,
                             int32_t w, int32_t h, size_t stride_bytes, vk_fb_format_t format);

/* Borrow the draw interface. */
vk_draw_target_t vk_color_fb_target_draw(vk_color_fb_target_t *fb);

/* Convert a range of rows. */
void vk_color_fb_to_rgba8888_rows(const vk_color_fb_target_t *fb, int32_t first_row,
                                  int32_t rows, uint8_t *dst_rgba);

#endif /* VK_BACKEND_FB_TARGET_H */
