/* SPDX-License-Identifier: Apache-2.0
 * Optional host adapter for the compiler's static RGB565 layout. No allocator
 * or platform API. Keep the const layout and caller-owned pools alive until
 * all users (including transfers) have finished. */
#ifndef VK_MEMORY_PLAN_H
#define VK_MEMORY_PLAN_H
#include "vk_graphics_schedule.h"
#include <string.h>

enum { VK_MEM_USER, VK_MEM_TILE, VK_MEM_SECOND, VK_MEM_CACHE, VK_MEM_ARENA,
       VK_MEM_BUNDLE, VK_MEM_ROLES, VK_MEM_MAX = 21 };
typedef struct {
    const char *name, *pool;
    uint32_t offset, bytes, alignment;
    uint8_t live, role, dma;
} vk_host_slot_t;

typedef struct {
    uint32_t version, width, height, rows, package_bytes, package_crc, count;
    vk_host_slot_t slots[VK_MEM_MAX];
} vk_host_layout_t;

typedef struct {
    const char *name;
    const void *base;
    size_t bytes;
    /* dma_ready asserts reachability AND coherency (or explicit maintenance
     * in present/wait). Never infer it from a memory name. */
    bool writable, dma_ready;
} vk_host_pool_t;

typedef struct {
    const vk_host_layout_t *layout;
    vk_host_memory_t tile, second, cache, arena;
    const void *bundle;
    void *user[VK_MEM_MAX];
} vk_host_binding_t;

/* At startup only. A package identity check, not authentication. */
static inline uint32_t vk_host_memory_crc(const void *data, size_t bytes)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t n = UINT32_MAX;
    /* Two nibble steps per byte keep the table at 64 B. */
    static const uint32_t crc[16] = {
        0x00000000u,0x1db71064u,0x3b6e20c8u,0x26d930acu,
        0x76dc4190u,0x6b6b51f4u,0x4db26158u,0x5005713cu,
        0xedb88320u,0xf00f9344u,0xd6d6a3e8u,0xcb61b38cu,
        0x9b64c2b0u,0x86d3d2d4u,0xa00ae278u,0xbdbdf21cu
    };
    while(bytes--) {
        n ^= *p++;
        n = (n>>4) ^ crc[n&15u];
        n = (n>>4) ^ crc[n&15u];
    }
    return ~n;
}

/* Shared placement checks. A capacity binding needs a planned arena and the
 * new image's measured requirement. A bundle slot always bounds the image. */
static inline bool vk_host_bind_plan_impl(vk_host_binding_t *out, const vk_host_layout_t *l,
                                          const vk_host_pool_t *pools, size_t count,
                                          const void *blob, size_t bytes, size_t arena_need,
                                          bool fixed_package)
{
    vk_host_binding_t empty = {0};
    if(!out) return false;
    *out = empty;
    if(!l || !pools || !count || count>8 || l->version!=1 || l->count>VK_MEM_MAX ||
       !l->width || l->width>65535 || !l->height || l->height>65535 || !l->rows ||
       l->rows>l->height || l->rows>SIZE_MAX/2/l->width ||
       !blob || !bytes || (fixed_package && bytes!=l->package_bytes) ||
       bytes>UINTPTR_MAX-(uintptr_t)blob) return false;
    size_t tile_bytes = (size_t)l->rows*l->width*2;
    for(size_t i=0;i<count;++i) {
        if(!pools[i].name || !pools[i].base || !pools[i].bytes ||
           pools[i].bytes>UINTPTR_MAX-(uintptr_t)pools[i].base) return false;
        for(size_t j=0;j<i;++j)
            if(!strcmp(pools[i].name,pools[j].name)) return false;
    }
    bool async = false;
    for(size_t i=0;i<l->count;++i) if(l->slots[i].role==VK_MEM_SECOND) async=true;
    unsigned roles=0;
    vk_host_binding_t bound = {0};
    bound.bundle=blob;
    for(size_t i=0;i<l->count;++i) {
        const vk_host_slot_t *s=&l->slots[i];
        if(!s->name || !s->pool || !s->bytes || !s->alignment ||
           (s->alignment & (s->alignment-1)) || s->role>=VK_MEM_ROLES ||
           (s->live!=1 && s->live!=6 && s->live!=7 && (async || (s->live!=2 && s->live!=4))))
            return false;
        if(s->role && (roles & (1u<<s->role))) return false;
        roles |= 1u<<s->role;
        const vk_host_pool_t *p=NULL;
        for(size_t j=0;j<count;++j) if(!strcmp(pools[j].name,s->pool)) p=&pools[j];
        if(!p || (s->role!=VK_MEM_BUNDLE && !p->writable) || (s->dma && !p->dma_ready) ||
           s->offset>p->bytes || s->bytes>p->bytes-s->offset) return false;
        uintptr_t a=(uintptr_t)p->base+s->offset;
        if(a & (s->alignment-1)) return false;
        if(s->role==VK_MEM_BUNDLE) {
            if(a!=(uintptr_t)blob || bytes>s->bytes || s->live!=7 || s->offset) return false;
            for(size_t j=0;j<i;++j) {
                uintptr_t other=(uintptr_t)bound.user[j];
                if(a<other+l->slots[j].bytes && other<a+s->bytes) return false;
            }
            continue;
        }
        vk_host_memory_t r={(uint8_t *)a,s->bytes};
        if(a<(uintptr_t)blob+bytes && (uintptr_t)blob<a+s->bytes) return false;
        for(size_t j=0;j<i;++j) {
            const vk_host_slot_t *other=&l->slots[j];
            if(other->role==VK_MEM_BUNDLE) {
                if(a<(uintptr_t)blob+other->bytes && (uintptr_t)blob<a+s->bytes) return false;
                continue;
            }
            vk_host_memory_t prev={(uint8_t *)bound.user[j],other->bytes};
            if(!strcmp(s->name,other->name) ||
               (((s->live & other->live) || strcmp(s->pool,other->pool)) &&
                !vk_host_disjoint(prev,r))) return false;
        }
        bound.user[i]=r.base;
        if(s->role==VK_MEM_TILE || s->role==VK_MEM_SECOND) {
            if(s->live!=6 || s->bytes!=tile_bytes || s->alignment<2) return false;
            if(s->role==VK_MEM_TILE) bound.tile=r;
            else bound.second=r;
        } else if(s->role==VK_MEM_ARENA) {
            if(s->live!=7 || !arena_need || r.bytes<arena_need || s->alignment<8) return false;
            bound.arena=r;
        } else if(s->role==VK_MEM_CACHE) {
            if(s->live!=6) return false;
            bound.cache=r;
        }
    }
    if(!bound.tile.base) return false;
    if(fixed_package) {
        if(vk_host_memory_crc(blob,bytes)!=l->package_crc) return false;
    } else if(!bound.arena.base) return false;
    bound.layout=l;
    *out=bound;
    return true;
}

/* Fixed package. Unplanned bundle and arena remain external. */
static inline bool vk_host_bind_plan(vk_host_binding_t *out, const vk_host_layout_t *l,
                                     const vk_host_pool_t *pools, size_t count,
                                     const void *blob, size_t bytes, size_t arena_need)
{
    return vk_host_bind_plan_impl(out,l,pools,count,blob,bytes,arena_need,true);
}

/* Call only during the declared phase. A load reservation expires before
 * the first frame. Render/present reservations obey the scheduler fences. */
static inline vk_host_memory_t vk_host_reservation_for(const vk_host_binding_t *b,const char *name,
                                                       uint8_t required_live)
{
    vk_host_memory_t r={NULL,0};
    if(b && b->layout && name) for(size_t i=0;i<b->layout->count;++i) {
        const vk_host_slot_t *s=&b->layout->slots[i];
        if(s->role==VK_MEM_USER && (s->live & required_live)==required_live && !strcmp(s->name,name)) {
            r.base=(uint8_t *)b->user[i];
            r.bytes=s->bytes;
            break;
        }
    }
    return r;
}

static inline vk_host_memory_t vk_host_reservation(const vk_host_binding_t *b,const char *name)
{
    return vk_host_reservation_for(b,name,0);
}

/* Receive buffers, external cache storage and producer queues can outlive
 * a frame. Never return a load-only or phase-reused region to them. */
static inline vk_host_memory_t vk_host_resident(const vk_host_binding_t *b,const char *name)
{
    return vk_host_reservation_for(b,name,7);
}

static inline bool vk_host_draw_plan(const vk_host_binding_t *b,const vk_host_tiles_t *host)
{
    if(!b || !b->layout || !host || (b->second.base && !host->wait)) return false;
    return vk_host_draw_tiles(host,b->layout->height,b->layout->width*2,b->layout->rows,
                              b->tile,b->second,b->cache);
}
#endif
