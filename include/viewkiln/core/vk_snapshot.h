#ifndef VK_CORE_SNAPSHOT_H
#define VK_CORE_SNAPSHOT_H
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Field names are hashed once with vk_app_hash_name. A missing cell or a
 * null text pointer is rendered as "--". The row key is implicit. */
typedef struct {
    uint32_t field;
    int32_t number;
    const char *text;
} vk_collection_cell_t;

typedef struct {
    int32_t key;
    const vk_collection_cell_t *cells;
    uint32_t count;
} vk_collection_row_t;

/* Immutable borrowed batch. The provider retains ownership through commit. */
typedef struct {
    const vk_collection_row_t *rows;
    uint32_t count, total, revision;
} vk_snapshot_t;

typedef struct {
    int32_t *keys;
    uint32_t capacity, visible, revision;
    bool ready, queued;
    vk_snapshot_t next;
} vk_snapshot_state_t;

/* Single producer on the caller's thread. No GUI, clock, heap or OS. */
bool vk_snapshot_offer(vk_snapshot_state_t *state, vk_snapshot_t batch);
int32_t vk_snapshot_index(const vk_snapshot_state_t *state, int32_t key);
bool vk_snapshot_replaced(const vk_snapshot_state_t *state, uint32_t index);
const vk_collection_cell_t *vk_snapshot_field(const vk_collection_row_t *row, uint32_t id);
bool vk_snapshot_commit(vk_snapshot_state_t *state);
#ifdef __cplusplus
}
#endif
#endif
