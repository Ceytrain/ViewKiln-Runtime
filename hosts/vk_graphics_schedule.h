#ifndef VK_GRAPHICS_SCHEDULE_H
#define VK_GRAPHICS_SCHEDULE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Host-only row scheduling. Pools belong to the caller and must be disjoint.
 * Render is synchronous. Present returns DONE, QUEUED, or FAILED (no ownership
 * taken). A queued transfer owns the buffer until wait returns, even on error.
 * The host may decline double buffering. No driver identifiers enter the UI. */
typedef struct {
    uint8_t *base;
    size_t bytes;
} vk_host_memory_t;

static inline vk_host_memory_t vk_host_region(vk_host_memory_t pool, size_t offset,
                                              size_t bytes, size_t alignment)
{
    vk_host_memory_t empty = {NULL, 0};
    if(!pool.base || pool.bytes > UINTPTR_MAX - (uintptr_t)pool.base || !alignment || (alignment & (alignment - 1)) ||
       offset > pool.bytes || bytes > pool.bytes - offset ||
       ((uintptr_t)(pool.base + offset) & (alignment - 1))) return empty;
    vk_host_memory_t region = {pool.base + offset, bytes};
    return region;
}

typedef enum { VK_HOST_FAILED, VK_HOST_DONE, VK_HOST_QUEUED } vk_host_submit_t;
typedef struct {
    void *user;
    bool (*render)(void *, uint8_t *, size_t y, size_t rows, vk_host_memory_t scratch);
    vk_host_submit_t (*present)(void *, const uint8_t *, size_t y, size_t rows);
    bool (*wait)(void *);
} vk_host_tiles_t;

static inline bool vk_host_disjoint(vk_host_memory_t a, vk_host_memory_t b)
{
    uintptr_t x = (uintptr_t)a.base, y = (uintptr_t)b.base;
    if(!a.bytes || !b.bytes) return true;
    return x && y && a.bytes <= UINTPTR_MAX-x && b.bytes <= UINTPTR_MAX-y &&
           (x+a.bytes <= y || y+b.bytes <= x);
}

/* Exactly one fence in flight. Overlap rendering i+1 with transfer i, then
 * drain before the next submit. Without wait, present must be synchronous. */
static inline bool vk_host_draw_bands(const vk_host_tiles_t *host, size_t height,
                                      size_t row_bytes, size_t tile_rows,
                                      vk_host_memory_t first, vk_host_memory_t second,
                                      vk_host_memory_t scratch,
                                      bool (*needed)(void *, size_t, size_t))
{
    if(!host || !host->render || !host->present || !height || !row_bytes ||
       !tile_rows || !first.base || first.bytes / row_bytes < tile_rows) return false;
    bool overlap = host->wait && second.base && second.bytes / row_bytes >= tile_rows;
    if(overlap) {
        uintptr_t a = (uintptr_t)first.base, b = (uintptr_t)second.base;
        if((a > b ? a - b : b - a) < row_bytes * tile_rows) overlap = false;
    }
    if(first.bytes > UINTPTR_MAX-(uintptr_t)first.base || !vk_host_disjoint(first, scratch) ||
       (overlap && (second.bytes > UINTPTR_MAX-(uintptr_t)second.base ||
                    !vk_host_disjoint(second, scratch)))) return false;
    bool pending = false, other = false;
    for(size_t y = 0; y < height;) {
        size_t rows = height - y < tile_rows ? height - y : tile_rows;
        if(needed && !needed(host->user,y,rows)) {
            y += rows;
            continue;
        }
        uint8_t *dst = other ? second.base : first.base;
        bool drawn = host->render(host->user, dst, y, rows, scratch);
        if(pending && !host->wait(host->user)) return false;
        if(!drawn) return false;
        vk_host_submit_t status = host->present(host->user, dst, y, rows);
        if(status != VK_HOST_DONE && status != VK_HOST_QUEUED) return false;
        pending = status == VK_HOST_QUEUED;
        if(pending && !host->wait) return false;
        if(pending && !overlap) {
            if(!host->wait(host->user)) return false;
            pending = false;
        }
        if(overlap) other = !other;
        y += rows;
    }
    return !pending || host->wait(host->user);
}

static inline bool vk_host_draw_tiles(const vk_host_tiles_t *host, size_t height,
                                      size_t row_bytes, size_t tile_rows,
                                      vk_host_memory_t first, vk_host_memory_t second,
                                      vk_host_memory_t scratch)
{
    return vk_host_draw_bands(host,height,row_bytes,tile_rows,first,second,scratch,NULL);
}
#endif
