/* Small offline RGB565 port. No transport, platform SDK or implicit task.
 * Initialize vk_port_t to zero. The configuration and its buffers are borrowed
 * until close. Call step and close on the UI context, never from an ISR. */
#ifndef VK_PORT_H
#define VK_PORT_H
#include <string.h>
#include "viewkiln/workspace/vk_app.h"
#include "vk_graphics_schedule.h"
#include "vk_draw_dispatch.h"

typedef struct {
    const uint8_t *package; /* 4-byte aligned VKP, arena aligned to 8, RGB565 to 2 */
    uint32_t bytes;
    vk_host_memory_t arena, pixels, second;
    uint16_t width, height;
    /* RGB565, packed full rows. No present callback means direct scanout. */
    vk_host_submit_t (*present)(void *, const uint8_t *, size_t y, size_t rows);
    bool (*wait)(void *);
    void *user;
    /* Optional. Supply a matched pair only when arena is not provided. */
    void *(*alloc)(size_t alignment, size_t bytes, void *);
    void (*free)(void *, void *);
    const vk_draw_provider_t *providers;
    size_t provider_count;
    vk_draw_scratch_t *scratch;
    const vk_app_callbacks_t *callbacks;
    void *app_user;
    vk_app_update_fn update; /* Optional data/update callback, same app_user. */
    const vk_component_workspace_config_t *workspace; /* optional, borrowed */
    bool retained_rows; /* present accepts disjoint bands and preserves omitted rows */
} vk_port_config_t;

typedef struct {
    vk_app_t app;
    const vk_port_config_t *config;
    void *owned;
    uint16_t rows;
} vk_port_t;

static inline void vk_port_close(vk_port_t *p)
{
    if(!p || !p->config) return;
    vk_app_deinit(&p->app);
    if(p->owned) p->config->free(p->owned, p->config->user);
    p->config = NULL;
    p->owned = NULL;
}

/* For a trial boot, prepare an idle Port, bind services, then call
 * vk_port_present_and_activate. The caller owns the selected image and
 * the decision to confirm it. Preparation never retires an existing app. */
static inline bool vk_port_prepare(vk_port_t *p, const vk_port_config_t *c)
{
    if(!p || p->config || !c || !c->width || !c->height || !c->package ||
       !c->bytes || ((uintptr_t)c->package & 3u) || c->bytes>UINTPTR_MAX-(uintptr_t)c->package ||
       !c->pixels.base || ((uintptr_t)c->pixels.base & 1u) ||
       (c->provider_count && !c->providers)) return false;
    size_t stride = (size_t)c->width * 2u;
    if(stride / 2u != c->width) return false;
    size_t rows = c->pixels.bytes / stride;
    if(!rows || (rows < c->height && !c->present)) return false;
    if(c->second.base && (!c->present || !c->wait || ((uintptr_t)c->second.base & 1u) ||
        c->second.bytes < stride * (rows < c->height ? rows : c->height))) return false;
    vk_host_memory_t arena = c->arena;
    if(!arena.base) {
        if(!c->alloc || !c->free || !(arena.bytes=vk_app_measure_ram_ex(c->package,c->bytes,c->workspace))) return false;
        arena.base = c->alloc(8,arena.bytes,c->user);
        if(!arena.base) return false;
        p->owned = arena.base;
    }
    p->config=c;
    p->rows=(uint16_t)(rows < c->height ? rows : c->height);
    vk_host_memory_t blob = {(uint8_t *)c->package,c->bytes};
    if(((uintptr_t)arena.base & 7u) || !vk_host_disjoint(arena,c->pixels) ||
       !vk_host_disjoint(arena,c->second) || !vk_host_disjoint(c->pixels,c->second) ||
       !vk_host_disjoint(blob,arena) || !vk_host_disjoint(blob,c->pixels) ||
       !vk_host_disjoint(blob,c->second) ||
       !vk_app_prepare_viewport(&p->app,arena.base,arena.bytes,c->package,c->bytes,NULL,c->callbacks,c->app_user,c->workspace,c->width,c->height) ||
       vk_app_width(&p->app)!=c->width || vk_app_height(&p->app)!=c->height) {
        vk_port_close(p);
        return false;
    }
    return true;
}

/* Existing one-step startup: activate immediately, paint on the first step. */
static inline bool vk_port_open(vk_port_t *p, const vk_port_config_t *c)
{
    if(!vk_port_prepare(p,c)) return false;
    if(!vk_app_activate(&p->app)) {
        vk_port_close(p);
        return false;
    }
    vk_gui_repaint_all(&p->app.gui);
    return true;
}

static inline bool vk_port_draw_rows(void *ctx, uint8_t *buf, size_t y, size_t n,
                                     vk_host_memory_t unused)
{
    (void)unused;
    vk_port_t *p=ctx;
    const vk_port_config_t *c=p->config;
    vk_host_draw_t draw;
    if(!vk_host_draw_init(&draw,(uint16_t *)buf,c->width,0,(int32_t)y,c->width,
                          (int32_t)n,c->providers,c->provider_count)) return false;
    /* A short final band must not reuse color from a previous band. */
    memset(buf,0,n*c->width*2u);
    draw.scratch=c->scratch;
    vk_draw_target_t target=vk_host_draw_target(&draw);
    bool ok=vk_app_render_region(&p->app,&target,0,(int32_t)y,c->width,(int32_t)n);
    p->app.paint.target=p->app.target;
    return ok && vk_host_draw_ok(&draw);
}

static inline vk_host_submit_t vk_port_submit_rows(void *ctx, const uint8_t *buf,
                                                   size_t y, size_t rows)
{
    const vk_port_config_t *c=((vk_port_t *)ctx)->config;
    return c->present ? c->present(c->user,buf,y,rows) : VK_HOST_DONE;
}

static inline bool vk_port_drain(void *ctx)
{
    const vk_port_config_t *c=((vk_port_t *)ctx)->config;
    return c->wait(c->user);
}

static inline bool vk_port_dirty_band(void *ctx, size_t y, size_t rows)
{
    vk_port_t *p=(vk_port_t *)ctx;
    return vk_app_repaint_intersects(&p->app,0,(int32_t)y,p->config->width,(int32_t)rows);
}

/* A controller with its own GRAM can retain untouched rows. Streaming
 * panels, initial paint and unbounded damage always take the full path. */
static inline bool vk_port_present(vk_port_t *p)
{
    if(!p || !p->config || !p->app.mounted || p->app.phase==VK_APP_RETIRED) return false;
    const vk_port_config_t *c=p->config;
    vk_host_tiles_t ops={p,vk_port_draw_rows,vk_port_submit_rows,c->wait ? vk_port_drain : NULL};
    vk_host_memory_t empty={0};
    bool partial=c->present && c->retained_rows && vk_app_is_live(&p->app) &&
                 !vk_app_repaint_is_full(&p->app) && vk_app_repaint_count(&p->app);
    if(!vk_host_draw_bands(&ops,c->height,(size_t)c->width*2,p->rows,c->pixels,c->second,
                           empty,partial ? vk_port_dirty_band : NULL)) {
        vk_gui_repaint_all(&p->app.gui);
        return false;
    }
    vk_app_repaint_clear(&p->app);
    return true;
}

/* Drain every transfer before enabling application effects. On failure the
 * owner must unwind its bindings before closing the Port. A live application
 * still needs the product's health checks and durable boot confirmation. */
static inline bool vk_port_present_and_activate(vk_port_t *p)
{
    return p && p->app.phase==VK_APP_PREPARED && vk_port_present(p) && vk_app_activate(&p->app);
}

static inline bool vk_port_step(vk_port_t *p, uint32_t now)
{
    if(!p || !p->config || !vk_app_is_live(&p->app)) return false;
    const vk_port_config_t *c=p->config;
    return !vk_app_step(&p->app,now,c->update,c->app_user).dirty || vk_port_present(p);
}
#endif
