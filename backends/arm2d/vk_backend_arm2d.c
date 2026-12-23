/* Keep Arm-2D dependencies local to this backend. */
#include <stdlib.h>
#include <string.h>

#include "viewkiln/backend/vk_backend_arm2d.h"
#include "arm_2d.h"

#define VK_BACKEND_PFB_DEFAULT_BAND_H 60

static uint16_t vk_arm2d_to565(uint32_t rgba)
{
    uint32_t r = (rgba >> 24) & 0xFFu;
    uint32_t g = (rgba >> 16) & 0xFFu;
    uint32_t b = (rgba >>  8) & 0xFFu;
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

static inline uint16_t vk_arm2d_blend565(uint16_t dst, uint16_t src, uint32_t a)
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

static arm_2d_tile_t vk_arm2d_make_tile(const vk_arm2d_target_t *t)
{
    arm_2d_tile_t tile;
    memset(&tile, 0, sizeof(tile));
    tile.tRegion.tSize.iWidth  = (int16_t)t->cur_w;
    tile.tRegion.tSize.iHeight = (int16_t)t->cur_h;
    tile.pchBuffer = (uint8_t *)t->buf;
    tile.tInfo.bIsRoot = 1;
    tile.tInfo.bHasEnforcedColour = 1;
    tile.tInfo.tColourInfo.u3ColourSZ = ARM_2D_COLOUR_SZ_16BIT;
    return tile;
}

static void vk_arm2d_clip_reset_impl(void *self)
{
    vk_arm2d_target_t *t = (vk_arm2d_target_t *)self;
    if(t == NULL) return;
    t->clip_x = 0;
    t->clip_y = 0;
    t->clip_w = t->cur_w > 0 ? t->cur_w : 0;
    t->clip_h = t->cur_h > 0 ? t->cur_h : 0;
    t->clip_empty = (t->clip_w <= 0 || t->clip_h <= 0);
}

static arm_2d_region_t vk_arm2d_clip_rect(const vk_arm2d_target_t *t,
                                          int32_t x, int32_t y, int32_t w, int32_t h)
{
    arm_2d_region_t r;
    memset(&r, 0, sizeof(r));
    if(t == NULL || t->buf == NULL || t->clip_empty ||
       w <= 0 || h <= 0 || t->clip_w <= 0 || t->clip_h <= 0 ||
       t->cur_w <= 0 || t->cur_h <= 0) {
        return r;
    }

    int64_t x0 = x;
    int64_t y0 = (int64_t)y - t->band_y;
    int64_t x1 = x0 + w;
    int64_t y1 = y0 + h;

    int64_t cx0 = t->clip_x;
    int64_t cy0 = t->clip_y;
    int64_t cx1 = cx0 + t->clip_w;
    int64_t cy1 = cy0 + t->clip_h;

    if(cx0 < 0) cx0 = 0;
    if(cy0 < 0) cy0 = 0;
    if(cx1 > t->cur_w) cx1 = t->cur_w;
    if(cy1 > t->cur_h) cy1 = t->cur_h;

    if(x0 < cx0) x0 = cx0;
    if(y0 < cy0) y0 = cy0;
    if(x1 > cx1) x1 = cx1;
    if(y1 > cy1) y1 = cy1;

    if(x1 <= x0 || y1 <= y0) return r;

    r.tLocation.iX  = (int16_t)x0;
    r.tLocation.iY  = (int16_t)y0;
    r.tSize.iWidth  = (int16_t)(x1 - x0);
    r.tSize.iHeight = (int16_t)(y1 - y0);
    return r;
}

static void vk_arm2d_set_clip_impl(void *self, int32_t x, int32_t y, int32_t w, int32_t h)
{
    vk_arm2d_target_t *t = (vk_arm2d_target_t *)self;
    if(t == NULL) return;
    arm_2d_region_t r = vk_arm2d_clip_rect(t, x, y, w, h);
    if(r.tSize.iWidth <= 0 || r.tSize.iHeight <= 0) {
        t->clip_x = 0;
        t->clip_y = 0;
        t->clip_w = 0;
        t->clip_h = 0;
        t->clip_empty = true;
        return;
    }
    t->clip_x = r.tLocation.iX;
    t->clip_y = r.tLocation.iY;
    t->clip_w = r.tSize.iWidth;
    t->clip_h = r.tSize.iHeight;
    t->clip_empty = false;
}

static void vk_arm2d_fill_impl(void *self, int32_t x, int32_t y, int32_t w, int32_t h,
                               uint32_t rgba, uint8_t opa)
{
    vk_arm2d_target_t *t = (vk_arm2d_target_t *)self;
    if(opa == 0) return;
    arm_2d_region_t r = vk_arm2d_clip_rect(t, x, y, w, h);
    if(r.tSize.iWidth <= 0 || r.tSize.iHeight <= 0) return;

    arm_2d_tile_t cur = vk_arm2d_make_tile(t);
    arm_2d_color_rgb565_t c = { .tValue = vk_arm2d_to565(rgba) };
    if(opa >= 255) {
        arm_2d_rgb16_fill_colour(&cur, &r, c.tValue);
    }
    else {
        arm_2d_rgb565_fill_colour_with_opacity(&cur, &r, c, opa);
    }
}

static void vk_arm2d_blit_a8_impl(void *self, int32_t dx, int32_t dy,
                                  const uint8_t *mask, int32_t mw, int32_t mh, int32_t stride,
                                  uint32_t rgba, uint8_t opa)
{
    vk_arm2d_target_t *t = (vk_arm2d_target_t *)self;
    if(mask == NULL || opa == 0 || stride <= 0) return;
    arm_2d_region_t r = vk_arm2d_clip_rect(t, dx, dy, mw, mh);
    if(r.tSize.iWidth <= 0 || r.tSize.iHeight <= 0) return;

    arm_2d_tile_t cur = vk_arm2d_make_tile(t);
    arm_2d_tile_t parent;
    memset(&parent, 0, sizeof(parent));
    parent.tRegion.tSize.iWidth  = (int16_t)stride;
    parent.tRegion.tSize.iHeight = (int16_t)mh;
    parent.pchBuffer = (uint8_t *)mask;
    parent.tInfo.bIsRoot = 1;
    parent.tInfo.bHasEnforcedColour = 1;
    parent.tInfo.tColourInfo.u3ColourSZ = ARM_2D_COLOUR_SZ_8BIT;

    arm_2d_region_t mr = {
        .tLocation = {
            (int16_t)(r.tLocation.iX - dx),
            (int16_t)(r.tLocation.iY - (dy - t->band_y))
        },
        .tSize = { r.tSize.iWidth, r.tSize.iHeight }
    };
    arm_2d_tile_t m;
    arm_2d_tile_generate_child(&parent, &mr, &m, true);
    m.tInfo.bDerivedResource = true;
    m.tInfo.bHasEnforcedColour = 1;
    m.tInfo.tColourInfo.u3ColourSZ = ARM_2D_COLOUR_SZ_8BIT;

    arm_2d_color_rgb565_t c = { .tValue = vk_arm2d_to565(rgba) };
    arm_2dp_rgb565_fill_colour_with_mask_and_opacity_only(NULL, &cur, &r, &m, c, opa);
}

static void vk_arm2d_blit_rgba_impl(void *self, int32_t dx, int32_t dy,
                                    const uint8_t *src, int32_t w, int32_t h, int32_t stride,
                                    uint8_t opa)
{
    vk_arm2d_target_t *t = (vk_arm2d_target_t *)self;
    if(src == NULL || opa == 0 || stride <= 0) return;
    arm_2d_region_t r = vk_arm2d_clip_rect(t, dx, dy, w, h);
    if(r.tSize.iWidth <= 0 || r.tSize.iHeight <= 0) return;

    /* Keep Arm-2D dependencies local to this backend. */
    int32_t x0 = r.tLocation.iX;
    int32_t y0 = r.tLocation.iY;
    int32_t cw = r.tSize.iWidth;
    int32_t ch = r.tSize.iHeight;
    int32_t local_dy = dy - t->band_y;

    for(int32_t y = y0; y < y0 + ch; y++) {
        const uint8_t *srow = src + (size_t)(y - local_dy) * (size_t)stride;
        uint16_t *drow = t->buf + (size_t)y * (size_t)t->cur_w;
        for(int32_t x = x0; x < x0 + cw; x++) {
            const uint8_t *p = srow + (size_t)(x - dx) * 4u;
            uint32_t a = p[3];
            if(opa < 255u) a = a * opa / 255u;
            if(a == 0u) continue;
            uint32_t rgba = ((uint32_t)p[2] << 24) | ((uint32_t)p[1] << 16) |
                            ((uint32_t)p[0] << 8) | 0xFFu;
            drow[x] = vk_arm2d_blend565(drow[x], vk_arm2d_to565(rgba), a);
        }
    }
}

static const vk_draw_ops_t vk_arm2d_target_ops = {
    .fill = vk_arm2d_fill_impl,
    .blit_a8 = vk_arm2d_blit_a8_impl,
    .blit_rgba = vk_arm2d_blit_rgba_impl,
    .set_clip = vk_arm2d_set_clip_impl,
    .clip_reset = vk_arm2d_clip_reset_impl,
};

bool vk_arm2d_target_init_pfb(vk_arm2d_target_t *t, int32_t screen_w, int32_t screen_h,
                              uint16_t *band_buf, int32_t band_h,
                              vk_arm2d_flush_fn flush, void *flush_user)
{
    if(t == NULL || band_buf == NULL ||
       screen_w <= 0 || screen_h <= 0 || band_h <= 0 ||
       screen_w > INT16_MAX || screen_h > INT16_MAX || band_h > INT16_MAX) {
        return false;
    }

    arm_2d_init();
    memset(t, 0, sizeof(*t));
    t->buf = band_buf;
    t->w = screen_w;
    t->h = screen_h;
    t->band_h = band_h < screen_h ? band_h : screen_h;
    t->cur_w = screen_w;
    t->cur_h = t->band_h;
    t->band_y = 0;
    t->pfb = true;
    t->flush = flush;
    t->flush_user = flush_user;
    vk_arm2d_clip_reset_impl(t);
    return true;
}

bool vk_arm2d_target_init_fb(vk_arm2d_target_t *t, uint16_t *fb, int32_t w, int32_t h)
{
    if(t == NULL || fb == NULL || w <= 0 || h <= 0 || w > INT16_MAX || h > INT16_MAX) {
        return false;
    }

    arm_2d_init();
    memset(t, 0, sizeof(*t));
    t->buf = fb;
    t->w = w;
    t->h = h;
    t->cur_w = w;
    t->cur_h = h;
    t->band_h = h;
    t->band_y = 0;
    t->pfb = false;
    vk_arm2d_clip_reset_impl(t);
    return true;
}

void vk_arm2d_target_set_repaint_query(vk_arm2d_target_t *t,
                                       vk_backend_region_repaint_fn fn, void *user)
{
    if(t == NULL) return;
    t->repaint = fn;
    t->repaint_user = user;
}

vk_draw_target_t vk_arm2d_target_draw(vk_arm2d_target_t *t)
{
    return (vk_draw_target_t){ .ops = t != NULL ? &vk_arm2d_target_ops : NULL, .self = t };
}

bool vk_arm2d_target_render_frame(vk_arm2d_target_t *t,
                                  vk_backend_render_frame_fn render, void *user)
{
    if(t == NULL || t->buf == NULL || t->w <= 0 || t->h <= 0) return false;

    if(!t->pfb) {
        t->cur_w = t->w;
        t->cur_h = t->h;
        t->band_y = 0;
        vk_arm2d_clip_reset_impl(t);
        if(render) render(user);
        return true;
    }

    if(t->band_h <= 0) return false;
    for(int32_t y = 0; y < t->h; y += t->band_h) {
        int32_t bh = (y + t->band_h <= t->h) ? t->band_h : (t->h - y);
        if(t->repaint && !t->repaint(t->repaint_user, 0, y, t->w, bh))
            continue;

        t->cur_w = t->w;
        t->cur_h = bh;
        t->band_y = y;
        memset(t->buf, 0, (size_t)t->w * (size_t)bh * sizeof(uint16_t));
        vk_arm2d_clip_reset_impl(t);

        if(render) render(user);
        if(t->flush) t->flush(t->flush_user, 0, y, t->w, bh, t->buf);
    }

    t->cur_w = t->w;
    t->cur_h = t->band_h < t->h ? t->band_h : t->h;
    t->band_y = 0;
    vk_arm2d_clip_reset_impl(t);
    return true;
}

struct vk_platform {
    vk_arm2d_target_t target;
    uint16_t *shadow;
    uint16_t *pfb_buf;
    int32_t w, h;
    vk_backend_render_frame_fn frame_fn;
    void *frame_user;
};

static void vk_platform_arm2d_flush_shadow(void *user, int32_t x, int32_t y,
                                           int32_t w, int32_t h, const uint16_t *pixels)
{
    vk_platform_t *plat = (vk_platform_t *)user;
    if(plat == NULL || plat->shadow == NULL || pixels == NULL || x != 0 || w != plat->w) return;
    memcpy(plat->shadow + (size_t)y * (size_t)plat->w,
           pixels, (size_t)w * (size_t)h * sizeof(uint16_t));
}

vk_platform_t *vk_platform_create(int32_t w, int32_t h, const char *title)
{
    (void)title;
    if(w <= 0 || h <= 0 || w > INT16_MAX || h > INT16_MAX) return NULL;

    vk_platform_t *plat = (vk_platform_t *)calloc(1u, sizeof(*plat));
    if(plat == NULL) return NULL;
    plat->shadow = (uint16_t *)calloc((size_t)w * (size_t)h, sizeof(uint16_t));
    if(plat->shadow == NULL) {
        vk_platform_destroy(plat);
        return NULL;
    }

    plat->w = w;
    plat->h = h;
    if(!vk_arm2d_target_init_fb(&plat->target, plat->shadow, w, h)) {
        vk_platform_destroy(plat);
        return NULL;
    }
    return plat;
}

void vk_platform_destroy(vk_platform_t *plat)
{
    if(plat == NULL) return;
    free(plat->pfb_buf);
    free(plat->shadow);
    free(plat);
}

vk_draw_target_t vk_platform_target(vk_platform_t *plat)
{
    return plat != NULL ? vk_arm2d_target_draw(&plat->target) : (vk_draw_target_t){0};
}

void vk_platform_set_pfb(vk_platform_t *plat, bool enable)
{
    if(plat == NULL || plat->shadow == NULL || plat->w <= 0 || plat->h <= 0) return;

    vk_backend_region_repaint_fn saved_repaint = plat->target.repaint;
    void *saved_repaint_user = plat->target.repaint_user;

    if(enable) {
        int32_t band_h = plat->h < VK_BACKEND_PFB_DEFAULT_BAND_H
                             ? plat->h
                             : VK_BACKEND_PFB_DEFAULT_BAND_H;
        if(plat->pfb_buf == NULL) {
            plat->pfb_buf = (uint16_t *)calloc(
                (size_t)plat->w * (size_t)band_h, sizeof(uint16_t));
        }
        if(plat->pfb_buf != NULL &&
           vk_arm2d_target_init_pfb(&plat->target, plat->w, plat->h,
                                    plat->pfb_buf, band_h,
                                    vk_platform_arm2d_flush_shadow, plat)) {
            vk_arm2d_target_set_repaint_query(&plat->target, saved_repaint, saved_repaint_user);
            return;
        }
    }

    vk_arm2d_target_init_fb(&plat->target, plat->shadow, plat->w, plat->h);
    vk_arm2d_target_set_repaint_query(&plat->target, saved_repaint, saved_repaint_user);
}

bool vk_platform_is_pfb(const vk_platform_t *plat)
{
    return plat != NULL && plat->target.pfb;
}

void vk_platform_set_frame_callback(vk_platform_t *plat, vk_backend_render_frame_fn fn, void *user)
{
    if(plat == NULL) return;
    plat->frame_fn = fn;
    plat->frame_user = user;
}

void vk_platform_set_repaint_query(vk_platform_t *plat, vk_backend_region_repaint_fn fn, void *user)
{
    if(plat == NULL) return;
    vk_arm2d_target_set_repaint_query(&plat->target, fn, user);
}

bool vk_platform_frame(vk_platform_t *plat)
{
    if(plat == NULL) return false;
    return vk_arm2d_target_render_frame(&plat->target, plat->frame_fn, plat->frame_user);
}

void vk_platform_present(vk_platform_t *plat) { (void)plat; }

bool vk_platform_poll(vk_platform_t *plat, vk_backend_event_t *ev)
{
    (void)plat;
    (void)ev;
    return false;
}

void vk_platform_delay(vk_platform_t *plat, uint32_t ms)
{
    (void)plat;
    (void)ms;
}

const uint16_t *vk_platform_fb(const vk_platform_t *plat, int32_t *w, int32_t *h)
{
    if(plat == NULL) {
        if(w) *w = 0;
        if(h) *h = 0;
        return NULL;
    }
    if(w) *w = plat->w;
    if(h) *h = plat->h;
    return plat->shadow;
}
