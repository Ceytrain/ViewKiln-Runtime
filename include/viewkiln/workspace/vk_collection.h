#ifndef VK_WORKSPACE_COLLECTION_H
#define VK_WORKSPACE_COLLECTION_H
#include "viewkiln/workspace/vk_app.h"
#include "viewkiln/core/vk_snapshot.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    vk_app_t *app;
    const uint8_t *plan;
    int32_t *keys;
    const vk_collection_row_t *pending;
    uint32_t first, capacity, visible, revision, total, next_count, next_revision;
    bool ready, queued;
} vk_collection_t;

/* Bind after mount/reload. keys is caller-owned for the binding lifetime.
 * All operations are serialized on the UI thread. No worker is created. */
bool vk_collection_bind(vk_collection_t *list, vk_app_t *app, const char *name,
                        int32_t *keys, uint32_t capacity);
/* One pending snapshot, never overwritten. Borrow the rows, cells and strings
 * unchanged until apply or close. total includes rows omitted by the provider.
 * Revisions increase modulo 2^32, with gaps smaller than 2^31. */
bool vk_collection_offer(vk_collection_t *list, const vk_collection_row_t *rows,
                         uint32_t count, uint32_t total, uint32_t revision);
bool vk_collection_apply(vk_collection_t *list);
void vk_collection_close(vk_collection_t *list);
bool vk_collection_key(const vk_collection_t *list, uint32_t node, int32_t *key);

#ifdef __cplusplus
}
#endif
#endif
