/* SPDX-License-Identifier: Apache-2.0
 * Optional startup adapter. Each source borrows a pool or supplies a matched
 * allocator pair. Keep the sources live until all transfers and users stop.
 * Zero-initialize owned. The application never sees allocator policy. */
#ifndef VK_MEMORY_SUPPLY_H
#define VK_MEMORY_SUPPLY_H
#include "vk_memory_plan.h"
#include "viewkiln/asset/vk_wire.h"
#include "viewkiln/backend/vk_backend_effects.h"
#include "viewkiln/workspace/vk_app.h"

/* One contiguous reservation, shared by serial RGB565+A8 operations.
 * Validate the backing storage before publishing either pointer. */
static inline bool vk_host_supply_layer(vk_backend_layer_surface_t *out,
                                        const vk_host_binding_t *binding, const char *name)
{
    if(!out) return false;
    memset(out,0,sizeof(*out));
    vk_host_memory_t mem=vk_host_reservation_for(binding,name,2);
    size_t pixels=mem.bytes/3u;
    if(!mem.base || ((uintptr_t)mem.base&1u) || !pixels) return false;
    out->pixels=(uint16_t *)mem.base;
    out->alpha=mem.base+2u*pixels;
    out->pixel_capacity=pixels;
    return true;
}

typedef struct {
    vk_host_pool_t pool;
    void *(*alloc)(size_t alignment, size_t bytes, void *user);
    void (*release)(void *base, void *user);
    void *user;
    void *owned;
} vk_host_supply_t;

static inline void vk_host_release_pools(vk_host_supply_t *sources, size_t count)
{
    while(count) {
        vk_host_supply_t *s = &sources[--count];
        if(s->owned) {
            s->release(s->owned, s->user);
            s->owned = NULL;
        }
    }
}

/* Startup only. Allocation is once per missing pool, never per object.
 * A bundle pool must already contain the package and is always borrowed. */
static inline bool vk_host_supply_bind_impl(vk_host_binding_t *out, const vk_host_layout_t *layout,
                                            vk_host_supply_t *sources, size_t count,
                                            const void *package, size_t bytes, size_t arena_need,
                                            bool fixed_package)
{
    if(!out || !sources || !layout || layout->count > VK_MEM_MAX || !count || count > 8)
        return false;
    for(size_t i=0; i<count; ++i) if(sources[i].owned) return false;
    memset(out, 0, sizeof(*out));
    if(!fixed_package && !arena_need) return false;
    vk_host_pool_t pools[8];
    for(size_t i=0; i<count; ++i) {
        vk_host_supply_t *s = &sources[i];
        vk_host_pool_t *p = &pools[i];
        *p = s->pool;
        if(!p->name) goto failed;
        if(p->base) continue;
        if(!p->writable || !s->alloc || !s->release) goto failed;
        size_t end=0, align=sizeof(void *);
        for(size_t j=0; j<layout->count; ++j) {
            const vk_host_slot_t *r=&layout->slots[j];
            if(!r->pool || strcmp(p->name,r->pool)) continue;
            if(r->role==VK_MEM_BUNDLE || !r->alignment || (r->alignment & (r->alignment-1)) ||
               (r->dma && !p->dma_ready) || (uint64_t)r->offset+r->bytes>SIZE_MAX) goto failed;
            size_t last=(size_t)r->offset+r->bytes;
            if(last>end) end=last;
            if(r->alignment>align) align=r->alignment;
        }
        if(!end || (p->bytes && end>p->bytes)) goto failed;
        p->bytes=end;
        s->owned=s->alloc(align,end,s->user);
        if(!s->owned) goto failed;
        p->base=s->owned;
    }
    if(vk_host_bind_plan_impl(out,layout,pools,count,package,bytes,arena_need,fixed_package)) return true;
failed:
    vk_host_release_pools(sources,count);
    return false;
}

/* Match the original package length and CRC, including for fixed firmware. */
static inline bool vk_host_supply_bind(vk_host_binding_t *out, const vk_host_layout_t *layout,
                                       vk_host_supply_t *sources, size_t count,
                                       const void *package, size_t bytes, size_t arena_need)
{
    return vk_host_supply_bind_impl(out,layout,sources,count,package,bytes,arena_need,true);
}

/* Reuse firmware pool reservations for an independently authorized VKP.
 * The caller supplies a stable readable extent, including when stored outside
 * the pools. Pass the same workspace options to the Port. This checks memory
 * only: the product still owns compatibility, authorization and recovery. */
static inline bool vk_host_supply_bind_capacity(vk_host_binding_t *out, const vk_host_layout_t *layout,
                                                vk_host_supply_t *sources, size_t count,
                                                const uint8_t *package, size_t bytes,
                                                const vk_component_workspace_config_t *workspace)
{
    size_t need=0;
    if(package && !((uintptr_t)package & 3u) && bytes>=VK_BUNDLE_HEADER_SIZE &&
       bytes==(uint32_t)bytes && bytes<=UINTPTR_MAX-(uintptr_t)package &&
       vk_wire_read_u32(package)==VK_BUNDLE_MAGIC)
        need=vk_app_measure_ram_min(package,(uint32_t)bytes,workspace);
    return vk_host_supply_bind_impl(out,layout,sources,count,package,bytes,need,false);
}
#endif
