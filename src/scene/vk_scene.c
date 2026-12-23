#include "vk_scene_internal.h"

bool vk_gui_scene_view_valid(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view)
{
    if(ctx == NULL || ctx->h == NULL || view == NULL ||
       view->viewport.w < 0 || view->viewport.h < 0) {
        return false;
    }
    if(view->first <= ctx->h->node_count &&
       view->count <= ctx->h->node_count - view->first) {
        return true;
    }
    return view->count == 1u && vk_gui_node_is_dynamic(ctx, view->first);
}

bool vk_gui_scene_node_in_view(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view, uint32_t node)
{
    if(!vk_gui_scene_view_valid(ctx, view) || vk_gui_node_get(ctx, node) == NULL) return false;
    if(vk_gui_node_is_dynamic(ctx, view->first)) {
        return vk_gui_node_is_descendant(ctx, view->first, node);
    }
    uint32_t cur = node;
    if(cur >= ctx->h->node_count) {
        for(uint32_t step = 0; step <= VK_GUI_DYN_MAX_DEPTH; step++) {
            uint32_t p = vk_gui_node_parent(ctx, cur);
            if(p == VK_GUI_NONE32) return false;
            cur = p;
            if(cur < ctx->h->node_count) break;
        }
        if(cur >= ctx->h->node_count) return false;
    }
    return cur >= view->first && cur - view->first < view->count;
}

uint32_t vk_gui_node_base_visual(const vk_gui_ctx_t *ctx, uint32_t node, void *user)
{
    (void)user;
    const vk_gui_node_t *n = vk_gui_node_get(ctx, node);
    return n != NULL ? n->visual : VK_GUI_NONE32;
}

uint32_t vk_gui_node_parent(const vk_gui_ctx_t *ctx, uint32_t i)
{
    if(ctx == NULL || ctx->h == NULL) return VK_GUI_NONE32;
    if(i >= ctx->h->node_count) {
        uint32_t slot = i - ctx->h->node_count;
        if(ctx->storage.dyn_nodes != NULL && slot < ctx->storage.dyn_node_capacity &&
           ctx->storage.dyn_nodes[slot].used) {
            return ctx->storage.dyn_nodes[slot].parent;
        }
        return VK_GUI_NONE32;
    }
    for(uint32_t j = i; j-- > 0; ) {
        if(j + ctx->nodes[j].subtree > i) return j;
    }
    return VK_GUI_NONE32;
}

bool vk_gui_node_subtree_range(const vk_gui_ctx_t *ctx, uint32_t node, uint32_t *first, uint32_t *count)
{
    if(ctx == NULL || ctx->h == NULL || node >= ctx->h->node_count ||
       first == NULL || count == NULL) {
        return false;
    }
    *first = node;
    *count = ctx->nodes[node].subtree;
    return true;
}

static uint32_t vk_gui_find_uid(const vk_gui_ctx_t *ctx, uint32_t uid,
                                uint32_t first, uint32_t count)
{
    if(uid == 0u) return VK_GUI_NONE32;
    for(uint32_t i = first; i < first + count; i++) {
        if(ctx->nodes[i].user_id == uid) return i;
    }
    return VK_GUI_NONE32;
}

uint32_t vk_gui_node_by_uid(const vk_gui_ctx_t *ctx, uint32_t uid)
{
    if(ctx == NULL || ctx->h == NULL || uid == 0u) return VK_GUI_NONE32;
    uint32_t found = vk_gui_find_uid(ctx, uid, 0, ctx->h->node_count);
    if(found != VK_GUI_NONE32) return found;
    if(ctx->dyn_node_count > 0u && ctx->storage.dyn_nodes != NULL) {
        for(uint32_t s = 0; s < ctx->storage.dyn_node_capacity; s++) {
            const vk_gui_dyn_node_t *d = &ctx->storage.dyn_nodes[s];
            if(d->used && d->node.user_id == uid) return ctx->h->node_count + s;
        }
    }
    return VK_GUI_NONE32;
}

uint32_t vk_gui_node_by_uid_in(const vk_gui_ctx_t *ctx, uint32_t root, uint32_t uid)
{
    if(ctx == NULL || ctx->h == NULL || uid == 0u || vk_gui_node_get(ctx, root) == NULL) {
        return VK_GUI_NONE32;
    }
    if(!vk_gui_node_is_dynamic(ctx, root)) {
        uint32_t first, count;
        if(vk_gui_node_subtree_range(ctx, root, &first, &count)) {
            uint32_t found = vk_gui_find_uid(ctx, uid, first, count);
            if(found != VK_GUI_NONE32) return found;
        }
    }
    if(ctx->dyn_node_count > 0u && ctx->storage.dyn_nodes != NULL) {
        for(uint32_t s = 0; s < ctx->storage.dyn_node_capacity; s++) {
            const vk_gui_dyn_node_t *d = &ctx->storage.dyn_nodes[s];
            if(d->used && d->node.user_id == uid) {
                uint32_t cand = ctx->h->node_count + s;
                if(vk_gui_node_is_descendant(ctx, root, cand)) return cand;
            }
        }
    }
    return VK_GUI_NONE32;
}

vk_gui_node_ref_t vk_gui_node_ref(const vk_gui_ctx_t *ctx, uint32_t node)
{
    if(ctx == NULL || ctx->h == NULL || vk_gui_node_get(ctx, node) == NULL) {
        return (vk_gui_node_ref_t){0};
    }
    uint32_t gen = 0u;
    if(node >= ctx->h->node_count) {
        gen = ctx->storage.dyn_nodes[node - ctx->h->node_count].generation;
    }
    return (vk_gui_node_ref_t){ctx, ctx->revision, node, gen};
}

uint32_t vk_gui_node_resolve(const vk_gui_ctx_t *ctx, vk_gui_node_ref_t reference)
{
    if(ctx == NULL || reference.session != ctx || reference.revision != ctx->revision ||
       ctx->h == NULL || vk_gui_node_get(ctx, reference.index) == NULL) {
        return VK_GUI_NONE32;
    }
    if(reference.index >= ctx->h->node_count) {
        uint32_t slot = reference.index - ctx->h->node_count;
        if(ctx->storage.dyn_nodes[slot].generation != reference.generation) {
            return VK_GUI_NONE32;
        }
    }
    else if(reference.generation != 0u) {
        return VK_GUI_NONE32;
    }
    return reference.index;
}

bool vk_gui_node_is_focusable(const vk_gui_ctx_t *ctx, uint32_t node, const vk_gui_rect_t *viewport)
{
    const vk_gui_node_t *n = vk_gui_node_get(ctx, node);
    if(n == NULL || viewport == NULL) return false;
    if((n->flags & (VK_GUI_NODE_FLAG_FOCUSABLE | VK_GUI_NODE_FLAG_HIT)) == 0u) {
        return false;
    }
    vk_gui_node_geometry_t geo;
    if(!vk_gui_node_get_geometry_in(ctx, node, viewport, &geo)) return false;
    return geo.visible && !geo.hit_disabled &&
           geo.bounds.w > 0 && geo.bounds.h > 0 &&
           geo.clip.w > 0 && geo.clip.h > 0;
}

static uint32_t vk_gui_next_node_dfs(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view,
                                     uint32_t cur)
{
    if(cur == VK_GUI_NONE32) return view->first;

    uint32_t child = vk_gui_node_first_child(ctx, cur);
    if(child != VK_GUI_NONE32 && vk_gui_scene_node_in_view(ctx, view, child)) {
        return child;
    }

    uint32_t walk = cur;
    uint32_t cap = vk_gui_node_capacity(ctx);
    bool dyn_root = vk_gui_node_is_dynamic(ctx, view->first);
    for(uint32_t step = 0; step < cap; step++) {
        if(dyn_root && walk == view->first) return VK_GUI_NONE32;

        uint32_t sib = vk_gui_node_next_sibling(ctx, walk);
        if(sib != VK_GUI_NONE32 && vk_gui_scene_node_in_view(ctx, view, sib)) {
            return sib;
        }

        uint32_t p = vk_gui_node_parent(ctx, walk);
        if(p == VK_GUI_NONE32) {
            if(walk < ctx->h->node_count) {
                uint32_t next_root = walk + ctx->nodes[walk].subtree;
                if(next_root >= view->first && next_root - view->first < view->count) {
                    return next_root;
                }
            }
            return VK_GUI_NONE32;
        }
        if(!vk_gui_scene_node_in_view(ctx, view, p)) return VK_GUI_NONE32;
        walk = p;
    }
    return VK_GUI_NONE32;
}

uint32_t vk_gui_scene_next_focusable(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view,
                                     uint32_t current, int32_t direction)
{
    if(ctx == NULL || !vk_gui_scene_view_valid(ctx, view) || view->count == 0u) {
        return VK_GUI_NONE32;
    }

    if(ctx->dyn_node_count == 0u && !vk_gui_node_is_dynamic(ctx, view->first)) {
        if(current < view->first || current - view->first >= view->count) {
            for(uint32_t step = 0; step < view->count; step++) {
                uint32_t offset = direction >= 0 ? step : (view->count - 1u - step);
                uint32_t cand = view->first + offset;
                if(vk_gui_node_is_focusable(ctx, cand, &view->viewport)) return cand;
            }
            return VK_GUI_NONE32;
        }

        uint32_t idx = current - view->first;
        for(uint32_t k = 0; k < view->count; k++) {
            uint32_t step = k + 1u;
            uint32_t delta = direction >= 0 ? step : (view->count - step);
            uint32_t offset = (uint32_t)(((uint64_t)idx + delta) % view->count);
            uint32_t cand = view->first + offset;
            if(vk_gui_node_is_focusable(ctx, cand, &view->viewport)) return cand;
        }
        return VK_GUI_NONE32;
    }

    bool in_view = vk_gui_scene_node_in_view(ctx, view, current);
    uint32_t cap = vk_gui_node_capacity(ctx);
    if(direction >= 0) {
        if(in_view) {
            uint32_t cand = vk_gui_next_node_dfs(ctx, view, current);
            for(uint32_t step = 0; step < cap && cand != VK_GUI_NONE32; step++) {
                if(vk_gui_node_is_focusable(ctx, cand, &view->viewport)) return cand;
                cand = vk_gui_next_node_dfs(ctx, view, cand);
            }
        }
        uint32_t cand = vk_gui_next_node_dfs(ctx, view, VK_GUI_NONE32);
        for(uint32_t step = 0; step < cap && cand != VK_GUI_NONE32; step++) {
            if(vk_gui_node_is_focusable(ctx, cand, &view->viewport)) return cand;
            if(in_view && cand == current) break;
            cand = vk_gui_next_node_dfs(ctx, view, cand);
        }
        return VK_GUI_NONE32;
    }

    uint32_t last_before = VK_GUI_NONE32;
    uint32_t last_any = VK_GUI_NONE32;
    bool seen_current = false;
    uint32_t cand = vk_gui_next_node_dfs(ctx, view, VK_GUI_NONE32);
    for(uint32_t step = 0; step < cap && cand != VK_GUI_NONE32; step++) {
        if(cand == current) seen_current = true;
        if(vk_gui_node_is_focusable(ctx, cand, &view->viewport)) {
            if(in_view && !seen_current) last_before = cand;
            last_any = cand;
        }
        cand = vk_gui_next_node_dfs(ctx, view, cand);
    }
    return (in_view && last_before != VK_GUI_NONE32) ? last_before : last_any;
}
