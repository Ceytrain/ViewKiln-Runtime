#ifndef VK_BLOB_SOURCE_H
#define VK_BLOB_SOURCE_H

#include <stdbool.h>
#include <stdint.h>

/* Read-only access to mapped or externally supplied bytes. */
typedef struct {
    const uint8_t *(*map)(void *self, uint32_t offset, uint32_t size);
    bool (*read)(void *self, uint32_t offset, uint8_t *dst, uint32_t size);
} vk_blob_source_ops_t;

typedef struct {
    const vk_blob_source_ops_t *ops;
    void *self;
    uint32_t size;
} vk_blob_source_t;

typedef struct {
    const uint8_t *data;
    uint32_t size;
} vk_blob_memory_source_t;

typedef struct {
    uint8_t *buf;
    uint32_t capacity;
    uint32_t cached_offset;
    uint32_t cached_len;
    bool valid;
} vk_blob_cache_t;

/** Wrap a linear/XIP memory buffer into a vk_blob_source_t (vtable in Flash). */
vk_blob_source_t vk_blob_source_memory(vk_blob_memory_source_t *mem, const uint8_t *data, uint32_t size);

/**
 * Borrow a contiguous byte slice [offset, offset+size) from source.
 * Uses zero-copy map() when supported, or reads into caller-owned cache (reusing hits).
 * Returns NULL fail-closed on invalid bounds, overflow, or insufficient cache capacity.
 */
const uint8_t *vk_blob_source_slice(const vk_blob_source_t *src, uint32_t offset, uint32_t size,
                                    vk_blob_cache_t *cache);

#endif
