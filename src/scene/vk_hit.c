#include "vk_scene_internal.h"

static uint32_t vk_gui_hit_next_dfs(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view,
                                    uint32_t cur)
{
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

bool vk_gui_visit_hits_with_options(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view,
                                    int32_t x, int32_t y, const vk_gui_hit_options_t *options,
                                    vk_gui_hit_visitor_t visit, void *user)
{
    if(ctx == NULL || !vk_gui_scene_view_valid(ctx, view) || visit == NULL) return false;
    if(view->count == 0) return true;
    bool has_mapper = options != NULL && options->map_point != NULL;
    if(!has_mapper && !vk_gui_rect_contains(&view->viewport, x, y)) return true;

    if(!vk_gui_node_is_dynamic(ctx, view->first)) {
        for(uint32_t i = 0; i < ctx->h->hit_count; i++) {
            const vk_gui_hit_t *hit = &ctx->hits[i];
            if(hit->node < view->first || hit->node - view->first >= view->count) continue;

            vk_gui_node_geometry_t geometry;
            if(!vk_gui_node_get_geometry_in(ctx, hit->node, &view->viewport, &geometry) ||
               !geometry.visible || geometry.hit_disabled ||
               !vk_gui_rect_contains(&geometry.clip, x, y)) continue;

            int32_t hx = x, hy = y;
            if(has_mapper && !options->map_point(ctx, hit->node, x, y, &hx, &hy, options->map_user))
                continue;

            /* Adaptive packages are validated to contain only full-node hits.
             * Order and identity stay in flash, including after reflow. */
            if(ctx->h->flags) {
                if(vk_gui_rect_contains(&geometry.bounds,hx,hy) &&
                   !visit(hit->node,hit->order,user)) return true;
                continue;
            }
            const vk_gui_node_t *node = &ctx->nodes[hit->node];
            int64_t left = (int64_t)geometry.bounds.x + hit->x - node->x;
            int64_t top = (int64_t)geometry.bounds.y + hit->y - node->y;
            int64_t right = left + hit->w;
            int64_t bottom = top + hit->h;
            if(geometry.width_overridden) {
                int64_t bounds_right = (int64_t)geometry.bounds.x + geometry.bounds.w;
                if(hit->x == node->x && hit->w == node->w) right = bounds_right;
                if(left < geometry.bounds.x) left = geometry.bounds.x;
                if(right > bounds_right) right = bounds_right;
            }
            if(geometry.height_overridden) {
                int64_t bounds_bottom = (int64_t)geometry.bounds.y + geometry.bounds.h;
                if(hit->y == node->y && hit->h == node->h) bottom = bounds_bottom;
                if(top < geometry.bounds.y) top = geometry.bounds.y;
                if(bottom > bounds_bottom) bottom = bounds_bottom;
            }
            if(hx >= left && hx < right && hy >= top && hy < bottom &&
               !visit(hit->node, hit->order, user)) {
                return true;
            }
        }
    }

    if(ctx->dyn_node_count > 0u && ctx->storage.dyn_nodes != NULL) {
        uint32_t ord = 0u;
        uint32_t cap = vk_gui_node_capacity(ctx);
        uint32_t cur = view->first;
        for(uint32_t step = 0; step < cap && cur != VK_GUI_NONE32; step++) {
            if(vk_gui_node_is_dynamic(ctx, cur)) {
                const vk_gui_node_t *dn = vk_gui_node_get(ctx, cur);
                if(dn != NULL && (dn->flags & VK_GUI_NODE_FLAG_HIT) != 0u) {
                    uint32_t order = ctx->h->hit_count + ord++;
                    vk_gui_node_geometry_t geometry;
                    if(vk_gui_node_get_geometry_in(ctx, cur, &view->viewport, &geometry) &&
                       geometry.visible && !geometry.hit_disabled &&
                       vk_gui_rect_contains(&geometry.clip, x, y)) {
                        int32_t hx = x, hy = y;
                        if((!has_mapper || options->map_point(ctx, cur, x, y, &hx, &hy, options->map_user)) &&
                           vk_gui_rect_contains(&geometry.bounds, hx, hy) &&
                           !visit(cur, order, user)) {
                            break;
                        }
                    }
                }
            }
            cur = vk_gui_hit_next_dfs(ctx, view, cur);
        }
    }
    return true;
}

bool vk_gui_visit_hits(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view, int32_t x, int32_t y,
                   vk_gui_hit_visitor_t visit, void *user)
{
    return vk_gui_visit_hits_with_options(ctx, view, x, y, NULL, visit, user);
}

typedef struct {
    vk_gui_hit_visitor_t visit;
    void *user;
    bool stopped;
} vk_gui_layer_hit_wrap_t;

static bool vk_gui_layer_hit_visitor(uint32_t node, uint32_t order, void *user)
{
    vk_gui_layer_hit_wrap_t *wrap = user;
    if(!wrap->visit(node, order, wrap->user)) {
        wrap->stopped = true;
        return false;
    }
    return true;
}

bool vk_gui_hit_layers_visit(const vk_gui_ctx_t *ctx, const vk_gui_layer_t *layers,
                             uint32_t layer_count, int32_t x, int32_t y,
                             const vk_gui_hit_options_t *options,
                             vk_gui_hit_visitor_t visit, void *user)
{
    if(ctx == NULL || ctx->h == NULL || (layer_count != 0 && layers == NULL) || visit == NULL)
        return false;
    for(uint32_t i = 0; i < layer_count; i++) {
        if(!vk_gui_scene_view_valid(ctx, &layers[i].view)) return false;
    }

    vk_gui_layer_hit_wrap_t wrap = {.visit = visit, .user = user, .stopped = false};
    for(uint32_t i = layer_count; i-- > 0; ) {
        if(!vk_gui_visit_hits_with_options(ctx, &layers[i].view, x, y, options,
                                           vk_gui_layer_hit_visitor, &wrap)) {
            return false;
        }
        if(wrap.stopped) return true;
        if(layers[i].modal) break;
    }
    return true;
}
