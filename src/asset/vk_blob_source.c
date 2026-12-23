#include <stddef.h>
#include <string.h>
#include "viewkiln/asset/vk_blob_source.h"

static const uint8_t *vk_blob_memory_map(void *self, uint32_t offset, uint32_t size)
{
    const vk_blob_memory_source_t *mem = (const vk_blob_memory_source_t *)self;
    if(mem == NULL || mem->data == NULL || size == 0 ||
       (uint64_t)offset + size > mem->size)
        return NULL;
    return mem->data + offset;
}

static bool vk_blob_memory_read(void *self, uint32_t offset, uint8_t *dst, uint32_t size)
{
    const vk_blob_memory_source_t *mem = (const vk_blob_memory_source_t *)self;
    if(mem == NULL || mem->data == NULL || dst == NULL || size == 0 ||
       (uint64_t)offset + size > mem->size)
        return false;
    memcpy(dst, mem->data + offset, size);
    return true;
}

static const vk_blob_source_ops_t vk_blob_memory_ops = {
    .map = vk_blob_memory_map,
    .read = vk_blob_memory_read,
};

vk_blob_source_t vk_blob_source_memory(vk_blob_memory_source_t *mem, const uint8_t *data, uint32_t size)
{
    if(mem == NULL || (size > 0 && data == NULL))
        return (vk_blob_source_t){NULL, NULL, 0};
    mem->data = data;
    mem->size = size;
    return (vk_blob_source_t){
        .ops = &vk_blob_memory_ops,
        .self = mem,
        .size = size,
    };
}

const uint8_t *vk_blob_source_slice(const vk_blob_source_t *src, uint32_t offset, uint32_t size,
                                    vk_blob_cache_t *cache)
{
    if(src == NULL || src->ops == NULL || size == 0 || (uint64_t)offset + size > src->size)
        return NULL;

    if(src->ops->map != NULL) {
        const uint8_t *mapped = src->ops->map(src->self, offset, size);
        if(mapped != NULL) return mapped;
    }

    if(src->ops->read == NULL || cache == NULL || cache->buf == NULL || size > cache->capacity)
        return NULL;

    if(cache->valid && cache->cached_len <= cache->capacity &&
       offset >= cache->cached_offset &&
       (uint64_t)offset + size <= (uint64_t)cache->cached_offset + cache->cached_len)
        return cache->buf + (offset - cache->cached_offset);

    if(!src->ops->read(src->self, offset, cache->buf, size)) {
        cache->valid = false;
        cache->cached_offset = 0;
        cache->cached_len = 0;
        return NULL;
    }
    cache->cached_offset = offset;
    cache->cached_len = size;
    cache->valid = true;
    return cache->buf;
}
