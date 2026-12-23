#include <string.h>
#include "../asset/vk_blob_internal.h"

static bool vk_gui_valid_buffer(const void *buffer, uint32_t count)
{
    return count == 0 || (buffer != NULL && count <= VK_GUI_MAX_NODES);
}

static bool vk_gui_storage_valid(const vk_gui_storage_t *storage)
{
    if(!vk_gui_valid_buffer(storage->text, storage->text_count) ||
       !vk_gui_valid_buffer(storage->overrides, storage->override_capacity) ||
       !vk_gui_valid_buffer(storage->asset_overrides, storage->asset_override_capacity) ||
       !vk_gui_valid_buffer(storage->repaint, storage->repaint_capacity) ||
       !vk_gui_valid_buffer(storage->dyn_nodes, storage->dyn_node_capacity)) {
        return false;
    }
#if SIZE_MAX < UINT64_MAX
    if(storage->dyn_node_capacity != 0 &&
       (uint64_t)storage->dyn_node_capacity * sizeof(*storage->dyn_nodes) > (uint64_t)SIZE_MAX) {
        return false;
    }
#endif
    if(storage->dyn_glyph_capacity != 0 &&
       (storage->dyn_glyphs == NULL ||
        storage->dyn_glyph_capacity > (uint32_t)(SIZE_MAX / sizeof(*storage->dyn_glyphs)))) {
        return false;
    }
    return true;
}

static void vk_gui_reset_storage(vk_gui_ctx_t *ctx)
{
    ctx->override_count = 0;
    ctx->dyn_glyph_used = 0;
    ctx->dyn_node_count = 0;
    if(ctx->storage.text_count != 0 && ctx->storage.text != NULL)
        memset(ctx->storage.text, 0, (size_t)ctx->storage.text_count * sizeof(*ctx->storage.text));
    if(ctx->storage.dyn_glyph_capacity != 0 && ctx->storage.dyn_glyphs != NULL) {
        memset(ctx->storage.dyn_glyphs, 0,
               (size_t)ctx->storage.dyn_glyph_capacity * sizeof(*ctx->storage.dyn_glyphs));
    }
    if(ctx->storage.asset_override_capacity != 0 && ctx->storage.asset_overrides != NULL) {
        memset(ctx->storage.asset_overrides, 0,
               (size_t)ctx->storage.asset_override_capacity * sizeof(*ctx->storage.asset_overrides));
    }
    if(ctx->storage.dyn_node_capacity != 0 && ctx->storage.dyn_nodes != NULL) {
        memset(ctx->storage.dyn_nodes, 0,
               (size_t)ctx->storage.dyn_node_capacity * sizeof(*ctx->storage.dyn_nodes));
    }
}

static vk_gui_err_t vk_gui_check_mount(const uint8_t *blob, uint32_t size,
                                       vk_gui_extension_audit_t audit)
{
    vk_gui_err_t error = vk_gui_blob_audit(blob, size);
    if(error != VK_GUI_OK || audit == NULL) return error;
    return audit((const vk_gui_blob_header_t *)blob);
}

static void vk_gui_session_teardown(vk_gui_ctx_t *ctx)
{
    if(ctx->h == NULL) return;
    vk_gui_hook_nodes_leaving(ctx, 0, vk_gui_node_capacity(ctx));
    vk_gui_event_set_bindings(ctx, NULL, 0);
}

void vk_gui_session_unload(vk_gui_ctx_t *ctx)
{
    if(ctx == NULL || ctx->state == VK_GUI_STATE_TRANSITIONING) return;
    if(ctx->h != NULL) {
        ctx->state = VK_GUI_STATE_TRANSITIONING;
        vk_gui_session_teardown(ctx);
        vk_gui_reset_storage(ctx);
    }
    while(ctx->lifecycle != NULL)
        vk_gui_hook_unsubscribe(ctx, ctx->lifecycle);
    uint32_t revision = ctx->revision;
    vk_gui_error_fn on_error = ctx->on_error;
    void *error_user = ctx->error_user;
    *ctx = (vk_gui_ctx_t){
        .revision = revision,
        .state = VK_GUI_STATE_UNMOUNTED,
        .on_error = on_error,
        .error_user = error_user,
    };
}

static void vk_gui_session_mount(vk_gui_ctx_t *ctx, const uint8_t *blob)
{
#if VK_ENABLE_FRAME_PLAN
    ctx->frame = NULL;
    ctx->indexed_nodes = 0;
    ctx->subtree_index = NULL;
#endif
    vk_gui_blob_mount(ctx, blob);
    ++ctx->revision;
    vk_gui_reset_storage(ctx);
    ctx->last_error = VK_GUI_OK;
    ctx->dirty = true;
    vk_gui_repaint_all(ctx);
    for(vk_gui_hook_listener_t *entry = ctx->lifecycle, *next; entry; entry = next) {
        next = entry->next;
        if(entry->mounted) entry->mounted(ctx, entry->user);
    }
    ctx->state = VK_GUI_STATE_MOUNTED;
}

vk_gui_session_state_t vk_gui_session_state(const vk_gui_ctx_t *ctx)
{
    return ctx ? ctx->state : VK_GUI_STATE_UNMOUNTED;
}

vk_gui_err_t vk_gui_session_init_with_audit(vk_gui_ctx_t *ctx, const uint8_t *blob, uint32_t size,
                              const vk_gui_storage_t *storage, vk_gui_extension_audit_t audit)
{
    if(ctx == NULL) return VK_GUI_E_FORMAT;
    if(ctx->state == VK_GUI_STATE_TRANSITIONING) {
        vk_gui_report_error(ctx, VK_GUI_E_REENTRANT, VK_GUI_NONE32, 0);
        return VK_GUI_E_REENTRANT;
    }
    vk_gui_storage_t requested = storage ? *storage : (vk_gui_storage_t){0};
    if(!vk_gui_storage_valid(&requested)) {
        vk_gui_report_error(ctx, VK_GUI_E_FORMAT, VK_GUI_NONE32, 0);
        return VK_GUI_E_FORMAT;
    }

    vk_gui_err_t error = vk_gui_check_mount(blob, size, audit);
    if(error == VK_GUI_OK && !vk_gui_layout_fits((const vk_gui_blob_header_t *)blob,&requested.layout))
        error=VK_GUI_E_FORMAT;
    if(error != VK_GUI_OK) {
        vk_gui_report_error(ctx, error, VK_GUI_NONE32, 0);
        return error;
    }
    vk_gui_session_unload(ctx);
    ctx->state = VK_GUI_STATE_TRANSITIONING;
    ctx->storage = requested;
    ctx->extension_audit = audit;
    vk_gui_session_mount(ctx, blob);
    return VK_GUI_OK;
}

vk_gui_err_t vk_gui_session_init_with_storage(vk_gui_ctx_t *ctx, const uint8_t *blob, uint32_t size,
                              const vk_gui_storage_t *storage)
{
    return vk_gui_session_init_with_audit(ctx, blob, size, storage, NULL);
}

vk_gui_err_t vk_gui_session_init(vk_gui_ctx_t *ctx, const uint8_t *blob, uint32_t size)
{
    return vk_gui_session_init_with_storage(ctx, blob, size, NULL);
}

vk_gui_err_t vk_gui_session_reload_with_storage(vk_gui_ctx_t *ctx, const uint8_t *blob, uint32_t size,
                                                const vk_gui_storage_t *storage)
{
    if(ctx == NULL) return VK_GUI_E_FORMAT;
    if(ctx->state == VK_GUI_STATE_TRANSITIONING) {
        vk_gui_report_error(ctx, VK_GUI_E_REENTRANT, VK_GUI_NONE32, 0);
        return VK_GUI_E_REENTRANT;
    }
    vk_gui_storage_t requested = storage ? *storage : (vk_gui_storage_t){0};
    if(!vk_gui_storage_valid(&requested)) {
        vk_gui_report_error(ctx, VK_GUI_E_FORMAT, VK_GUI_NONE32, 0);
        return VK_GUI_E_FORMAT;
    }

    vk_gui_err_t error = vk_gui_check_mount(blob, size, ctx->extension_audit);
    if(error == VK_GUI_OK && !vk_gui_layout_fits((const vk_gui_blob_header_t *)blob,&requested.layout))
        error=VK_GUI_E_FORMAT;
    if(error != VK_GUI_OK) {
        vk_gui_report_error(ctx, error, VK_GUI_NONE32, 0);
        return error;
    }
    ctx->state = VK_GUI_STATE_TRANSITIONING;
    vk_gui_session_teardown(ctx);
    vk_gui_reset_storage(ctx);
    ctx->storage = requested;
    vk_gui_session_mount(ctx, blob);
    return VK_GUI_OK;
}

vk_gui_err_t vk_gui_session_reload(vk_gui_ctx_t *ctx, const uint8_t *blob, uint32_t size)
{
    if(ctx == NULL) return VK_GUI_E_FORMAT;
    vk_gui_storage_t current = ctx->storage;
    return vk_gui_session_reload_with_storage(ctx, blob, size, &current);
}

vk_gui_err_t vk_gui_last_error(const vk_gui_ctx_t *ctx)
{
    return ctx ? ctx->last_error : VK_GUI_E_FORMAT;
}

void vk_gui_clear_error(vk_gui_ctx_t *ctx)
{
    if(ctx != NULL) ctx->last_error = VK_GUI_OK;
}

void vk_gui_set_error_handler(vk_gui_ctx_t *ctx, vk_gui_error_fn fn, void *user)
{
    if(ctx == NULL) return;
    ctx->on_error = fn;
    ctx->error_user = user;
}

void vk_gui_report_error(vk_gui_ctx_t *ctx, vk_gui_err_t err, uint32_t node_or_slot, uint32_t detail)
{
    if(ctx == NULL) return;
    ctx->last_error = err;
    if(err != VK_GUI_OK && ctx->on_error != NULL)
        ctx->on_error(ctx->error_user, err, node_or_slot, detail);
}

static uint32_t vk_gui_asset_override_index(const vk_gui_ctx_t *ctx, uint32_t node, uint32_t *out_free)
{
    if(out_free != NULL) *out_free = VK_GUI_NONE32;
    if(ctx->storage.asset_overrides == NULL || ctx->storage.asset_override_capacity == 0)
        return VK_GUI_NONE32;
    uint32_t cap = ctx->storage.asset_override_capacity;
    uint32_t free_slot = VK_GUI_NONE32;
    for(uint32_t i = 0; i < cap; i++) {
        const vk_gui_asset_override_t *entry = &ctx->storage.asset_overrides[i];
        if(entry->used) {
            if(entry->node == node) return i;
        }
        else if(free_slot == VK_GUI_NONE32) {
            free_slot = i;
        }
    }
    if(out_free != NULL) *out_free = free_slot;
    return VK_GUI_NONE32;
}

void vk_gui_set_resource_provider(vk_gui_ctx_t *ctx, const vk_resource_provider_t *provider)
{
    if(ctx == NULL) return;
    if(provider != NULL) {
        ctx->resource_provider = *provider;
    } else {
        ctx->resource_provider.resolve = NULL;
        ctx->resource_provider.user = NULL;
    }
    ctx->dirty = true;
    vk_gui_repaint_all(ctx);
}

uint32_t vk_gui_external_asset_count(const vk_gui_ctx_t *ctx)
{
    if(ctx == NULL || ctx->h == NULL || ctx->assets == NULL) return 0u;
    uint32_t count = 0u;
    for(uint32_t i = 0u; i < ctx->h->asset_count; i++) {
        if((ctx->assets[i].flags & VK_GUI_ASSET_FLAG_EXTERNAL) != 0u) count++;
    }
    return count;
}

bool vk_gui_external_asset_info(const vk_gui_ctx_t *ctx, uint32_t index,
                                uint32_t *out_id, uint32_t *out_size, uint32_t *out_flags)
{
    if(ctx == NULL || ctx->h == NULL || ctx->assets == NULL) return false;
    uint32_t seen = 0u;
    for(uint32_t i = 0u; i < ctx->h->asset_count; i++) {
        const vk_gui_asset_t *a = &ctx->assets[i];
        if((a->flags & VK_GUI_ASSET_FLAG_EXTERNAL) == 0u) continue;
        if(seen == index) {
            if(out_id != NULL) *out_id = a->data_off;
            if(out_size != NULL) *out_size = a->data_size;
            if(out_flags != NULL) *out_flags = a->flags;
            return true;
        }
        seen++;
    }
    return false;
}

bool vk_gui_asset_set_override(vk_gui_ctx_t *ctx, uint32_t node, const vk_gui_asset_override_t *desc)
{
    if(ctx == NULL || desc == NULL || vk_gui_node_get(ctx, node) == NULL) return false;
    if(desc->type != VK_GUI_ASSET_MASK_A8 && desc->type != VK_GUI_ASSET_IMAGE_BGRA8888) return false;
    if(desc->pixels == NULL || desc->w == 0 || desc->h == 0) return false;
    if(desc->w > (uint32_t)INT32_MAX || desc->h > (uint32_t)INT32_MAX ||
       desc->stride > (uint32_t)INT32_MAX) {
        return false;
    }
    if(desc->type == VK_GUI_ASSET_MASK_A8 && desc->stride < desc->w) return false;
    if(desc->type == VK_GUI_ASSET_IMAGE_BGRA8888) {
        if(desc->fmt == VK_GUI_IMG_FMT_RGB565) {
            if((uint64_t)desc->stride < (uint64_t)desc->w * 2u) return false;
        } else if(desc->fmt == VK_GUI_IMG_FMT_RGB565A8) {
            if((uint64_t)desc->stride < (uint64_t)desc->w * 2u || desc->alpha == NULL) return false;
        } else if(desc->fmt == VK_GUI_IMG_FMT_BGRA8888) {
            if((uint64_t)desc->stride < (uint64_t)desc->w * 4u) return false;
        } else {
            return false;
        }
    }

    uint32_t free_slot = VK_GUI_NONE32;
    uint32_t idx = vk_gui_asset_override_index(ctx, node, &free_slot);
    if(idx == VK_GUI_NONE32) idx = free_slot;
    if(idx == VK_GUI_NONE32) {
        vk_gui_report_error(ctx, VK_GUI_E_TOOMANY, node, 0);
        return false;
    }

    vk_gui_asset_override_t entry = *desc;
    entry.node = node;
    entry.used = true;
    ctx->storage.asset_overrides[idx] = entry;
    ctx->dirty = true;
    vk_gui_repaint_node(ctx, node);
    return true;
}

bool vk_gui_asset_clear_override(vk_gui_ctx_t *ctx, uint32_t node)
{
    if(ctx == NULL || vk_gui_node_get(ctx, node) == NULL) return false;
    uint32_t idx = vk_gui_asset_override_index(ctx, node, NULL);
    if(idx == VK_GUI_NONE32) return false;
    ctx->storage.asset_overrides[idx] = (vk_gui_asset_override_t){0};
    ctx->dirty = true;
    vk_gui_repaint_node(ctx, node);
    return true;
}

const vk_gui_asset_override_t *vk_gui_asset_get_override(const vk_gui_ctx_t *ctx, uint32_t node)
{
    if(vk_gui_node_get(ctx, node) == NULL) return NULL;
    uint32_t idx = vk_gui_asset_override_index(ctx, node, NULL);
    return idx != VK_GUI_NONE32 ? &ctx->storage.asset_overrides[idx] : NULL;
}
