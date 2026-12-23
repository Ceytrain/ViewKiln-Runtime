#include "viewkiln/core/vk_core.h"

void vk_gui_event_set_bindings(vk_gui_ctx_t *ctx, const vk_gui_event_binding_t *bindings,
                           size_t count)
{
    ctx->event_bindings = bindings;
    ctx->event_binding_count = bindings ? count : 0;
}

bool vk_gui_event_dispatch(vk_gui_ctx_t *ctx, uint32_t target, vk_gui_event_id_t id,
                 const void *data, size_t size)
{
    if(ctx->h == NULL || target >= ctx->h->node_count || (data == NULL && size != 0))
        return false;

    for(size_t i = 0; i < ctx->event_binding_count; i++) {
        const vk_gui_event_binding_t *entry = &ctx->event_bindings[i];
        if(entry->target != target || entry->id != id || entry->handle == NULL) continue;
        entry->handle(ctx, target, id, data, size, entry->user);
        return true;
    }
    return false;
}
