#include <stddef.h>
#include "viewkiln/backend/vk_backend_fb_target.h"
#include <string.h>

static void vk_fb_clip_reset_impl(void *self)
{
    vk_fb_target_t *fb = (vk_fb_target_t *)self;
    if(fb == NULL) return;
    fb->clip_x = 0;
    fb->clip_y = 0;
    fb->clip_w = fb->w > 0 ? fb->w : 0;
    fb->clip_h = fb->h > 0 ? fb->h : 0;
    fb->clip_empty = (fb->clip_w <= 0 || fb->clip_h <= 0);
}

static void vk_fb_set_clip_impl(void *self, int32_t x, int32_t y, int32_t w, int32_t h)
{
    vk_fb_target_t *fb = (vk_fb_target_t *)self;
    if(fb == NULL) return;
    if(fb->clip_empty || w <= 0 || h <= 0 || fb->clip_w <= 0 || fb->clip_h <= 0) {
        fb->clip_x = 0;
        fb->clip_y = 0;
        fb->clip_w = 0;
        fb->clip_h = 0;
        fb->clip_empty = true;
        return;
    }

    int64_t x1 = x;
    int64_t y1 = y;
    int64_t x2 = (int64_t)x + w;
    int64_t y2 = (int64_t)y + h;
    int64_t cx1 = fb->clip_x;
    int64_t cy1 = fb->clip_y;
    int64_t cx2 = cx1 + fb->clip_w;
    int64_t cy2 = cy1 + fb->clip_h;

    if(x1 < cx1) x1 = cx1;
    if(y1 < cy1) y1 = cy1;
    if(x2 > cx2) x2 = cx2;
    if(y2 > cy2) y2 = cy2;

    if(x2 <= x1 || y2 <= y1) {
        fb->clip_x = 0;
        fb->clip_y = 0;
        fb->clip_w = 0;
        fb->clip_h = 0;
        fb->clip_empty = true;
        return;
    }

    fb->clip_x = (int32_t)x1;
    fb->clip_y = (int32_t)y1;
    fb->clip_w = (int32_t)(x2 - x1);
    fb->clip_h = (int32_t)(y2 - y1);
    fb->clip_empty = false;
}

static void vk_fb_clamp_rect(const vk_fb_target_t *fb, int32_t *x, int32_t *y, int32_t *w, int32_t *h)
{
    if(fb == NULL || fb->pixels == NULL || fb->clip_empty ||
       *w <= 0 || *h <= 0 || fb->clip_w <= 0 || fb->clip_h <= 0 ||
       fb->w <= 0 || fb->h <= 0 || fb->stride <= 0) {
        *w = 0;
        *h = 0;
        return;
    }

    int64_t x1 = *x, y1 = *y;
    int64_t x2 = (int64_t)*x + *w;
    int64_t y2 = (int64_t)*y + *h;

    int64_t cx1 = fb->clip_x;
    int64_t cy1 = fb->clip_y;
    int64_t cx2 = cx1 + fb->clip_w;
    int64_t cy2 = cy1 + fb->clip_h;

    if(cx1 < 0) cx1 = 0;
    if(cy1 < 0) cy1 = 0;
    if(cx2 > fb->w) cx2 = fb->w;
    if(cy2 > fb->h) cy2 = fb->h;

    if(x1 < cx1) x1 = cx1;
    if(y1 < cy1) y1 = cy1;
    if(x2 > cx2) x2 = cx2;
    if(y2 > cy2) y2 = cy2;

    if(x2 <= x1 || y2 <= y1) {
        *w = 0;
        *h = 0;
        return;
    }

    *x = (int32_t)x1;
    *y = (int32_t)y1;
    *w = (int32_t)(x2 - x1);
    *h = (int32_t)(y2 - y1);
}

static uint16_t vk_backend_fb_to565(uint32_t rgba)
{
    uint32_t r = (rgba >> 24) & 0xFFu;
    uint32_t g = (rgba >> 16) & 0xFFu;
    uint32_t b = (rgba >>  8) & 0xFFu;
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

static inline uint16_t vk_backend_blend565(uint16_t dst, uint16_t src, uint32_t a)
{
    if(a >= 255u) return src;
    if(a == 0u)   return dst;

    uint32_t ia = 256u - a;
    uint32_t dr = (dst >> 11) & 0x1Fu;
    uint32_t dg = (dst >>  5) & 0x3Fu;
    uint32_t db =  dst        & 0x1Fu;
    uint32_t sr = (src >> 11) & 0x1Fu;
    uint32_t sg = (src >>  5) & 0x3Fu;
    uint32_t sb =  src        & 0x1Fu;

    uint32_t r = (dr * ia + sr * a) >> 8;
    uint32_t g = (dg * ia + sg * a) >> 8;
    uint32_t b = (db * ia + sb * a) >> 8;

    return (uint16_t)((r << 11) | (g << 5) | b);
}

static void vk_fb_fill_impl(void *self, int32_t x, int32_t y, int32_t w, int32_t h,
                            uint32_t rgba, uint8_t opa)
{
    vk_fb_target_t *fb = (vk_fb_target_t *)self;
    if(fb == NULL || fb->pixels == NULL || opa == 0) return;
    uint16_t c = vk_backend_fb_to565(rgba);

    vk_fb_clamp_rect(fb, &x, &y, &w, &h);
    if(w <= 0 || h <= 0) return;

    for(int32_t j = 0; j < h; j++) {
        uint16_t *row = fb->pixels + (size_t)(y + j) * (size_t)fb->stride + x;
        if(opa >= 255) {
            int32_t i = 0;
            if((((uintptr_t)row) & 3u) != 0u && i < w) {
                row[i++] = c;
            }
            uint32_t c2 = ((uint32_t)c << 16) | (uint32_t)c;
            uint32_t *row32 = (uint32_t *)(row + i);
            int32_t pairs = (w - i) >> 1;
            for(int32_t p = 0; p < pairs; p++) row32[p] = c2;
            i += pairs << 1;
            if(i < w) row[i] = c;
        }
        else {
            for(int32_t i = 0; i < w; i++) row[i] = vk_backend_blend565(row[i], c, opa);
        }
    }
}

static void vk_fb_blit_rgba_impl(void *self, int32_t dx, int32_t dy,
                                 const uint8_t *src, int32_t w, int32_t h, int32_t stride,
                                 uint8_t opa)
{
    vk_fb_target_t *fb = (vk_fb_target_t *)self;
    if(fb == NULL || fb->pixels == NULL || src == NULL || opa == 0) return;

    int32_t x0 = dx, y0 = dy, cw = w, ch = h;
    vk_fb_clamp_rect(fb, &x0, &y0, &cw, &ch);
    if(cw <= 0 || ch <= 0) return;

    for(int32_t y = y0; y < y0 + ch; y++) {
        const uint8_t *srow = src + (size_t)(y - dy) * (size_t)stride;
        uint16_t *drow = fb->pixels + (size_t)y * (size_t)fb->stride;

        for(int32_t x = x0; x < x0 + cw; x++) {
            const uint8_t *p = srow + (size_t)(x - dx) * 4u;
            uint32_t a = p[3];
            if(opa < 255) a = a * opa / 255u;
            if(a == 0) continue;

            uint32_t rgba = ((uint32_t)p[2] << 24) | ((uint32_t)p[1] << 16) |
                            ((uint32_t)p[0] << 8) | 0xFFu;
            drow[x] = vk_backend_blend565(drow[x], vk_backend_fb_to565(rgba), a);
        }
    }
}

static inline void vk_fb_blend_2x2(uint16_t *row, int32_t stride, uint16_t c, const uint8_t *mask)
{
    if(mask[0]) row[0] = vk_backend_blend565(row[0], c, mask[0]);
    if(mask[1]) row[1] = vk_backend_blend565(row[1], c, mask[1]);
    row += stride;
    if(mask[2]) row[0] = vk_backend_blend565(row[0], c, mask[2]);
    if(mask[3]) row[1] = vk_backend_blend565(row[1], c, mask[3]);
}

static void vk_fb_blit_a8_impl(void *self, int32_t dx, int32_t dy,
                               const uint8_t *mask, int32_t mw, int32_t mh, int32_t stride,
                               uint32_t rgba, uint8_t opa)
{
    vk_fb_target_t *fb = (vk_fb_target_t *)self;
    if(fb == NULL || fb->pixels == NULL || mask == NULL || opa == 0) return;
    uint16_t c = vk_backend_fb_to565(rgba);

    /* A fully visible bilinear footprint needs no clipped scanline loop. */
    if(mw == 2 && mh == 2 && stride == 2 && opa == 255 && !fb->clip_empty &&
       dx >= 0 && dy >= 0 && fb->stride > 0 && fb->w > 1 && fb->h > 1 &&
       dx < fb->w - 1 && dy < fb->h - 1 &&
       dx >= fb->clip_x && dy >= fb->clip_y &&
       (int64_t)dx + 2 <= (int64_t)fb->clip_x + fb->clip_w &&
       (int64_t)dy + 2 <= (int64_t)fb->clip_y + fb->clip_h) {
        uint16_t *row = fb->pixels + (size_t)dy * fb->stride + dx;
        vk_fb_blend_2x2(row, fb->stride, c, mask);
        return;
    }

    int32_t x0 = dx, y0 = dy, w = mw, h = mh;
    vk_fb_clamp_rect(fb, &x0, &y0, &w, &h);
    if(w <= 0 || h <= 0) return;

    for(int32_t y = y0; y < y0 + h; y++) {
        const uint8_t *srow = mask + (size_t)(y - dy) * (size_t)stride;
        uint16_t *drow = fb->pixels + (size_t)y * (size_t)fb->stride;

        for(int32_t x = x0; x < x0 + w; x++) {
            uint32_t a = srow[x - dx];
            if(opa < 255) a = a * opa / 255u;
            if(a == 0) continue;

            drow[x] = vk_backend_blend565(drow[x], c, a);
        }
    }
}

static void vk_fb_blit_rgb565_impl(void *self, int32_t dx, int32_t dy,
                                   const uint8_t *src, int32_t w, int32_t h, int32_t stride,
                                   uint8_t opa)
{
    vk_fb_target_t *fb = (vk_fb_target_t *)self;
    if(fb == NULL || fb->pixels == NULL || src == NULL || opa == 0) return;

    int32_t x0 = dx, y0 = dy, cw = w, ch = h;
    vk_fb_clamp_rect(fb, &x0, &y0, &cw, &ch);
    if(cw <= 0 || ch <= 0) return;

    for(int32_t y = y0; y < y0 + ch; y++) {
        const uint8_t *srow = src + (size_t)(y - dy) * (size_t)stride + (size_t)(x0 - dx) * 2u;
        uint16_t *drow = fb->pixels + (size_t)y * (size_t)fb->stride + x0;
        if(opa == 255) {
            memcpy(drow, srow, (size_t)cw * 2u);
        } else {
            for(int32_t i = 0; i < cw; i++) {
                uint16_t c16 = (uint16_t)((uint16_t)srow[i * 2] | ((uint16_t)srow[i * 2 + 1] << 8));
                drow[i] = vk_backend_blend565(drow[i], c16, opa);
            }
        }
    }
}

static void vk_fb_blit_rgb565a8_impl(void *self, int32_t dx, int32_t dy,
                                     const uint8_t *rgb, int32_t rgb_stride,
                                     const uint8_t *alpha, int32_t alpha_stride,
                                     int32_t w, int32_t h, uint8_t opa)
{
    vk_fb_target_t *fb = (vk_fb_target_t *)self;
    if(fb == NULL || fb->pixels == NULL || rgb == NULL || alpha == NULL || opa == 0) return;

    int32_t x0 = dx, y0 = dy, cw = w, ch = h;
    vk_fb_clamp_rect(fb, &x0, &y0, &cw, &ch);
    if(cw <= 0 || ch <= 0) return;

    for(int32_t y = y0; y < y0 + ch; y++) {
        const uint8_t *rrow = rgb + (size_t)(y - dy) * (size_t)rgb_stride + (size_t)(x0 - dx) * 2u;
        const uint8_t *arow = alpha + (size_t)(y - dy) * (size_t)alpha_stride + (size_t)(x0 - dx);
        uint16_t *drow = fb->pixels + (size_t)y * (size_t)fb->stride + x0;
        for(int32_t i = 0; i < cw; i++) {
            uint32_t a = arow[i];
            if(opa < 255) a = a * opa / 255u;
            if(a == 0) continue;
            uint16_t c16 = (uint16_t)((uint16_t)rrow[i * 2] | ((uint16_t)rrow[i * 2 + 1] << 8));
            if(a >= 255) drow[i] = c16;
            else drow[i] = vk_backend_blend565(drow[i], c16, a);
        }
    }
}

/* Blend in submission order, including overlapping footprints. Only edges
 * need the general clipped path. No intermediate mask or framebuffer copy. */
static void vk_fb_coverage(void *self, int32_t ox, int32_t oy,
                           const vk_coverage_t *points, uint32_t count, uint32_t rgba)
{
    vk_fb_target_t *fb = (vk_fb_target_t *)self;
    if(!fb || !fb->pixels || fb->clip_empty || !points) return;
    int32_t l = fb->clip_x, top = fb->clip_y, w = fb->clip_w, h = fb->clip_h;
    vk_fb_clamp_rect(fb, &l, &top, &w, &h);
    if(w <= 0 || h <= 0) return;
    int32_t r = l + w - 1, bottom = top + h - 1;
    uint16_t c = vk_backend_fb_to565(rgba);
    for(uint32_t i = 0; i < count; ++i) {
        int32_t y = oy + points[i].y;
        if(y < top - 1 || y > bottom) continue;
        int32_t x = ox + points[i].x;
        if(x < l - 1 || x > r) continue;
        const uint8_t *a = points[i].a;
        if(x < l || y < top || x == r || y == bottom) {
            vk_fb_blit_a8_impl(self, x, y, a, 2, 2, 2, rgba, 255);
            continue;
        }
        uint16_t *row = fb->pixels + (size_t)y * fb->stride + x;
        vk_fb_blend_2x2(row, fb->stride, c, a);
    }
}

static const vk_draw_ops_t vk_fb_target_ops = {
    .coverage = vk_fb_coverage,
    .fill = vk_fb_fill_impl,
    .blit_a8 = vk_fb_blit_a8_impl,
    .blit_rgba = vk_fb_blit_rgba_impl,
    .blit_rgb565 = vk_fb_blit_rgb565_impl,
    .blit_rgb565a8 = vk_fb_blit_rgb565a8_impl,
    .set_clip = vk_fb_set_clip_impl,
    .clip_reset = vk_fb_clip_reset_impl,
};

void vk_fb_target_init(vk_fb_target_t *fb, uint16_t *pixels, int32_t w, int32_t h)
{
    if(fb == NULL) return;
    fb->pixels = pixels;
    fb->w = w > 0 ? w : 0;
    fb->h = h > 0 ? h : 0;
    fb->stride = fb->w;
    vk_fb_clip_reset_impl(fb);
}

vk_draw_target_t vk_fb_target_draw(vk_fb_target_t *fb)
{
    return (vk_draw_target_t){ .ops = fb != NULL ? &vk_fb_target_ops : NULL, .self = fb };
}

static const uint8_t vk_bayer4x4[16] = {
      8u, 136u,  40u, 168u,
    200u,  72u, 232u, 104u,
     56u, 184u,  24u, 152u,
    248u, 120u, 216u,  88u,
};

static const uint8_t vk_pal2_rgb[4][3] = {
    {   0u,   0u,   0u },
    { 255u, 255u, 255u },
    { 220u,  30u,  30u },
    { 245u, 210u,  30u },
};

vk_fb_format_t vk_color_fb_normalize_format(uint32_t format)
{
    if(format <= (uint32_t)VK_FB_FMT_PAL2_BWRY) return (vk_fb_format_t)format;
    return VK_FB_FMT_RGB565;
}

size_t vk_color_fb_stride_bytes(vk_fb_format_t format, int32_t w)
{
    if(w <= 0) return 0u;
    uint64_t wu = (uint64_t)(uint32_t)w;
    uint64_t stride = 0u;
    switch(format) {
        case VK_FB_FMT_RGB565:    stride = wu * 2u; break;
        case VK_FB_FMT_RGB888:    stride = wu * 3u; break;
        case VK_FB_FMT_XRGB8888:  stride = wu * 4u; break;
        case VK_FB_FMT_RGB332:
        case VK_FB_FMT_GRAY8:     stride = wu; break;
        case VK_FB_FMT_GRAY2:
        case VK_FB_FMT_PAL2_BWR:
        case VK_FB_FMT_PAL2_BWRY: stride = (wu + 3u) >> 2; break;
        case VK_FB_FMT_MONO1:     stride = (wu + 7u) >> 3; break;
        default:                  stride = wu * 2u; break;
    }
    if(stride > (uint64_t)(~(size_t)0u)) return 0u;
    return (size_t)stride;
}

size_t vk_color_fb_buffer_bytes(vk_fb_format_t format, int32_t w, int32_t h)
{
    if(w <= 0 || h <= 0) return 0u;
    size_t stride = vk_color_fb_stride_bytes(format, w);
    if(stride == 0u) return 0u;
    uint64_t hu = (uint64_t)(uint32_t)h;
    if((uint64_t)stride > (uint64_t)(~(size_t)0u) / hu) return 0u;
    return (size_t)((uint64_t)stride * hu);
}

static void vk_color_fb_clip_reset_impl(void *self)
{
    vk_color_fb_target_t *fb = (vk_color_fb_target_t *)self;
    if(fb == NULL) return;
    fb->clip_x = 0;
    fb->clip_y = 0;
    fb->clip_w = fb->w > 0 ? fb->w : 0;
    fb->clip_h = fb->h > 0 ? fb->h : 0;
    fb->clip_empty = (fb->clip_w <= 0 || fb->clip_h <= 0);
}

static void vk_color_fb_set_clip_impl(void *self, int32_t x, int32_t y, int32_t w, int32_t h)
{
    vk_color_fb_target_t *fb = (vk_color_fb_target_t *)self;
    if(fb == NULL) return;
    if(fb->clip_empty || w <= 0 || h <= 0 || fb->clip_w <= 0 || fb->clip_h <= 0) {
        fb->clip_x = 0;
        fb->clip_y = 0;
        fb->clip_w = 0;
        fb->clip_h = 0;
        fb->clip_empty = true;
        return;
    }

    int64_t x1 = x;
    int64_t y1 = y;
    int64_t x2 = (int64_t)x + w;
    int64_t y2 = (int64_t)y + h;
    int64_t cx1 = fb->clip_x;
    int64_t cy1 = fb->clip_y;
    int64_t cx2 = cx1 + fb->clip_w;
    int64_t cy2 = cy1 + fb->clip_h;

    if(x1 < cx1) x1 = cx1;
    if(y1 < cy1) y1 = cy1;
    if(x2 > cx2) x2 = cx2;
    if(y2 > cy2) y2 = cy2;

    if(x2 <= x1 || y2 <= y1) {
        fb->clip_x = 0;
        fb->clip_y = 0;
        fb->clip_w = 0;
        fb->clip_h = 0;
        fb->clip_empty = true;
        return;
    }

    fb->clip_x = (int32_t)x1;
    fb->clip_y = (int32_t)y1;
    fb->clip_w = (int32_t)(x2 - x1);
    fb->clip_h = (int32_t)(y2 - y1);
    fb->clip_empty = false;
}

static void vk_color_fb_clamp_rect(const vk_color_fb_target_t *fb,
                                   int32_t *x, int32_t *y, int32_t *w, int32_t *h)
{
    if(fb == NULL || fb->pixels == NULL || fb->clip_empty ||
       *w <= 0 || *h <= 0 || fb->clip_w <= 0 || fb->clip_h <= 0 ||
       fb->w <= 0 || fb->h <= 0 || fb->stride_bytes == 0u) {
        *w = 0;
        *h = 0;
        return;
    }

    int64_t x1 = *x, y1 = *y;
    int64_t x2 = (int64_t)*x + *w;
    int64_t y2 = (int64_t)*y + *h;

    int64_t cx1 = fb->clip_x;
    int64_t cy1 = fb->clip_y;
    int64_t cx2 = cx1 + fb->clip_w;
    int64_t cy2 = cy1 + fb->clip_h;

    if(cx1 < 0) cx1 = 0;
    if(cy1 < 0) cy1 = 0;
    if(cx2 > fb->w) cx2 = fb->w;
    if(cy2 > fb->h) cy2 = fb->h;

    if(x1 < cx1) x1 = cx1;
    if(y1 < cy1) y1 = cy1;
    if(x2 > cx2) x2 = cx2;
    if(y2 > cy2) y2 = cy2;

    if(x2 <= x1 || y2 <= y1) {
        *w = 0;
        *h = 0;
        return;
    }

    *x = (int32_t)x1;
    *y = (int32_t)y1;
    *w = (int32_t)(x2 - x1);
    *h = (int32_t)(y2 - y1);
}

static inline uint32_t vk_rgb_to_luma(uint32_t r, uint32_t g, uint32_t b)
{
    return (77u * r + 150u * g + 29u * b) >> 8;
}

static inline uint8_t vk_rgb_to_rgb332(uint32_t r, uint32_t g, uint32_t b)
{
    return (uint8_t)((r & 0xE0u) | ((g >> 3) & 0x1Cu) | (b >> 6));
}

static inline void vk_rgb332_to_rgb(uint8_t v, uint32_t *r, uint32_t *g, uint32_t *b)
{
    uint32_t r3 = (uint32_t)(v & 0xE0u);
    uint32_t g3 = (uint32_t)(v & 0x1Cu);
    uint32_t b2 = (uint32_t)(v & 0x03u);
    *r = r3 | (r3 >> 3) | (r3 >> 6);
    *g = (g3 << 3) | g3 | (g3 >> 3);
    *b = b2 * 85u;
}

static inline uint8_t vk_rgb_nearest_pal2(uint32_t r, uint32_t g, uint32_t b, uint32_t count)
{
    uint8_t best = 0u;
    uint32_t best_dist = 0xFFFFFFFFu;
    for(uint32_t i = 0u; i < count; i++) {
        int32_t dr = (int32_t)r - (int32_t)vk_pal2_rgb[i][0];
        int32_t dg = (int32_t)g - (int32_t)vk_pal2_rgb[i][1];
        int32_t db = (int32_t)b - (int32_t)vk_pal2_rgb[i][2];
        uint32_t dist = (uint32_t)(dr * dr + dg * dg + db * db);
        if(dist < best_dist) {
            best_dist = dist;
            best = (uint8_t)i;
        }
    }
    return best;
}

static inline void vk_color_fb_blend_px(const vk_color_fb_target_t *fb,
                                        uint8_t *row, int32_t x, int32_t y,
                                        uint32_t sr, uint32_t sg, uint32_t sb,
                                        uint32_t a, bool allow_dither)
{
    if(a == 0u) return;

    switch(fb->format) {
        case VK_FB_FMT_XRGB8888: {
            uint8_t *p = row + (size_t)x * 4u;
            if(a >= 255u) {
                p[0] = (uint8_t)sb;
                p[1] = (uint8_t)sg;
                p[2] = (uint8_t)sr;
                p[3] = 0xFFu;
            } else {
                uint32_t ia = 256u - a;
                p[0] = (uint8_t)((p[0] * ia + sb * a) >> 8);
                p[1] = (uint8_t)((p[1] * ia + sg * a) >> 8);
                p[2] = (uint8_t)((p[2] * ia + sr * a) >> 8);
                p[3] = 0xFFu;
            }
            break;
        }
        case VK_FB_FMT_RGB888: {
            uint8_t *p = row + (size_t)x * 3u;
            if(a >= 255u) {
                p[0] = (uint8_t)sr;
                p[1] = (uint8_t)sg;
                p[2] = (uint8_t)sb;
            } else {
                uint32_t ia = 256u - a;
                p[0] = (uint8_t)((p[0] * ia + sr * a) >> 8);
                p[1] = (uint8_t)((p[1] * ia + sg * a) >> 8);
                p[2] = (uint8_t)((p[2] * ia + sb * a) >> 8);
            }
            break;
        }
        case VK_FB_FMT_RGB565: {
            uint8_t *p = row + (size_t)x * 2u;
            uint16_t src565 = (uint16_t)(((sr >> 3) << 11) | ((sg >> 2) << 5) | (sb >> 3));
            uint16_t out565;
            if(a >= 255u) {
                out565 = src565;
            } else {
                uint16_t dst565 = (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
                out565 = vk_backend_blend565(dst565, src565, a);
            }
            p[0] = (uint8_t)(out565 & 0xFFu);
            p[1] = (uint8_t)(out565 >> 8);
            break;
        }
        case VK_FB_FMT_RGB332: {
            if(a >= 255u) {
                row[x] = vk_rgb_to_rgb332(sr, sg, sb);
            } else {
                uint32_t dr, dg, db;
                vk_rgb332_to_rgb(row[x], &dr, &dg, &db);
                uint32_t ia = 256u - a;
                uint32_t r = (dr * ia + sr * a) >> 8;
                uint32_t g = (dg * ia + sg * a) >> 8;
                uint32_t b = (db * ia + sb * a) >> 8;
                row[x] = vk_rgb_to_rgb332(r, g, b);
            }
            break;
        }
        case VK_FB_FMT_GRAY8: {
            uint32_t sl = vk_rgb_to_luma(sr, sg, sb);
            if(a >= 255u) {
                row[x] = (uint8_t)sl;
            } else {
                uint32_t ia = 256u - a;
                row[x] = (uint8_t)((row[x] * ia + sl * a) >> 8);
            }
            break;
        }
        case VK_FB_FMT_GRAY2: {
            size_t bi = (size_t)x >> 2;
            uint32_t shift = 6u - ((uint32_t)(x & 3) << 1);
            uint32_t sl = vk_rgb_to_luma(sr, sg, sb);
            uint32_t out_l;
            if(a >= 255u) {
                out_l = sl;
            } else {
                uint32_t dl = ((uint32_t)(row[bi] >> shift) & 3u) * 85u;
                uint32_t ia = 256u - a;
                out_l = (dl * ia + sl * a) >> 8;
            }
            uint32_t q = (out_l * 3u + 127u) / 255u;
            if(q > 3u) q = 3u;
            row[bi] = (uint8_t)((row[bi] & ~(3u << shift)) | (q << shift));
            break;
        }
        case VK_FB_FMT_MONO1: {
            size_t bi = (size_t)x >> 3;
            uint8_t mask = (uint8_t)(0x80u >> (x & 7));
            uint32_t sl = vk_rgb_to_luma(sr, sg, sb);
            uint32_t out_l;
            if(a >= 255u) {
                out_l = sl;
            } else {
                uint32_t dl = (row[bi] & mask) ? 255u : 0u;
                uint32_t ia = 256u - a;
                out_l = (dl * ia + sl * a) >> 8;
            }
            uint32_t thresh = (allow_dither && fb->dither)
                                  ? (uint32_t)vk_bayer4x4[((y & 3) << 2) | (x & 3)]
                                  : 128u;
            if(out_l >= thresh) row[bi] |= mask;
            else                row[bi] &= (uint8_t)~mask;
            break;
        }
        case VK_FB_FMT_PAL2_BWR:
        case VK_FB_FMT_PAL2_BWRY: {
            uint32_t pal_count = (fb->format == VK_FB_FMT_PAL2_BWR) ? 3u : 4u;
            size_t bi = (size_t)x >> 2;
            uint32_t shift = 6u - ((uint32_t)(x & 3) << 1);
            uint32_t rr = sr, gg = sg, bb = sb;
            if(a < 255u) {
                uint32_t idx = (uint32_t)(row[bi] >> shift) & 3u;
                if(idx >= pal_count) idx = 0u;
                uint32_t ia = 256u - a;
                rr = (vk_pal2_rgb[idx][0] * ia + sr * a) >> 8;
                gg = (vk_pal2_rgb[idx][1] * ia + sg * a) >> 8;
                bb = (vk_pal2_rgb[idx][2] * ia + sb * a) >> 8;
            }
            uint32_t q = vk_rgb_nearest_pal2(rr, gg, bb, pal_count);
            row[bi] = (uint8_t)((row[bi] & ~(3u << shift)) | (q << shift));
            break;
        }
        default:
            break;
    }
}

static void vk_color_fb_fill_impl(void *self, int32_t x, int32_t y, int32_t w, int32_t h,
                                  uint32_t rgba, uint8_t opa)
{
    vk_color_fb_target_t *fb = (vk_color_fb_target_t *)self;
    if(fb == NULL || fb->pixels == NULL || opa == 0u) return;

    vk_color_fb_clamp_rect(fb, &x, &y, &w, &h);
    if(w <= 0 || h <= 0) return;

    uint32_t sr = (rgba >> 24) & 0xFFu;
    uint32_t sg = (rgba >> 16) & 0xFFu;
    uint32_t sb = (rgba >>  8) & 0xFFu;

    /* Pack once with the scalar codec. Packed bits and position-dependent
       dithering still need the original per-pixel path. Rows may be unaligned. */
    if(opa == 255u) {
        size_t step = 0;
        switch(fb->format) {
            case VK_FB_FMT_GRAY8:
            case VK_FB_FMT_RGB332:   step = 1; break;
            case VK_FB_FMT_RGB565:   step = 2; break;
            case VK_FB_FMT_RGB888:   step = 3; break;
            case VK_FB_FMT_XRGB8888: step = 4; break;
            default: break;
        }
        if(step) {
            uint8_t px[16] = {0};
            vk_color_fb_blend_px(fb, px, 0, 0, sr, sg, sb, opa, false);
            if(step == 2 || step == 4) {
                if(step == 2) memcpy(px + 2, px, 2);
                memcpy(px + 4, px, 4);
                memcpy(px + 8, px, 8);
            }
            for(int32_t j = 0; j < h; j++) {
                uint8_t *dst = fb->pixels + (size_t)(y + j) * fb->stride_bytes + (size_t)x * step;
                switch(step) {
                    case 1: memset(dst, px[0], (size_t)w); break;
                    case 3:
                        for(int32_t i = 0; i < w; i++, dst += 3) memcpy(dst, px, 3);
                        break;
                    default: {
                        size_t bytes = (size_t)w * step;
                        while(bytes >= sizeof(px)) {
                            memcpy(dst, px, sizeof(px));
                            dst += sizeof(px);
                            bytes -= sizeof(px);
                        }
                        if(bytes) memcpy(dst, px, bytes);
                        break;
                    }
                }
            }
            return;
        }
    }

    for(int32_t j = 0; j < h; j++) {
        int32_t py = y + j;
        uint8_t *row = fb->pixels + (size_t)py * fb->stride_bytes;
        for(int32_t i = 0; i < w; i++) {
            vk_color_fb_blend_px(fb, row, x + i, py, sr, sg, sb, opa, true);
        }
    }
}

static void vk_color_fb_blit_rgba_impl(void *self, int32_t dx, int32_t dy,
                                       const uint8_t *src, int32_t w, int32_t h, int32_t stride,
                                       uint8_t opa)
{
    vk_color_fb_target_t *fb = (vk_color_fb_target_t *)self;
    if(fb == NULL || fb->pixels == NULL || src == NULL || opa == 0u) return;

    int32_t x0 = dx, y0 = dy, cw = w, ch = h;
    vk_color_fb_clamp_rect(fb, &x0, &y0, &cw, &ch);
    if(cw <= 0 || ch <= 0) return;

    for(int32_t y = y0; y < y0 + ch; y++) {
        const uint8_t *srow = src + (size_t)(y - dy) * (size_t)stride;
        uint8_t *drow = fb->pixels + (size_t)y * fb->stride_bytes;
        for(int32_t x = x0; x < x0 + cw; x++) {
            const uint8_t *p = srow + (size_t)(x - dx) * 4u;
            uint32_t a = p[3];
            if(opa < 255u) a = a * opa / 255u;
            if(a == 0u) continue;

            vk_color_fb_blend_px(fb, drow, x, y, p[2], p[1], p[0], a, true);
        }
    }
}

static void vk_color_fb_blit_a8_impl(void *self, int32_t dx, int32_t dy,
                                     const uint8_t *mask, int32_t mw, int32_t mh, int32_t stride,
                                     uint32_t rgba, uint8_t opa)
{
    vk_color_fb_target_t *fb = (vk_color_fb_target_t *)self;
    if(fb == NULL || fb->pixels == NULL || mask == NULL || opa == 0u) return;

    int32_t x0 = dx, y0 = dy, w = mw, h = mh;
    vk_color_fb_clamp_rect(fb, &x0, &y0, &w, &h);
    if(w <= 0 || h <= 0) return;

    uint32_t sr = (rgba >> 24) & 0xFFu;
    uint32_t sg = (rgba >> 16) & 0xFFu;
    uint32_t sb = (rgba >>  8) & 0xFFu;

    for(int32_t y = y0; y < y0 + h; y++) {
        const uint8_t *srow = mask + (size_t)(y - dy) * (size_t)stride;
        uint8_t *drow = fb->pixels + (size_t)y * fb->stride_bytes;
        for(int32_t x = x0; x < x0 + w; x++) {
            uint32_t a = srow[x - dx];
            if(opa < 255u) a = a * opa / 255u;
            if(a == 0u) continue;

            vk_color_fb_blend_px(fb, drow, x, y, sr, sg, sb, a, false);
        }
    }
}

static const vk_draw_ops_t vk_color_fb_target_ops = {
    .fill = vk_color_fb_fill_impl,
    .blit_a8 = vk_color_fb_blit_a8_impl,
    .blit_rgba = vk_color_fb_blit_rgba_impl,
    .set_clip = vk_color_fb_set_clip_impl,
    .clip_reset = vk_color_fb_clip_reset_impl,
};

bool vk_color_fb_target_init(vk_color_fb_target_t *fb, void *pixels, size_t buffer_bytes,
                             int32_t w, int32_t h, size_t stride_bytes, vk_fb_format_t format)
{
    if(fb == NULL || pixels == NULL || w <= 0 || h <= 0) return false;
    vk_fb_format_t fmt = vk_color_fb_normalize_format((uint32_t)format);
    size_t min_stride = vk_color_fb_stride_bytes(fmt, w);
    if(min_stride == 0u) return false;
    size_t stride = stride_bytes != 0u ? stride_bytes : min_stride;
    if(stride < min_stride) return false;
    uint64_t hu = (uint64_t)(uint32_t)h;
    if((uint64_t)stride > (uint64_t)(~(size_t)0u) / hu) return false;
    size_t needed = (size_t)((uint64_t)stride * hu);
    if(buffer_bytes < needed) return false;

    fb->pixels = (uint8_t *)pixels;
    fb->w = w;
    fb->h = h;
    fb->stride_bytes = stride;
    fb->format = fmt;
    fb->dither = true;
    vk_color_fb_clip_reset_impl(fb);
    return true;
}

vk_draw_target_t vk_color_fb_target_draw(vk_color_fb_target_t *fb)
{
    return (vk_draw_target_t){ .ops = fb != NULL ? &vk_color_fb_target_ops : NULL, .self = fb };
}

void vk_color_fb_to_rgba8888_rows(const vk_color_fb_target_t *fb, int32_t first_row,
                                  int32_t rows, uint8_t *dst_rgba)
{
    if(fb == NULL || fb->pixels == NULL || dst_rgba == NULL ||
       fb->w <= 0 || fb->h <= 0 || first_row < 0 || rows <= 0 ||
       first_row >= fb->h || rows > fb->h - first_row)
        return;

    for(int32_t r = 0; r < rows; r++) {
        const uint8_t *srow = fb->pixels + (size_t)(first_row + r) * fb->stride_bytes;
        uint8_t *drow = dst_rgba + (size_t)r * (size_t)fb->w * 4u;
        switch(fb->format) {
            case VK_FB_FMT_XRGB8888:
                for(int32_t x = 0; x < fb->w; x++) {
                    const uint8_t *p = srow + (size_t)x * 4u;
                    uint8_t *q = drow + (size_t)x * 4u;
                    q[0] = p[2];
                    q[1] = p[1];
                    q[2] = p[0];
                    q[3] = 0xFFu;
                }
                break;
            case VK_FB_FMT_RGB888:
                for(int32_t x = 0; x < fb->w; x++) {
                    const uint8_t *p = srow + (size_t)x * 3u;
                    uint8_t *q = drow + (size_t)x * 4u;
                    q[0] = p[0];
                    q[1] = p[1];
                    q[2] = p[2];
                    q[3] = 0xFFu;
                }
                break;
            case VK_FB_FMT_RGB565:
                for(int32_t x = 0; x < fb->w; x++) {
                    const uint8_t *p = srow + (size_t)x * 2u;
                    uint16_t v = (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
                    uint32_t r5 = (v >> 11) & 0x1Fu;
                    uint32_t g6 = (v >>  5) & 0x3Fu;
                    uint32_t b5 =  v        & 0x1Fu;
                    uint8_t *q = drow + (size_t)x * 4u;
                    q[0] = (uint8_t)((r5 << 3) | (r5 >> 2));
                    q[1] = (uint8_t)((g6 << 2) | (g6 >> 4));
                    q[2] = (uint8_t)((b5 << 3) | (b5 >> 2));
                    q[3] = 0xFFu;
                }
                break;
            case VK_FB_FMT_RGB332:
                for(int32_t x = 0; x < fb->w; x++) {
                    uint32_t cr, cg, cb;
                    vk_rgb332_to_rgb(srow[x], &cr, &cg, &cb);
                    uint8_t *q = drow + (size_t)x * 4u;
                    q[0] = (uint8_t)cr;
                    q[1] = (uint8_t)cg;
                    q[2] = (uint8_t)cb;
                    q[3] = 0xFFu;
                }
                break;
            case VK_FB_FMT_GRAY8:
                for(int32_t x = 0; x < fb->w; x++) {
                    uint8_t g = srow[x];
                    uint8_t *q = drow + (size_t)x * 4u;
                    q[0] = g;
                    q[1] = g;
                    q[2] = g;
                    q[3] = 0xFFu;
                }
                break;
            case VK_FB_FMT_GRAY2:
                for(int32_t x = 0; x < fb->w; x++) {
                    uint32_t shift = 6u - ((uint32_t)(x & 3) << 1);
                    uint8_t g = (uint8_t)(((srow[(size_t)x >> 2] >> shift) & 3u) * 85u);
                    uint8_t *q = drow + (size_t)x * 4u;
                    q[0] = g;
                    q[1] = g;
                    q[2] = g;
                    q[3] = 0xFFu;
                }
                break;
            case VK_FB_FMT_MONO1:
                for(int32_t x = 0; x < fb->w; x++) {
                    uint8_t g = (srow[(size_t)x >> 3] & (0x80u >> (x & 7))) ? 255u : 0u;
                    uint8_t *q = drow + (size_t)x * 4u;
                    q[0] = g;
                    q[1] = g;
                    q[2] = g;
                    q[3] = 0xFFu;
                }
                break;
            case VK_FB_FMT_PAL2_BWR:
            case VK_FB_FMT_PAL2_BWRY: {
                uint32_t pal_count = (fb->format == VK_FB_FMT_PAL2_BWR) ? 3u : 4u;
                for(int32_t x = 0; x < fb->w; x++) {
                    uint32_t shift = 6u - ((uint32_t)(x & 3) << 1);
                    uint32_t idx = (uint32_t)(srow[(size_t)x >> 2] >> shift) & 3u;
                    if(idx >= pal_count) idx = 0u;
                    uint8_t *q = drow + (size_t)x * 4u;
                    q[0] = vk_pal2_rgb[idx][0];
                    q[1] = vk_pal2_rgb[idx][1];
                    q[2] = vk_pal2_rgb[idx][2];
                    q[3] = 0xFFu;
                }
                break;
            }
            default:
                break;
        }
    }
}
