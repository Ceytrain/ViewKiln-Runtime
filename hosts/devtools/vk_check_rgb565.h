/* Offline oracle for a persistent RGB565 framebuffer. Only for test hosts.
 * Call after step, before clearing damage. The two caller-owned images start
 * zeroed. A full viewport must be requested for the first frame. */
#ifndef VK_CHECK_RGB565_H
#define VK_CHECK_RGB565_H
#include <stdio.h>
#include <string.h>
#include <inttypes.h>
#include "vk_damage.h"
#include "viewkiln/backend/vk_backend_fb_target.h"

typedef struct {
    vk_app_t *app;
    vk_draw_target_t *partial;
    FILE *out;
    unsigned index;
    bool ok;
} vk_check_pass_t;

static void vk_check_rect(void *user, const vk_gui_rect_t *raw, const vk_gui_rect_t *r)
{
    vk_check_pass_t *p = user;
    fprintf(p->out, "%s[%d,%d,%d,%d]", p->index++ ? "," : "",
            (int)raw->x, (int)raw->y, (int)raw->w, (int)raw->h);
    if(r->w && r->h && !vk_app_render_region(p->app, p->partial, r->x, r->y, r->w, r->h))
        p->ok = false;
}

/* The previous partial image is a valid baseline because any mismatch stops
 * replay. Compare it to the new full frame before updating the dirty regions. */
static bool vk_check_rgb565(vk_app_t *app, uint32_t time_ms, uint16_t *partial,
                            uint16_t *reference, FILE *out)
{
    int w = vk_app_width(app), h = vk_app_height(app);
    vk_fb_target_t a, b;
    vk_fb_target_init(&a, partial, w, h);
    vk_fb_target_init(&b, reference, w, h);
    vk_draw_target_t region = vk_fb_target_draw(&a), full = vk_fb_target_draw(&b);
    const vk_draw_target_t *saved = app->target;
    memset(reference, 0, (size_t)w * h * sizeof(*reference));
    if(!vk_app_render_to(app, &full)) {
        vk_app_set_target(app, saved);
        return false;
    }
    uint32_t changed = 0, mismatch = 0, hash = 2166136261u;
    int l = w, t = h, right = 0, bottom = 0;
    for(int y = 0; y < h; y++) {
        for(int x = 0; x < w; x++) {
            size_t i = (size_t)y * w + x;
            uint16_t pixel = reference[i];
            hash = (hash ^ pixel) * 16777619u;
            if(partial[i] == pixel) continue;
            changed++;
            if(x < l) l = x;
            if(y < t) t = y;
            if(x >= right) right = x + 1;
            if(y >= bottom) bottom = y + 1;
        }
    }
    vk_check_pass_t pass = {app, &region, out, 0, true};
    fprintf(out, "{\"ms\":%" PRIu32 ",\"rects\":[", time_ms);
    vk_damage_t damage = vk_damage_read(app, vk_check_rect, &pass);
    vk_app_set_target(app, saved);
    if(!pass.ok) return false;
    for(size_t i = 0; i < (size_t)w * h; i++) {
        if(partial[i] != reference[i]) mismatch++;
    }
    if(!changed) l = t = 0;
    fprintf(out, "],\"screen\":[%d,%d],\"requestedPx\":%" PRIu64
            ",\"changedPx\":%" PRIu32 ",\"changeBox\":[%d,%d,%d,%d],"
            "\"mismatchPx\":%" PRIu32 ",\"hash\":\"%08" PRIx32 "\"}\n",
            w, h, damage.pixels, changed, l, t, right-l, bottom-t, mismatch, hash);
    return !mismatch && !ferror(out);
}
#endif
