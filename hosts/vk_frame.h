/* Optional synchronous RGB565 rectangle path. Build all Runtime and Host
 * translation units with the same VK_ENABLE_FRAME_PLAN setting. */
#ifndef VK_HOST_FRAME_H
#define VK_HOST_FRAME_H

#include "vk_port.h"
#include "vk_pages.h"
#include "viewkiln/render/vk_frame.h"

#if VK_ENABLE_FRAME_PLAN

/* All storage is borrowed, mutually disjoint and valid until return. The
 * sink consumes a packed rectangle immediately and must not mutate the app. */
typedef struct {
    vk_render_frame_t plan;
    bool (*submit)(void *, vk_gui_rect_t, const uint16_t *);
    void *user;
} vk_host_frame_t;

/* Use the same pixel centers and floor convention as the scale blitter. */
static inline int64_t vk_frame_source_y(int32_t y, const vk_frame_layer_t *a)
{
    int64_t pivot = a->pivot_y2;
    int64_t num = (pivot - 1) * a->scale_y + (2 * (int64_t)y + 1 - pivot) * 1000;
    int64_t den = 2 * (int64_t)a->scale_y;
    return num / den - (num % den < 0);
}

/* A parent stays live while its children draw. Siblings reuse the tail.
 * This is a hint only. The backend still validates every allocation. */
static inline bool vk_frame_fits(const vk_render_frame_t *plan, vk_gui_rect_t r,
                                  size_t bytes)
{
    typedef struct { int32_t x, y, right, bottom; size_t left; uint32_t end; } scope_t;
    scope_t stack[VK_LAYER_MAX_DEPTH + 1];
    unsigned depth = 0;
    stack[0] = (scope_t){r.x, r.y, r.x+r.w, r.y+r.h,
                         (bytes - 2u * (size_t)r.w * r.h) / 3u, UINT32_MAX};
    for(size_t i = 0; i < plan->count; i++) {
        const vk_frame_layer_t *a = &plan->layers[i];
        while(depth && a->node >= stack[depth].end) depth--;
        if(depth == VK_LAYER_MAX_DEPTH) return false;
        scope_t p = stack[depth], child = p;
        vk_gui_rect_t b = a->bounds;
        int64_t right = (int64_t)b.x + b.w, bottom = (int64_t)b.y + b.h;
        if(right > INT32_MAX || bottom > INT32_MAX) return false;
        if(child.x < b.x) child.x = b.x;
        if(child.y < b.y) child.y = b.y;
        if(child.right > right) child.right = (int32_t)right;
        if(child.bottom > bottom) child.bottom = (int32_t)bottom;
        if(a->scale_y > 0 && child.x < child.right && child.y < child.bottom) {
            int64_t top = vk_frame_source_y(p.y, a);
            int64_t end = vk_frame_source_y(p.bottom-1, a) + 2;
            if(top > INT32_MAX || end < INT32_MIN) return false;
            child.x = b.x;
            child.right = (int32_t)right;
            child.y = top > b.y ? (int32_t)top : b.y;
            child.bottom = end < bottom ? (int32_t)end : (int32_t)bottom;
        }
        if(child.x < child.right && child.y < child.bottom) {
            size_t w = (size_t)(child.right - child.x), h = (size_t)(child.bottom - child.y);
            if(h > p.left / w) return false;
            child.left -= w * h;
        }
        child.end = a->end;
        stack[++depth] = child;
    }
    return true;
}

static inline bool vk_frame_draw_rect(vk_port_t *port, vk_host_frame_t *job, vk_gui_rect_t r)
{
    vk_app_t *app = &port->app;
    vk_host_memory_t pool = port->config->pixels;
    uint16_t *pixels = (uint16_t *)pool.base;
    size_t stride = (size_t)r.w * 2;
    if(pool.bytes < stride) return false;
    while(r.h > 0) {
        int32_t lo = 1, hi = (size_t)r.h > pool.bytes / stride ?
                             (int32_t)(pool.bytes / stride) : r.h;
        while(lo < hi) {
            int32_t n = lo + (hi - lo + 1) / 2;
            if(vk_frame_fits(&job->plan, (vk_gui_rect_t){r.x,r.y,r.w,n}, pool.bytes)) lo = n;
            else hi = n-1;
        }
        for(;;) {
            size_t used = stride * lo;
            vk_backend_layer_surface_t layer = {0};
            layer.pixel_capacity = (pool.bytes - used) / 3;
            layer.pixels = pixels + used / 2;
            layer.alpha = (uint8_t *)(layer.pixels + layer.pixel_capacity);
            vk_backend_effects_t effects = {.layer_surface = &layer};
            vk_host_draw_t draw;
            if(!vk_host_draw_init(&draw, pixels, r.w, r.x, r.y, r.w, lo,
                                  port->config->providers, port->config->provider_count)) return false;
            draw.scratch = port->config->scratch;
            vk_draw_target_t target = vk_host_draw_target(&draw);
            memset(pixels, 0, used);
            const vk_backend_effects_t *saved = app->effects;
            vk_app_set_effects(app, &effects);
            bool ok = vk_app_render_region(app, &target, r.x, r.y, r.w, lo);
            app->paint.target = app->target;
            vk_app_set_effects(app, saved);
            if(!vk_host_draw_ok(&draw)) return false;
            if(ok) break;
            if(lo == 1 || !app->paint.layer_unavailable || app->paint.blur_unavailable) return false;
            lo = (lo + 1) / 2;
        }
        if(!job->submit(job->user, (vk_gui_rect_t){r.x,r.y,r.w,lo}, pixels)) return false;
        r.y += lo;
        r.h -= lo;
    }
    return true;
}

static inline void vk_frame_prepare(vk_app_t *app, vk_render_frame_t *plan)
{
    vk_gui_ctx_t *ctx = &app->gui;
    uint32_t count = ctx->h->node_count;
    plan->count = 0;
    plan->indexed = false;
    if(ctx->dyn_node_count || app->policy.overlay_count || !count) return;
    plan->indexed = plan->coverage && plan->coverage_count >= count;
    if(!plan->indexed && !plan->capacity) return;
    if(plan->indexed)
        for(uint32_t i = 0; i < count; i++) plan->coverage[i] = VK_FRAME_EMPTY;
    uint16_t pixel;
    vk_host_draw_t sink;
    if(!vk_host_draw_init(&sink, &pixel, 1, 0, 0, 1, 1, NULL, 0)) return;
    vk_draw_target_t target = vk_host_draw_target(&sink);
    ctx->frame = plan;
    plan->width = vk_gui_width(ctx);
    plan->height = vk_gui_height(ctx);
    plan->preparing = true;
    bool ok = vk_app_render_region(app, &target, 0, 0, vk_gui_width(ctx), vk_gui_height(ctx));
    plan->preparing = false;
    app->paint.target = app->target;
    if(!ok) {
        plan->indexed = false;
        plan->count = 0;
        return;
    }
    if(!plan->indexed) return;
    for(uint32_t i = 0; i < app->paint.active_count && i < app->paint.capacity; i++) {
        const vk_component_paint_entry_t *e = &app->paint.entries[i];
        if(e->cached_node >= count || plan->coverage[e->cached_node] == VK_FRAME_EMPTY) continue;
        if(e->shadow_opacity || e->rotate_x || e->rotate_y || e->rotate ||
           e->scale_x != 1000 || e->scale_y != 1000 || e->blur_radius)
            plan->coverage[e->cached_node] = 0xffu;
    }
    for(uint32_t i = count; i-- > 0;) {
        uint32_t end = i + vk_gui_static_span(ctx, i);
        for(uint32_t j = i+1; j < end; j += vk_gui_static_span(ctx, j))
            plan->coverage[i] = vk_frame_union(plan->coverage[i], plan->coverage[j]);
    }
}

/* Call after step on dirty frames. This path owns the layer pool. Use the
 * original port path for external effects, asynchronous or page targets. */
static inline bool vk_host_frame_present(vk_port_t *port, vk_host_frame_t *job)
{
    if(!port || !port->config || !port->app.mounted || port->app.gui.frame ||
       port->app.effects || !job || !job->submit) return false;
    vk_render_frame_t *plan = &job->plan;
    if(plan->capacity > SIZE_MAX / sizeof(*plan->layers) ||
       plan->coverage_count > SIZE_MAX / sizeof(*plan->coverage)) return false;
    vk_host_memory_t layers = {(uint8_t *)plan->layers, plan->capacity * sizeof(*plan->layers)};
    vk_host_memory_t index = {(uint8_t *)plan->coverage, plan->coverage_count * sizeof(*plan->coverage)};
    vk_host_memory_t pool = port->config->pixels;
    if(!vk_host_disjoint(pool, layers) || !vk_host_disjoint(pool, index) ||
       !vk_host_disjoint(layers, index)) return false;
    vk_app_t *app = &port->app;
    vk_host_pages_t page = {.width=port->config->width, .height=port->config->height};
    uint32_t count = vk_app_repaint_count(app);
    bool full = !count || vk_app_repaint_is_full(app);
    vk_frame_prepare(app, &job->plan);
    bool ok = true;
    for(uint32_t i = 0; i < (full ? 1u : count); i++) {
        vk_gui_rect_t r = vk_host_page_rect(&page, app, i, full);
        if(r.w && r.h && !vk_frame_draw_rect(port, job, r)) { ok = false; break; }
    }
    app->gui.frame = NULL;
    if(ok) vk_app_repaint_clear(app);
    else vk_gui_repaint_all(&app->gui);
    return ok;
}
#endif
#endif
