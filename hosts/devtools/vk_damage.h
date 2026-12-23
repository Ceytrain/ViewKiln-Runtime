/* Opt-in host observer. Call between step and repaint_clear. The caller owns
 * timing, transport and storage. No renderer, clock or app state is modified. */
#ifndef VK_DEVTOOLS_DAMAGE_H
#define VK_DEVTOOLS_DAMAGE_H

#include "viewkiln/workspace/vk_app.h"

typedef struct {
    uint32_t count;           /* Includes offscreen rectangles. Full = one viewport. */
    uint64_t pixels;          /* Sum after clipping, not bytes sent or changed pixels. */
    bool full;
} vk_damage_t;

/* The clipped rectangle may be empty. Both arguments are borrowed for this call. */
typedef void (*vk_damage_visit_fn)(void *user, const vk_gui_rect_t *requested,
                                   const vk_gui_rect_t *clipped);

static inline vk_damage_t vk_damage_read(const vk_app_t *app, vk_damage_visit_fn visit, void *user)
{
    vk_damage_t result = {0, 0, false};
    if(!app || !app->mounted) return result;
    int32_t w = vk_app_width(app), h = vk_app_height(app);
    result.full = vk_app_repaint_is_full(app);
    result.count = result.full ? 1u : vk_app_repaint_count(app);
    for(uint32_t i = 0; i < result.count; i++) {
        vk_gui_rect_t r = {0, 0, w, h}, visible = {0, 0, 0, 0};
        if(!result.full && !vk_app_repaint_get(app, i, &r)) continue;
        int64_t right = (int64_t)r.x + r.w, bottom = (int64_t)r.y + r.h;
        int32_t x = r.x < 0 ? 0 : r.x, y = r.y < 0 ? 0 : r.y;
        if(right > w) right = w;
        if(bottom > h) bottom = h;
        if(right > x && bottom > y) {
            visible.x = x;
            visible.y = y;
            visible.w = (int32_t)(right - x);
            visible.h = (int32_t)(bottom - y);
            result.pixels += (uint64_t)visible.w * visible.h;
        }
        if(visit) visit(user, &r, &visible);
    }
    return result;
}
#endif
