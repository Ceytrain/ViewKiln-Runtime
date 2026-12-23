#include "viewkiln/core/vk_core.h"

void vk_gui_hook_subscribe(vk_gui_ctx_t *ctx, vk_gui_hook_listener_t *listener)
{
    if(listener == NULL || (listener->leaving == NULL && listener->mounted == NULL)) return;
    for(const vk_gui_hook_listener_t *entry = ctx->lifecycle; entry; entry = entry->next)
        if(entry == listener) return;
    listener->next = ctx->lifecycle;
    ctx->lifecycle = listener;
}

void vk_gui_hook_unsubscribe(vk_gui_ctx_t *ctx, vk_gui_hook_listener_t *listener)
{
    if(listener == NULL) return;
    vk_gui_hook_listener_t **link = &ctx->lifecycle;
    while(*link != NULL && *link != listener) link = &(*link)->next;
    if(*link == NULL) return;
    *link = listener->next;
    listener->next = NULL;
}

void vk_gui_hook_nodes_leaving(vk_gui_ctx_t *ctx, uint32_t first, uint32_t count)
{
    uint32_t cap = vk_gui_node_capacity(ctx);
    if(ctx == NULL || ctx->h == NULL || count == 0 || first >= cap ||
       count > cap - first) return;
    for(vk_gui_hook_listener_t *entry = ctx->lifecycle, *next; entry; entry = next) {
        next = entry->next;
        if(entry->leaving) entry->leaving(ctx, first, count, entry->user);
    }
}
