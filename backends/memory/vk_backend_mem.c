#include <stdlib.h>
#include <string.h>
#include "viewkiln/backend/vk_backend_platform.h"
#include "viewkiln/backend/vk_backend_fb_target.h"

struct vk_platform {
    vk_fb_target_t fb;
    uint16_t *pixels;
    int32_t w, h;
    vk_backend_render_frame_fn frame_fn;
    void *frame_user;
};

vk_platform_t *vk_platform_create(int32_t w, int32_t h, const char *title)
{
    (void)title;
    if(w <= 0 || h <= 0 || w > INT16_MAX || h > INT16_MAX) return NULL;
    vk_platform_t *plat = (vk_platform_t *)calloc(1u, sizeof(*plat));
    if(plat == NULL) return NULL;
    plat->pixels = (uint16_t *)calloc((size_t)w * (size_t)h, sizeof(uint16_t));
    if(plat->pixels == NULL) {
        free(plat);
        return NULL;
    }
    plat->w = w;
    plat->h = h;
    vk_fb_target_init(&plat->fb, plat->pixels, w, h);
    return plat;
}

void vk_platform_destroy(vk_platform_t *plat)
{
    if(plat == NULL) return;
    free(plat->pixels);
    free(plat);
}

vk_draw_target_t vk_platform_target(vk_platform_t *plat)
{
    return plat != NULL ? vk_fb_target_draw(&plat->fb) : (vk_draw_target_t){0};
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
    return plat->pixels;
}

void vk_platform_present(vk_platform_t *plat)
{
    (void)plat;
}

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

void vk_platform_set_frame_callback(vk_platform_t *plat, vk_backend_render_frame_fn fn, void *user)
{
    if(plat == NULL) return;
    plat->frame_fn = fn;
    plat->frame_user = user;
}

bool vk_platform_frame(vk_platform_t *plat)
{
    if(plat == NULL) return false;
    if(plat->frame_fn) plat->frame_fn(plat->frame_user);
    return true;
}

void vk_platform_set_pfb(vk_platform_t *plat, bool enable)
{
    (void)plat;
    (void)enable;
}

bool vk_platform_is_pfb(const vk_platform_t *plat)
{
    (void)plat;
    return false;
}

void vk_platform_set_repaint_query(vk_platform_t *plat, vk_backend_region_repaint_fn fn, void *user)
{
    (void)plat;
    (void)fn;
    (void)user;
}
