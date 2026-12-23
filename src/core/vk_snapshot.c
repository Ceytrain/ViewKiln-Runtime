#include "viewkiln/core/vk_snapshot.h"
#include <stddef.h>

bool vk_snapshot_offer(vk_snapshot_state_t *s, vk_snapshot_t batch)
{
    const vk_collection_row_t *rows = batch.rows;
    uint32_t count = batch.count, total = batch.total, revision = batch.revision;
    if(!s || !s->keys || !s->capacity || s->capacity > 32 || s->queued || (count && !rows) || total < count ||
       (s->ready && (revision == s->revision || revision - s->revision >= UINT32_C(0x80000000)))) return false;
    if(count > s->capacity) count = s->capacity;
    for(uint32_t i = 0; i < count; ++i) {
        if(rows[i].count > 16 || (rows[i].count && !rows[i].cells)) return false;
        for(uint32_t j = 0; j < i; ++j)
            if(rows[j].key == rows[i].key) return false;
        for(uint32_t j = 0; j < rows[i].count; ++j)
            for(uint32_t k = 0; k < j; ++k)
                if(rows[i].cells[j].field == rows[i].cells[k].field) return false;
    }
    s->next = batch;
    s->next.count = count;
    s->queued = true;
    return true;
}

int32_t vk_snapshot_index(const vk_snapshot_state_t *s, int32_t key)
{
    if(s && s->queued)
        for(uint32_t i = 0; i < s->next.count; ++i)
            if(s->next.rows[i].key == key) return (int32_t)i;
    return -1;
}

bool vk_snapshot_replaced(const vk_snapshot_state_t *s, uint32_t i)
{
    return s && s->queued && i < s->visible &&
           (i >= s->next.count || s->keys[i] != s->next.rows[i].key);
}

const vk_collection_cell_t *vk_snapshot_field(const vk_collection_row_t *row, uint32_t id)
{
    if(row)
        for(uint32_t i = 0; i < row->count; ++i)
            if(row->cells[i].field == id) return row->cells + i;
    return NULL;
}

bool vk_snapshot_commit(vk_snapshot_state_t *s)
{
    if(!s || !s->queued) return false;
    for(uint32_t i = 0; i < s->next.count; ++i) s->keys[i] = s->next.rows[i].key;
    s->visible = s->next.count;
    s->revision = s->next.revision;
    s->next = (vk_snapshot_t){0};
    s->ready = true;
    s->queued = false;
    return true;
}
