#include "vk_geom3d_internal.h"
#include "../scene/vk_scene_internal.h"
#if VK_ENABLE_FRAME_PLAN
#include "viewkiln/render/vk_frame.h"
#endif
#include <string.h>
#include "viewkiln/render/vk_paint.h"

#define VK_PAINT_BITSET_MAX (VK_PAINT_BITSET_WORDS * 64u)

static inline bool vk_paint_bit_get(const uint64_t *bits, uint32_t node)
{
    return (bits[node >> 6] & (1ULL << (node & 63u))) != 0ULL;
}

static inline void vk_paint_bit_set(uint64_t *bits, uint32_t node)
{
    bits[node >> 6] |= (1ULL << (node & 63u));
}

static void vk_component_paint_ensure_index(const vk_gui_ctx_t *ctx,
                                            vk_component_paint_t *paint)
{
    if(paint == NULL || ctx == NULL || ctx->h == NULL) return;
    if(paint->index_valid && paint->index_ctx == ctx) return;
    memset(paint->has_paint_bits, 0, sizeof(paint->has_paint_bits));
    memset(paint->has_patch_bits, 0, sizeof(paint->has_patch_bits));
    paint->active_count = 0u;
    paint->index_ctx = ctx;
    paint->index_valid = true;
    if(paint->entries == NULL || paint->capacity == 0u) return;

    uint32_t ncount = ctx->h->node_count;
    for(uint32_t i = 0u; i < paint->capacity; i++) {
        vk_component_paint_entry_t *entry = &paint->entries[i];
        uint32_t resolved = vk_gui_node_resolve(ctx, entry->target);
        entry->cached_node = resolved;
        if(resolved == VK_GUI_NONE32) continue;
        paint->active_count = i + 1u;
        if(resolved < VK_PAINT_BITSET_MAX) {
            vk_paint_bit_set(paint->has_paint_bits, resolved);
            vk_paint_bit_set(paint->has_patch_bits, resolved);
            if(entry->opacity < 255u && resolved < ncount) {
                uint32_t sub = ctx->nodes[resolved].subtree;
                uint32_t end = resolved + (sub > 0u ? sub : 1u);
                if(end > ncount) end = ncount;
                if(end > VK_PAINT_BITSET_MAX) end = VK_PAINT_BITSET_MAX;
                for(uint32_t k = resolved; k < end; k++) {
                    vk_paint_bit_set(paint->has_patch_bits, k);
                }
            }
        }
    }
}

static vk_component_paint_entry_t *vk_component_paint_find(const vk_gui_ctx_t *ctx,
                                                           const vk_component_paint_t *paint,
                                                           uint32_t node, bool create)
{
    if(paint == NULL || paint->entries == NULL) return NULL;
    if(!create && paint->index_valid && paint->index_ctx == ctx) {
        if(node < VK_PAINT_BITSET_MAX && !vk_paint_bit_get(paint->has_paint_bits, node)) {
            return NULL;
        }
        uint32_t lim = paint->active_count <= paint->capacity ? paint->active_count : paint->capacity;
        for(uint32_t i = 0u; i < lim; i++) {
            vk_component_paint_entry_t *entry = &paint->entries[i];
            if(entry->cached_node == node) return entry;
        }
        return NULL;
    }
    vk_component_paint_entry_t *free_entry = NULL;
    for(uint32_t i = 0; i < paint->capacity; i++) {
        vk_component_paint_entry_t *entry = &paint->entries[i];
        uint32_t resolved = vk_gui_node_resolve(ctx, entry->target);
        if(resolved == node) return entry;
        if(free_entry == NULL && (entry->target.session == NULL ||
           (entry->target.session == ctx && resolved == VK_GUI_NONE32))) free_entry = entry;
    }
    return create ? free_entry : NULL;
}

static bool vk_component_read_grad_asset(const vk_gui_ctx_t *ctx, uint32_t asset_idx,
                                         uint32_t *c0, uint32_t *c1, int32_t *angle)
{
    if(ctx == NULL || ctx->h == NULL || asset_idx >= ctx->h->asset_count) return false;
    if(ctx->assets[asset_idx].type != VK_GUI_ASSET_GRADIENT) return false;
    uint32_t sz = 0u;
    const uint8_t *p = vk_gui_asset_data(ctx, asset_idx, &sz);
    if(p == NULL || sz < 12u) return false;
    uint32_t w0 = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    uint32_t w1 = (uint32_t)p[4] | ((uint32_t)p[5] << 8) | ((uint32_t)p[6] << 16) | ((uint32_t)p[7] << 24);
    uint32_t w2 = (uint32_t)p[8] | ((uint32_t)p[9] << 8) | ((uint32_t)p[10] << 16) | ((uint32_t)p[11] << 24);
    if(c0) *c0 = w0;
    if(c1) *c1 = w1;
    if(angle) *angle = (int32_t)w2;
    return true;
}

static uint16_t vk_component_baked_radius(const vk_gui_ctx_t *ctx, const vk_gui_visual_t *visual)
{
    uint32_t asset = VK_GUI_NONE32;
    if(visual->type == VK_GUI_VIS_NINEPATCH) {
        asset = visual->bg_asset;
    } else if(visual->type == VK_GUI_VIS_GRADIENT && visual->bg_asset < ctx->h->asset_count) {
        uint32_t aux = ctx->assets[visual->bg_asset].aux_off;
        if(aux < ctx->h->asset_count && ctx->assets[aux].type == VK_GUI_ASSET_NINEPATCH)
            asset = aux;
    }
    if(asset >= ctx->h->asset_count && visual->border_asset < ctx->h->asset_count) {
        uint32_t ba = visual->border_asset;
        if(ctx->assets[ba].type == VK_GUI_ASSET_GRADIENT) ba = ctx->assets[ba].aux_off;
        if(ba < ctx->h->asset_count && ctx->assets[ba].type == VK_GUI_ASSET_NINEPATCH_RING)
            asset = ba;
    }
    if(asset >= ctx->h->asset_count) return 0;
    uint32_t radius = ctx->assets[asset].w;
    return (uint16_t)(radius > UINT16_MAX ? UINT16_MAX : radius);
}

static uint32_t vk_component_baked_colour(const vk_gui_ctx_t *ctx, uint32_t node,
                                          const vk_component_paint_entry_t *entry, unsigned which)
{
    unsigned bit = 1u << which;
    if(entry != NULL && (entry->color_mask & bit))
        return which == 0 ? entry->bg_color : which == 1 ? entry->border_color : entry->text_color;
    const vk_gui_node_t *n = vk_gui_node_get(ctx, node);
    if(n == NULL || n->visual >= ctx->h->visual_count) return 0;
    const vk_gui_visual_t *visual = &ctx->visuals[n->visual];
    return which == 0 ? visual->bg_color : which == 1 ? visual->border_color : visual->text_color;
}

static vk_backend_corners_t vk_component_corners(const vk_gui_ctx_t *ctx,
                                                 const vk_gui_visual_t *visual,
                                                 const vk_component_paint_entry_t *entry)
{
    uint16_t r = vk_component_baked_radius(ctx, visual);
    vk_backend_corners_t corners = {r, r, r, r};
    if(entry == NULL) return corners;
    if(entry->corner_mask & 1u) corners.top_left = entry->corners.top_left;
    if(entry->corner_mask & 2u) corners.top_right = entry->corners.top_right;
    if(entry->corner_mask & 4u) corners.bottom_right = entry->corners.bottom_right;
    if(entry->corner_mask & 8u) corners.bottom_left = entry->corners.bottom_left;
    return corners;
}

bool vk_component_property_get(const vk_gui_ctx_t *ctx, vk_gui_node_ref_t target,
                               const vk_component_paint_t *paint,
                               vk_component_property_t property, int32_t *value)
{
    uint32_t node = vk_gui_node_resolve(ctx, target);
    vk_gui_node_t n_layout;
    const vk_gui_node_t *n = vk_gui_node_layout(ctx, node, &n_layout);
    if(node == VK_GUI_NONE32 || n == NULL || value == NULL ||
       !vk_component_property_valid(property, 0))
        return false;
    if(!vk_component_property_uses_paint(property)) {
        vk_gui_node_properties_t props;
        if(!vk_gui_node_get_properties(ctx, node, &props)) return false;
        if(property == VK_COMPONENT_OFFSET_X) *value = props.offset_x;
        else if(property == VK_COMPONENT_OFFSET_Y) *value = props.offset_y;
        else if(property == VK_COMPONENT_HEIGHT) *value = props.height_enabled ? props.height : (int32_t)n->h;
        else if(property == VK_COMPONENT_HIDDEN) *value = props.hidden ? 1 : 0;
        else *value = props.width_enabled ? props.width : (int32_t)n->w;
        return true;
    }

    const vk_component_paint_entry_t zero = {
        .opacity = 255u, .scale_x = 1000, .scale_y = 1000, .rotate = 0
    };
    const vk_component_paint_entry_t *entry = vk_component_paint_find(ctx, paint, node, false);
    if(entry == NULL) entry = &zero;
    if(property <= VK_COMPONENT_RADIUS_BOTTOM_LEFT) {
        uint32_t index = n->visual;
        vk_backend_corners_t r = index < ctx->h->visual_count ?
            vk_component_corners(ctx, &ctx->visuals[index], entry) : entry->corners;
        const uint16_t radii[] = {r.top_left, r.top_right, r.bottom_right, r.bottom_left};
        *value = radii[property - VK_COMPONENT_RADIUS_TOP_LEFT];
        return true;
    }
    switch(property) {
        case VK_COMPONENT_SHADOW_X: *value = entry->shadow_x; break;
        case VK_COMPONENT_SHADOW_Y: *value = entry->shadow_y; break;
        case VK_COMPONENT_SHADOW_SPREAD: *value = entry->shadow_spread; break;
        case VK_COMPONENT_SHADOW_SOFTNESS: *value = entry->shadow_softness; break;
        case VK_COMPONENT_SHADOW_OPACITY: *value = entry->shadow_opacity; break;
        case VK_COMPONENT_BACKDROP_BLUR: *value = entry->blur_radius; break;
        case VK_COMPONENT_SHADOW_RED: *value = (entry->shadow_rgba >> 24) & 255u; break;
        case VK_COMPONENT_SHADOW_GREEN: *value = (entry->shadow_rgba >> 16) & 255u; break;
        case VK_COMPONENT_SHADOW_BLUE: *value = (entry->shadow_rgba >> 8) & 255u; break;
        case VK_COMPONENT_OPACITY: *value = entry->opacity; break;
        case VK_COMPONENT_SCALE_X: *value = entry->scale_x; break;
        case VK_COMPONENT_SCALE_Y: *value = entry->scale_y; break;
        case VK_COMPONENT_ROTATE_X: *value = entry->rotate_x; break;
        case VK_COMPONENT_ROTATE_Y: *value = entry->rotate_y; break;
        case VK_COMPONENT_ROTATE: *value = entry->rotate; break;
        case VK_COMPONENT_BG_COLOR:
        case VK_COMPONENT_BORDER_COLOR:
        case VK_COMPONENT_TEXT_COLOR:
            *value = (int32_t)vk_component_baked_colour(ctx, node, entry,
                         (unsigned)(property - VK_COMPONENT_BG_COLOR));
            break;
        case VK_COMPONENT_BG_COLOR_2:
            if(entry->color_mask & 8u) {
                *value = (int32_t)entry->bg_color_2;
            } else {
                uint32_t c1 = 0u;
                if(n->visual < ctx->h->visual_count &&
                   ctx->visuals[n->visual].type == VK_GUI_VIS_GRADIENT &&
                   vk_component_read_grad_asset(ctx, ctx->visuals[n->visual].bg_asset, NULL, &c1, NULL)) {
                    *value = (int32_t)c1;
                } else {
                    *value = (int32_t)vk_component_baked_colour(ctx, node, entry, 0u);
                }
            }
            break;
        case VK_COMPONENT_GRAD_ANGLE:
            if(entry->color_mask & 16u) {
                *value = entry->grad_angle;
            } else {
                int32_t ang = 900;
                if(n->visual < ctx->h->visual_count &&
                   ctx->visuals[n->visual].type == VK_GUI_VIS_GRADIENT) {
                    (void)vk_component_read_grad_asset(ctx, ctx->visuals[n->visual].bg_asset, NULL, NULL, &ang);
                }
                *value = ang;
            }
            break;
        case VK_COMPONENT_BORDER_COLOR_2:
            if(entry->color_mask & 32u) {
                *value = (int32_t)entry->border_color_2;
            } else {
                uint32_t c1 = 0u;
                if(n->visual < ctx->h->visual_count &&
                   vk_component_read_grad_asset(ctx, ctx->visuals[n->visual].border_asset, NULL, &c1, NULL)) {
                    *value = (int32_t)c1;
                } else {
                    *value = (int32_t)vk_component_baked_colour(ctx, node, entry, 1u);
                }
            }
            break;
        case VK_COMPONENT_BORDER_GRAD_ANGLE:
            if(entry->color_mask & 64u) {
                *value = entry->border_grad_angle;
            } else {
                int32_t ang = 900;
                if(n->visual < ctx->h->visual_count) {
                    (void)vk_component_read_grad_asset(ctx, ctx->visuals[n->visual].border_asset, NULL, NULL, &ang);
                }
                *value = ang;
            }
            break;
        case VK_COMPONENT_ARC_START: *value = entry->arc_start; break;
        case VK_COMPONENT_ARC_SWEEP: *value = entry->arc_sweep; break;
        case VK_COMPONENT_ARC_WIDTH: *value = entry->arc_width; break;
        default: return false;
    }
    return true;
}

static vk_component_paint_entry_t *vk_component_paint_prepare(vk_gui_ctx_t *ctx,
                                                              vk_gui_node_ref_t target,
                                                              vk_component_paint_t *paint,
                                                              uint32_t node)
{
    vk_component_paint_entry_t *entry = vk_component_paint_find(ctx, paint, node, true);
    if(entry != NULL && vk_gui_node_resolve(ctx, entry->target) != node) {
        *entry = (vk_component_paint_entry_t){
            .target = target, .shadow_rgba = 0x000000ffu, .opacity = 255u,
            .scale_x = 1000, .scale_y = 1000, .rotate = 0, .cached_node = node
        };
        paint->index_valid = false;
    }
    return entry;
}

static bool vk_component_entry_transformed(const vk_component_paint_entry_t *entry)
{
    return entry != NULL && (entry->scale_x != 1000 || entry->scale_y != 1000 || entry->rotate != 0);
}

static void vk_component_rect_union(vk_gui_rect_t *acc, const vk_gui_rect_t *r)
{
    if(r->w <= 0 || r->h <= 0) return;
    if(acc->w <= 0 || acc->h <= 0) { *acc = *r; return; }
    int64_t x0 = acc->x < r->x ? acc->x : r->x;
    int64_t y0 = acc->y < r->y ? acc->y : r->y;
    int64_t x1a = (int64_t)acc->x + acc->w, x1b = (int64_t)r->x + r->w;
    int64_t y1a = (int64_t)acc->y + acc->h, y1b = (int64_t)r->y + r->h;
    int64_t x1 = x1a > x1b ? x1a : x1b;
    int64_t y1 = y1a > y1b ? y1a : y1b;
    acc->x = (int32_t)x0;
    acc->y = (int32_t)y0;
    acc->w = (int32_t)(x1 - x0);
    acc->h = (int32_t)(y1 - y0);
}

static bool vk_component_shadow_rect(const vk_gui_rect_t *bounds,
                                     const vk_component_paint_entry_t *entry,
                                     vk_gui_rect_t *out)
{
    if(entry == NULL || entry->shadow_opacity == 0) return false;
    int64_t bw = (int64_t)bounds->w + (int64_t)entry->shadow_spread * 2;
    int64_t bh = (int64_t)bounds->h + (int64_t)entry->shadow_spread * 2;
    if(bw <= 0 || bh <= 0) return false;
    int64_t pad = (int64_t)entry->shadow_spread + (int64_t)entry->shadow_softness;
    int64_t x = (int64_t)bounds->x + entry->shadow_x - pad;
    int64_t y = (int64_t)bounds->y + entry->shadow_y - pad;
    int64_t w = (int64_t)bounds->w + pad * 2;
    int64_t h = (int64_t)bounds->h + pad * 2;
    if(w <= 0 || h <= 0 || x < INT32_MIN / 2 || y < INT32_MIN / 2 ||
       w > INT32_MAX / 2 || h > INT32_MAX / 2)
        return false;
    *out = (vk_gui_rect_t){(int32_t)x, (int32_t)y, (int32_t)w, (int32_t)h};
    return true;
}

static void vk_component_subtree_bounds_accum(const vk_gui_ctx_t *ctx, uint32_t node,
                                              const vk_gui_rect_t *viewport,
                                              const vk_component_paint_t *paint,
                                              vk_gui_rect_t *acc)
{
    vk_gui_node_geometry_t geo;
    if(!vk_gui_node_get_geometry_in(ctx, node, viewport, &geo) || !geo.visible) return;
    vk_gui_scene_expand_text_bounds(ctx, node, &geo.bounds);
    vk_component_rect_union(acc, &geo.bounds);
    const vk_component_paint_entry_t *e = vk_component_paint_find(ctx, paint, node, false);
    vk_gui_rect_t srect;
    if(vk_component_shadow_rect(&geo.bounds, e, &srect)) vk_component_rect_union(acc, &srect);
}

static bool vk_component_subtree_bounds(const vk_gui_ctx_t *ctx, uint32_t root,
                                        const vk_component_paint_t *paint,
                                        vk_gui_rect_t *out)
{
    const vk_gui_node_t *rn = vk_gui_node_get(ctx, root);
    if(rn == NULL || out == NULL) return false;
    const vk_gui_rect_t viewport = {0, 0, (int32_t)vk_gui_width(ctx), (int32_t)vk_gui_height(ctx)};
    vk_gui_rect_t acc = {0};

    if(!vk_gui_node_is_dynamic(ctx, root)) {
        uint32_t end = root + rn->subtree;
        if(end > ctx->h->node_count) end = ctx->h->node_count;
        for(uint32_t i = root; i < end; i++)
            vk_component_subtree_bounds_accum(ctx, i, &viewport, paint, &acc);
    }
    else {
        vk_component_subtree_bounds_accum(ctx, root, &viewport, paint, &acc);
    }

    if(ctx->dyn_node_count > 0 && ctx->storage.dyn_nodes != NULL) {
        for(uint32_t s = 0; s < ctx->storage.dyn_node_capacity; s++) {
            if(!ctx->storage.dyn_nodes[s].used) continue;
            uint32_t d_idx = ctx->h->node_count + s;
            if(d_idx != root && vk_gui_node_is_descendant(ctx, root, d_idx))
                vk_component_subtree_bounds_accum(ctx, d_idx, &viewport, paint, &acc);
        }
    }

    *out = acc;
    return acc.w > 0 && acc.h > 0;
}

static void vk_component_repaint_shadow(vk_gui_ctx_t *ctx, uint32_t node,
                                        const vk_component_paint_entry_t *entry)
{
    if(entry == NULL || entry->shadow_opacity == 0) return;
    const vk_gui_rect_t viewport = {0, 0, (int32_t)vk_gui_width(ctx), (int32_t)vk_gui_height(ctx)};
    vk_gui_node_geometry_t geometry;
    if(!vk_gui_node_get_geometry_in(ctx, node, &viewport, &geometry)) return;
    vk_gui_rect_t expanded;
    if(!vk_component_shadow_rect(&geometry.bounds, entry, &expanded)) {
        vk_gui_repaint_all(ctx);
        return;
    }
    vk_gui_repaint_add(ctx, &expanded);
}

static void vk_component_repaint_transform(vk_gui_ctx_t *ctx, uint32_t node,
                                           const vk_component_paint_t *paint,
                                           const vk_component_paint_entry_t *entry,
                                           bool include_source)
{
    if(!vk_component_entry_transformed(entry)) return;
    const vk_gui_rect_t viewport = {0, 0, (int32_t)vk_gui_width(ctx), (int32_t)vk_gui_height(ctx)};
    vk_gui_node_geometry_t node_geo;
    vk_gui_rect_t src_box;
    if(!vk_gui_node_get_geometry_in(ctx, node, &viewport, &node_geo) ||
       !vk_component_subtree_bounds(ctx, node, paint, &src_box))
        return;

    /* At the identity boundary the untransformed subtree can extend
     * beyond its layout box (including shadows of descendants). */
    if(include_source) vk_gui_repaint_add(ctx, &src_box);
    if(entry->scale_x <= 0 || entry->scale_y <= 0) {
        vk_gui_repaint_add(ctx, &src_box);
        return;
    }
    vk_backend_rect_t dst;
    if(vk_backend_transform_bounds(
           (vk_backend_rect_t){src_box.x, src_box.y, src_box.w, src_box.h},
           node_geo.bounds.x * 2 + node_geo.bounds.w,
           node_geo.bounds.y * 2 + node_geo.bounds.h,
           entry->scale_x, entry->scale_y, entry->rotate, &dst)) {
        const vk_gui_rect_t r = {dst.x, dst.y, dst.w, dst.h};
        vk_gui_repaint_add(ctx, &r);
    } else {
        vk_gui_repaint_all(ctx);
    }
}

void vk_component_repaint_subtree_effects(vk_gui_ctx_t *ctx, uint32_t root, const void *user)
{
    const vk_component_paint_t *paint = user;
    if(paint == NULL || paint->entries == NULL) return;
    if(vk_gui_repaint_is_full(ctx)) return;
    if(vk_gui_node_get(ctx, root) == NULL) return;
    for(uint32_t i = 0; i < paint->capacity; i++) {
        const vk_component_paint_entry_t *entry = &paint->entries[i];
        uint32_t target = vk_gui_node_resolve(ctx, entry->target);
        if(target == VK_GUI_NONE32) continue;
        bool self_or_desc = (target == root) || vk_gui_node_is_descendant(ctx, root, target);
        bool is_ancestor = !self_or_desc && vk_gui_node_is_descendant(ctx, target, root);
        if(!self_or_desc && !is_ancestor) continue;
        if(self_or_desc && entry->shadow_opacity != 0 && !vk_gui_node_is_hidden(ctx, target))
            vk_component_repaint_shadow(ctx, target, entry);
        vk_component_repaint_transform(ctx, target, paint, entry, false);
    }
}

static bool vk_same_baked_phase(vk_gui_ctx_t *ctx, const vk_gui_node_t *n,
                                int32_t before, int32_t after)
{
    if(n->visual >= ctx->h->visual_count) return false;
    const vk_gui_visual_t *v = ctx->visuals + n->visual;
    if(v->type != VK_GUI_VIS_GEOM3D) return false;
    uint32_t size;
    const uint8_t *data = vk_gui_asset_data(ctx, v->bg_asset, &size);
    vk_geom_view_t view;
    if(!vk_geom_view(data, size, &view) || (!view.phase_offsets && !view.grid)) return false;
    uint16_t count = view.header->phase_count;
    return vk_geom_phase(vk_geom_turn(before), count) == vk_geom_phase(vk_geom_turn(after), count);
}

/* Labels may extend beyond the geometry node. Invalidate both poses so a
 * band-based target also erases the previous position outside the canvas. */
static void vk_repaint_anchors(vk_gui_ctx_t *ctx, uint32_t node,
                               const vk_component_paint_entry_t *entry)
{
    if(node >= ctx->h->node_count) return;
    const vk_gui_node_t *n = ctx->nodes + node;
    if(n->visual >= ctx->h->visual_count || n->subtree == 1) return;
    const vk_gui_visual_t *visual = ctx->visuals + n->visual;
    if(visual->type != VK_GUI_VIS_GEOM3D) return;
    uint32_t bytes;
    const uint8_t *data = vk_gui_asset_data(ctx, visual->bg_asset, &bytes);
    vk_geom_view_t geom;
    if(!vk_geom_view(data, bytes, &geom) || !geom.header->anchor_count) return;
    vk_gui_rect_t viewport = {0,0,(int32_t)vk_gui_width(ctx),(int32_t)vk_gui_height(ctx)};
    vk_gui_node_geometry_t box;
    if(!vk_gui_node_get_geometry_in(ctx, node, &viewport, &box)) return;
    vk_gui_node_patch_t patch = {.rotate_x = (int16_t)(entry->rotate_x % 3600),
                                 .rotate_y = (int16_t)(entry->rotate_y % 3600)};
    vk_projector_t projector;
    vk_geom_projector(&projector, &geom, node, n->subtree, &box.bounds, &patch);
    for(uint32_t i = 0; i < geom.header->anchor_count; ++i) {
        uint32_t child = node + geom.anchors[i].node_delta;
        if(vk_gui_node_get_geometry_in(ctx, child, &viewport, &box) &&
           vk_geom_anchor(&projector, child, &box.bounds)) {
            int32_t r = projector.blur;
            box.bounds.x -= r;
            box.bounds.y -= r;
            box.bounds.w += 2*r;
            box.bounds.h += 2*r;
            vk_gui_repaint_add(ctx, &box.bounds);
        }
    }
}

bool vk_component_property_set(vk_gui_ctx_t *ctx, vk_gui_node_ref_t target,
                               vk_component_paint_t *paint,
                               vk_component_property_t property, int32_t value)
{
    uint32_t node = vk_gui_node_resolve(ctx, target);
    vk_gui_node_t n_layout;
    const vk_gui_node_t *n = vk_gui_node_layout(ctx, node, &n_layout);
    if(node == VK_GUI_NONE32 || n == NULL || !vk_component_property_valid(property, value))
        return false;
    if(!vk_component_property_uses_paint(property)) {
        vk_gui_node_properties_t props;
        if(!vk_gui_node_get_properties(ctx, node, &props)) return false;
        vk_gui_node_properties_t next = props;
        if(property == VK_COMPONENT_OFFSET_X) next.offset_x = (int16_t)value;
        else if(property == VK_COMPONENT_OFFSET_Y) next.offset_y = (int16_t)value;
        else if(property == VK_COMPONENT_HEIGHT) {
            next.height_enabled = value != (int32_t)n->h;
            next.height = value;
        }
        else if(property == VK_COMPONENT_HIDDEN) {
            next.hidden = (value != 0);
        }
        else {
            next.width_enabled = value != (int32_t)n->w;
            next.width = value;
        }
        bool changed = next.offset_x != props.offset_x || next.offset_y != props.offset_y ||
                       next.hidden != props.hidden ||
                       next.width_enabled != props.width_enabled ||
                       (next.width_enabled && next.width != props.width) ||
                       next.height_enabled != props.height_enabled ||
                       (next.height_enabled && next.height != props.height);
        bool is_hidden = (property != VK_COMPONENT_HIDDEN) && vk_gui_node_is_hidden(ctx, node);
        bool height_changed = (next.height_enabled != props.height_enabled) ||
                              (next.height_enabled && next.height != props.height);
        /* Height can be initialized before an ancestor becomes visible.
         * Keep geometry current even when there is no paint damage yet. */
        bool reflow = next.hidden != props.hidden || height_changed;
        uint32_t root = reflow ? vk_gui_reflow_root(ctx, node) : VK_GUI_NONE32;
        /* Siblings moved by layout can cast shadows or draw outside their boxes. */
        uint32_t effects = root == VK_GUI_NONE32 ? node : root;
        if(changed && !is_hidden) vk_component_repaint_subtree_effects(ctx, effects, paint);
        if(!vk_gui_node_set_properties(ctx, node, &next)) return false;
        if(root != VK_GUI_NONE32) vk_gui_reflow_from(ctx, root);
        if(changed && !is_hidden) {
            vk_component_repaint_subtree_effects(ctx, effects, paint);
        }
        return true;
    }

    int32_t before;
    if(!vk_component_property_get(ctx, target, paint, property, &before)) return false;
    if(paint == NULL || paint->entries == NULL) return false;
    bool corner = property <= VK_COMPONENT_RADIUS_BOTTOM_LEFT;
    if(!corner && before == value) return true;
    vk_component_paint_entry_t *entry = vk_component_paint_prepare(ctx, target, paint, node);
    if(entry == NULL) return false;
    vk_component_paint_entry_t previous = *entry;
    if(corner) {
        uint8_t mask = (uint8_t)(1u << (property - VK_COMPONENT_RADIUS_TOP_LEFT));
        if((entry->corner_mask & mask) && before == value) return true;
        entry->corner_mask |= mask;
    }
    switch(property) {
        case VK_COMPONENT_RADIUS_TOP_LEFT: entry->corners.top_left = (uint16_t)value; break;
        case VK_COMPONENT_RADIUS_TOP_RIGHT: entry->corners.top_right = (uint16_t)value; break;
        case VK_COMPONENT_RADIUS_BOTTOM_RIGHT: entry->corners.bottom_right = (uint16_t)value; break;
        case VK_COMPONENT_RADIUS_BOTTOM_LEFT: entry->corners.bottom_left = (uint16_t)value; break;
        case VK_COMPONENT_SHADOW_X: entry->shadow_x = (int16_t)value; break;
        case VK_COMPONENT_SHADOW_Y: entry->shadow_y = (int16_t)value; break;
        case VK_COMPONENT_SHADOW_SPREAD: entry->shadow_spread = (int16_t)value; break;
        case VK_COMPONENT_SHADOW_SOFTNESS: entry->shadow_softness = (uint16_t)value; break;
        case VK_COMPONENT_SHADOW_OPACITY: entry->shadow_opacity = (uint8_t)value; break;
        case VK_COMPONENT_BACKDROP_BLUR: entry->blur_radius = (uint16_t)value; break;
        case VK_COMPONENT_OPACITY: entry->opacity = (uint8_t)value; break;
        case VK_COMPONENT_SCALE_X: entry->scale_x = (int16_t)value; break;
        case VK_COMPONENT_SCALE_Y: entry->scale_y = (int16_t)value; break;
        case VK_COMPONENT_ROTATE_X: entry->rotate_x = value; break;
        case VK_COMPONENT_ROTATE_Y: entry->rotate_y = value; break;
        case VK_COMPONENT_ROTATE: entry->rotate = value; break;
        case VK_COMPONENT_BG_COLOR:
            entry->bg_color = (uint32_t)value; entry->color_mask |= 1u; break;
        case VK_COMPONENT_BORDER_COLOR:
            entry->border_color = (uint32_t)value; entry->color_mask |= 2u; break;
        case VK_COMPONENT_TEXT_COLOR:
            entry->text_color = (uint32_t)value; entry->color_mask |= 4u; break;
        case VK_COMPONENT_BG_COLOR_2:
            entry->bg_color_2 = (uint32_t)value; entry->color_mask |= 8u; break;
        case VK_COMPONENT_GRAD_ANGLE:
            entry->grad_angle = value; entry->color_mask |= 16u; break;
        case VK_COMPONENT_BORDER_COLOR_2:
            entry->border_color_2 = (uint32_t)value; entry->color_mask |= 32u; break;
        case VK_COMPONENT_BORDER_GRAD_ANGLE:
            entry->border_grad_angle = value; entry->color_mask |= 64u; break;
        case VK_COMPONENT_ARC_START: entry->arc_start = (int16_t)value; break;
        case VK_COMPONENT_ARC_SWEEP: entry->arc_sweep = (int16_t)value; break;
        case VK_COMPONENT_ARC_WIDTH: entry->arc_width = (uint16_t)value; break;
        case VK_COMPONENT_SHADOW_RED: case VK_COMPONENT_SHADOW_GREEN: case VK_COMPONENT_SHADOW_BLUE: {
            unsigned shift = 24u - 8u * (unsigned)(property - VK_COMPONENT_SHADOW_RED);
            entry->shadow_rgba = (entry->shadow_rgba & ~(255u << shift)) | ((uint32_t)value << shift);
            break;
        }
        default: return false;
    }
    if(property == VK_COMPONENT_OPACITY &&
       (previous.opacity == 255u) != (entry->opacity == 255u)) {
        paint->index_valid = false;
    }
    /* Keep the exact property for reads, reversal and retargeting. Never clear
     * damage already queued by another track. Continuous geometry still paints. */
    if(property == VK_COMPONENT_ROTATE_Y && vk_same_baked_phase(ctx, n, before, value))
        return true;
    if((before != value || corner) && !vk_gui_node_is_hidden(ctx, node)) {
        ctx->dirty = true;
        vk_gui_repaint_node(ctx, node);
        if(property == VK_COMPONENT_ROTATE_X || property == VK_COMPONENT_ROTATE_Y) {
            vk_repaint_anchors(ctx, node, &previous);
            vk_repaint_anchors(ctx, node, entry);
        }
        else if(property == VK_COMPONENT_OPACITY) {
            vk_component_repaint_subtree_effects(ctx, node, paint);
        }
        else if(property >= VK_COMPONENT_SCALE_X && property <= VK_COMPONENT_ROTATE) {
            bool cross = vk_component_entry_transformed(&previous) != vk_component_entry_transformed(entry);
            vk_component_repaint_transform(ctx, node, paint, &previous, cross);
            vk_component_repaint_transform(ctx, node, paint, entry, cross);
        }
        else {
            vk_component_repaint_shadow(ctx, node, &previous);
            vk_component_repaint_shadow(ctx, node, entry);
            vk_component_repaint_transform(ctx, node, paint, entry, false);
        }
    }
    return true;
}

bool vk_component_set_shadow_color(vk_gui_ctx_t *ctx, vk_gui_node_ref_t target,
                               vk_component_paint_t *paint, uint32_t rgba)
{
    uint32_t node = vk_gui_node_resolve(ctx, target);
    if(node == VK_GUI_NONE32) return false;
    vk_component_paint_entry_t *entry = vk_component_paint_prepare(ctx, target, paint, node);
    if(entry == NULL) return false;
    if(entry->shadow_rgba != rgba) {
        entry->shadow_rgba = rgba;
        ctx->dirty = true;
        vk_gui_repaint_node(ctx, node);
        vk_component_repaint_shadow(ctx, node, entry);
    }
    return true;
}

static vk_backend_rect_t vk_component_paint_rect(vk_gui_rect_t r)
{
    return (vk_backend_rect_t){r.x, r.y, r.w, r.h};
}

/* Pure-integer antialiased circular arc / ring rasterizer (zero malloc, zero float, cross-backend). */
static uint32_t vk_arc_isqrt_u64(uint64_t n)
{
    uint64_t x = n;
    uint64_t r = 0u;
    uint64_t bit = (uint64_t)1u << 62;
    while(bit > x) bit >>= 2;
    while(bit != 0u) {
        if(x >= r + bit) {
            x -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return (uint32_t)r;
}

/* sin(deg) * 1024 for deg = 0, 2.5, 5, ..., 90 (37 entries, 2.5 deg step); stored in Flash. */
static const int16_t vk_arc_qsin_lut[37] = {
       0,   45,   89,  134,  178,  222,  265,  308,  350,  392,
     433,  473,  512,  550,  587,  623,  658,  692,  724,  755,
     785,  813,  839,  864,  887,  908,  928,  946,  962,  976,
     988,  998, 1006, 1013, 1018, 1021, 1024
};

static int32_t vk_arc_sin_q10(int32_t deg10)
{
    int32_t a = deg10 % 3600;
    if(a < 0) a += 3600;
    int32_t sign = 1;
    if(a >= 1800) { a -= 1800; sign = -1; }
    if(a > 900) a = 1800 - a;
    int32_t idx = a / 25;
    int32_t rem = a - idx * 25;
    int32_t v = (int32_t)vk_arc_qsin_lut[idx];
    if(idx < 36 && rem > 0) {
        v += ((int32_t)vk_arc_qsin_lut[idx + 1] - v) * rem / 25;
    }
    return sign * v;
}

static int32_t vk_arc_cos_q10(int32_t deg10)
{
    return vk_arc_sin_q10(deg10 + 900);
}

static uint8_t vk_arc_edge_alpha(int32_t signed_dist_q3)
{
    if(signed_dist_q3 >= 4) return 255u;
    if(signed_dist_q3 <= -4) return 0u;
    return (uint8_t)(((signed_dist_q3 + 4) * 255) / 8);
}

static uint32_t vk_arc_isqrt_u32(uint32_t n)
{
    uint32_t res = 0u;
    uint32_t bit = 1u << 30;
    while(bit > n) bit >>= 2;
    while(bit != 0u) {
        if(n >= res + bit) {
            n -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return res;
}

static void vk_arc_draw_span(const vk_draw_target_t *target,
                             int32_t py, int32_t sx0, int32_t sx1,
                             int32_t cx_q3, int32_t dy, int64_t dy2,
                             int32_t r_out_q3, int32_t r_in_q3,
                             int64_t r_out_hi2, int64_t r_out_lo2,
                             int64_t r_in_lo2, int64_t r_in_hi2,
                             bool full_ring, bool wide_arc,
                             int32_t s_cos, int32_t s_sin,
                             int32_t e_cos, int32_t e_sin,
                             bool row_cap0, bool row_cap1,
                             int32_t cap0_x, int64_t c0dy2,
                             int32_t cap1_x, int64_t c1dy2,
                             int32_t r_cap_q3, int32_t cap_r_hi, int64_t cap_r_hi2,
                             uint32_t rgba, uint8_t opa)
{
    uint8_t strip[64];
    int64_t c_start_y = (int64_t)s_cos * (int64_t)dy;
    int64_t c_end_y = (int64_t)e_cos * (int64_t)dy;

    for(int32_t bx = sx0; bx < sx1; bx += 64) {
        int32_t cw = (sx1 - bx) < 64 ? (sx1 - bx) : 64;
        int32_t first_nz = -1;
        int32_t last_nz = -1;
        int32_t px_q3 = bx * 8 + 4;
        for(int32_t i = 0; i < cw; i++, px_q3 += 8) {
            int32_t dx = px_q3 - cx_q3;
            int64_t dist2 = (int64_t)dx * (int64_t)dx + dy2;
            uint8_t a = 0u;
            if(dist2 <= r_out_hi2 && (r_in_q3 == 0 || dist2 >= r_in_lo2)) {
                bool in_ang = full_ring;
                if(!in_ang) {
                    int64_t cs = c_start_y - (int64_t)s_sin * (int64_t)dx;
                    int64_t ce = c_end_y - (int64_t)e_sin * (int64_t)dx;
                    in_ang = wide_arc ? (cs >= 0 || ce <= 0) : (cs >= 0 && ce <= 0);
                }
                if(in_ang) {
                    if(dist2 <= r_out_lo2 && (r_in_q3 == 0 || dist2 >= r_in_hi2)) {
                        a = 255u;
                    } else {
                        uint32_t dist = (dist2 <= (int64_t)UINT32_MAX)
                                            ? vk_arc_isqrt_u32((uint32_t)dist2)
                                            : vk_arc_isqrt_u64((uint64_t)dist2);
                        uint8_t ra = vk_arc_edge_alpha(r_out_q3 - (int32_t)dist);
                        if(r_in_q3 > 0) {
                            uint8_t ia = vk_arc_edge_alpha((int32_t)dist - r_in_q3);
                            if(ia < ra) ra = ia;
                        }
                        a = ra;
                    }
                }
            }
            if(row_cap0 && a < 255u) {
                int32_t c0dx = px_q3 - cap0_x;
                if(c0dx >= -cap_r_hi && c0dx <= cap_r_hi) {
                    int64_t d0_2 = (int64_t)c0dx * (int64_t)c0dx + c0dy2;
                    if(d0_2 <= cap_r_hi2) {
                        uint32_t d0 = (d0_2 <= (int64_t)UINT32_MAX)
                                          ? vk_arc_isqrt_u32((uint32_t)d0_2)
                                          : vk_arc_isqrt_u64((uint64_t)d0_2);
                        uint8_t ca0 = vk_arc_edge_alpha(r_cap_q3 - (int32_t)d0);
                        if(ca0 > a) a = ca0;
                    }
                }
            }
            if(row_cap1 && a < 255u) {
                int32_t c1dx = px_q3 - cap1_x;
                if(c1dx >= -cap_r_hi && c1dx <= cap_r_hi) {
                    int64_t d1_2 = (int64_t)c1dx * (int64_t)c1dx + c1dy2;
                    if(d1_2 <= cap_r_hi2) {
                        uint32_t d1 = (d1_2 <= (int64_t)UINT32_MAX)
                                          ? vk_arc_isqrt_u32((uint32_t)d1_2)
                                          : vk_arc_isqrt_u64((uint64_t)d1_2);
                        uint8_t ca1 = vk_arc_edge_alpha(r_cap_q3 - (int32_t)d1);
                        if(ca1 > a) a = ca1;
                    }
                }
            }
            strip[i] = a;
            if(a != 0u) {
                if(first_nz < 0) first_nz = i;
                last_nz = i;
            }
        }
        if(first_nz >= 0) {
            vk_draw_blit_a8(target, bx + first_nz, py, strip + first_nz,
                            last_nz - first_nz + 1, 1, cw, rgba, opa);
        }
    }
}

static void vk_component_draw_arc_to(const vk_draw_target_t *target,
                                     const vk_gui_node_geometry_t *geometry,
                                     const vk_gui_visual_t *visual,
                                     const vk_component_paint_entry_t *style)
{
    if(target == NULL || geometry == NULL || visual == NULL || style == NULL) return;
    if((visual->flags & VK_GUI_VIS_FLAG_NO_BG) != 0u || visual->opa == 0u) return;
    int32_t bw = geometry->bounds.w;
    int32_t bh = geometry->bounds.h;
    if(bw <= 0 || bh <= 0) return;

    int32_t x0 = geometry->bounds.x > geometry->clip.x ? geometry->bounds.x : geometry->clip.x;
    int32_t y0 = geometry->bounds.y > geometry->clip.y ? geometry->bounds.y : geometry->clip.y;
    int32_t x1 = (geometry->bounds.x + bw) < (geometry->clip.x + geometry->clip.w)
                     ? (geometry->bounds.x + bw) : (geometry->clip.x + geometry->clip.w);
    int32_t y1 = (geometry->bounds.y + bh) < (geometry->clip.y + geometry->clip.h)
                     ? (geometry->bounds.y + bh) : (geometry->clip.y + geometry->clip.h);
    if(x1 <= x0 || y1 <= y0) return;

    int32_t cx_q3 = geometry->bounds.x * 8 + bw * 4;
    int32_t cy_q3 = geometry->bounds.y * 8 + bh * 4;
    int32_t r_out_q3 = (bw < bh ? bw : bh) * 4 - 4;
    if(r_out_q3 <= 0) return;

    int32_t stroke_q3 = (int32_t)style->arc_width * 8;
    int32_t r_in_q3 = (stroke_q3 > 0 && stroke_q3 < r_out_q3) ? (r_out_q3 - stroke_q3) : 0;

    int32_t start = style->arc_start % 3600;
    if(start < 0) start += 3600;
    int32_t sweep = style->arc_sweep;
    bool full_ring = (sweep >= 3600 || sweep <= -3600);
    if(!full_ring && sweep < 0) {
        start = (start + sweep) % 3600;
        if(start < 0) start += 3600;
        sweep = -sweep;
    }

    bool wide_arc = (sweep > 1800);
    bool has_caps = (!full_ring && stroke_q3 > 0 && r_in_q3 > 0);
    int32_t r_mid_q3 = (r_out_q3 + r_in_q3) / 2;
    int32_t r_cap_q3 = (r_out_q3 - r_in_q3) / 2;
    int32_t end_ang = (start + sweep) % 3600;
    int32_t s_cos = vk_arc_cos_q10(start);
    int32_t s_sin = vk_arc_sin_q10(start);
    int32_t e_cos = vk_arc_cos_q10(end_ang);
    int32_t e_sin = vk_arc_sin_q10(end_ang);
    int32_t cap0_x = cx_q3 + (r_mid_q3 * s_cos) / 1024;
    int32_t cap0_y = cy_q3 + (r_mid_q3 * s_sin) / 1024;
    int32_t cap1_x = cx_q3 + (r_mid_q3 * e_cos) / 1024;
    int32_t cap1_y = cy_q3 + (r_mid_q3 * e_sin) / 1024;

    uint32_t rgba = visual->bg_color;
    uint8_t opa = (uint8_t)visual->opa;

    int32_t r_out_hi = r_out_q3 + 4;
    int64_t r_out_hi2 = (int64_t)r_out_hi * (int64_t)r_out_hi;
    int32_t r_out_lo = (r_out_q3 > 4) ? (r_out_q3 - 4) : 0;
    int64_t r_out_lo2 = (int64_t)r_out_lo * (int64_t)r_out_lo;
    int32_t r_in_lo = (r_in_q3 > 4) ? (r_in_q3 - 4) : 0;
    int64_t r_in_lo2 = (int64_t)r_in_lo * (int64_t)r_in_lo;
    int32_t r_in_hi = r_in_q3 + 4;
    int64_t r_in_hi2 = (r_in_q3 > 0) ? ((int64_t)r_in_hi * (int64_t)r_in_hi) : 0;
    int32_t cap_r_hi = r_cap_q3 + 4;
    int64_t cap_r_hi2 = (int64_t)cap_r_hi * (int64_t)cap_r_hi;

    for(int32_t py = y0; py < y1; py++) {
        int32_t py_q3 = py * 8 + 4;
        int32_t dy = py_q3 - cy_q3;
        int64_t dy2 = (int64_t)dy * (int64_t)dy;
        int32_t c0dy = py_q3 - cap0_y;
        int32_t c1dy = py_q3 - cap1_y;
        bool row_cap0 = has_caps && c0dy >= -cap_r_hi && c0dy <= cap_r_hi;
        bool row_cap1 = has_caps && c1dy >= -cap_r_hi && c1dy <= cap_r_hi;
        int64_t c0dy2 = (int64_t)c0dy * (int64_t)c0dy;
        int64_t c1dy2 = (int64_t)c1dy * (int64_t)c1dy;
        if(dy2 > r_out_hi2 && !row_cap0 && !row_cap1) continue;

        /* Compute tight outer X span for this row (skip empty corners & hollow center) */
        int32_t out_dx_q3 = 0;
        if(dy2 <= r_out_hi2) {
            int64_t rem = r_out_hi2 - dy2;
            out_dx_q3 = (int32_t)((rem <= (int64_t)UINT32_MAX)
                                      ? vk_arc_isqrt_u32((uint32_t)rem)
                                      : vk_arc_isqrt_u64((uint64_t)rem)) + 8;
        }
        int32_t rx0 = (cx_q3 - out_dx_q3) >> 3;
        int32_t rx1 = ((cx_q3 + out_dx_q3) >> 3) + 1;
        if(row_cap0) {
            int32_t a0 = (cap0_x - cap_r_hi) >> 3;
            int32_t a1 = ((cap0_x + cap_r_hi) >> 3) + 1;
            if(a0 < rx0) rx0 = a0;
            if(a1 > rx1) rx1 = a1;
        }
        if(row_cap1) {
            int32_t b0 = (cap1_x - cap_r_hi) >> 3;
            int32_t b1 = ((cap1_x + cap_r_hi) >> 3) + 1;
            if(b0 < rx0) rx0 = b0;
            if(b1 > rx1) rx1 = b1;
        }
        if(rx0 < x0) rx0 = x0;
        if(rx1 > x1) rx1 = x1;
        if(rx1 <= rx0) continue;

        /* When row crosses the hollow center and has no caps in the hole, split into 2 tight spans */
        if(r_in_q3 > 0 && dy2 < r_in_lo2 && !row_cap0 && !row_cap1) {
            int64_t irem = r_in_lo2 - dy2;
            int32_t in_dx_q3 = (int32_t)((irem <= (int64_t)UINT32_MAX)
                                             ? vk_arc_isqrt_u32((uint32_t)irem)
                                             : vk_arc_isqrt_u64((uint64_t)irem)) - 8;
            if(in_dx_q3 > 8) {
                int32_t hole_l = ((cx_q3 - in_dx_q3) >> 3) + 1;
                int32_t hole_r = (cx_q3 + in_dx_q3) >> 3;
                if(hole_l > rx0 && hole_r < rx1 && hole_l < hole_r) {
                    vk_arc_draw_span(target, py, rx0, hole_l, cx_q3, dy, dy2,
                                     r_out_q3, r_in_q3, r_out_hi2, r_out_lo2, r_in_lo2, r_in_hi2,
                                     full_ring, wide_arc, s_cos, s_sin, e_cos, e_sin,
                                     false, false, cap0_x, c0dy2, cap1_x, c1dy2,
                                     r_cap_q3, cap_r_hi, cap_r_hi2, rgba, opa);
                    vk_arc_draw_span(target, py, hole_r, rx1, cx_q3, dy, dy2,
                                     r_out_q3, r_in_q3, r_out_hi2, r_out_lo2, r_in_lo2, r_in_hi2,
                                     full_ring, wide_arc, s_cos, s_sin, e_cos, e_sin,
                                     false, false, cap0_x, c0dy2, cap1_x, c1dy2,
                                     r_cap_q3, cap_r_hi, cap_r_hi2, rgba, opa);
                    continue;
                }
            }
        }

        vk_arc_draw_span(target, py, rx0, rx1, cx_q3, dy, dy2,
                         r_out_q3, r_in_q3, r_out_hi2, r_out_lo2, r_in_lo2, r_in_hi2,
                         full_ring, wide_arc, s_cos, s_sin, e_cos, e_sin,
                         row_cap0, row_cap1, cap0_x, c0dy2, cap1_x, c1dy2,
                         r_cap_q3, cap_r_hi, cap_r_hi2, rgba, opa);
    }
}

uint8_t vk_component_paint_node(const vk_gui_ctx_t *ctx, uint32_t node,
                                const vk_gui_node_geometry_t *geometry,
                                const vk_gui_visual_t *visual, void *user)
{
    vk_component_paint_t *paint = user;
    bool size_overridden = geometry->width_overridden || geometry->height_overridden;
    if(paint != NULL) vk_component_paint_ensure_index(ctx, paint);
    if(!size_overridden && paint != NULL && node < VK_PAINT_BITSET_MAX &&
       !vk_paint_bit_get(paint->has_paint_bits, node)) {
        return 0;
    }
    const vk_component_paint_entry_t *style = vk_component_paint_find(ctx, paint, node, false);
    if(style == NULL && !size_overridden) return 0;
    vk_backend_shape_t shape = {
        vk_component_paint_rect(geometry->bounds), vk_component_paint_rect(geometry->clip),
        vk_component_corners(ctx, visual, style)
    };
    const vk_backend_effects_t *effects = paint ? paint->effects : NULL;
    const vk_draw_target_t *target = paint ? paint->target : NULL;

    if(style != NULL && style->blur_radius != 0 &&
       !(paint->compositing && node == paint->compositing_root)) {
        const vk_backend_blur_t blur = {shape, style->blur_radius};
        if(!vk_backend_draw_backdrop_blur_to(target, effects, &blur)) paint->blur_unavailable = true;
    }

    if(style != NULL && style->shadow_opacity != 0) {
        bool occluded = false;
        vk_backend_rect_t occluder = {0, 0, 0, 0};
        if((visual->flags & VK_GUI_VIS_FLAG_NO_BG) == 0u &&
           visual->opa >= 255u && (visual->bg_color & 0xFFu) == 0xFFu &&
           visual->type != VK_GUI_VIS_IMAGE && visual->type != VK_GUI_VIS_MASK) {
            int32_t mr = shape.corners.top_left;
            if(shape.corners.top_right > mr) mr = shape.corners.top_right;
            if(shape.corners.bottom_right > mr) mr = shape.corners.bottom_right;
            if(shape.corners.bottom_left > mr) mr = shape.corners.bottom_left;
            if(mr < 0) mr = 0;
            int32_t ox0 = shape.bounds.x + mr;
            int32_t oy0 = shape.bounds.y + mr;
            int32_t ox1 = shape.bounds.x + shape.bounds.w - mr;
            int32_t oy1 = shape.bounds.y + shape.bounds.h - mr;
            if(ox0 < ox1 && oy0 < oy1) {
                occluder = (vk_backend_rect_t){ox0, oy0, ox1 - ox0, oy1 - oy0};
                if(shape.clip.x >= ox0 && shape.clip.y >= oy0 &&
                   shape.clip.x + shape.clip.w <= ox1 &&
                   shape.clip.y + shape.clip.h <= oy1) {
                    occluded = true;
                }
            }
        }
        uint32_t opa = visual->opa > 255u ? 255u : visual->opa;
        uint8_t shadow_opa = (uint8_t)(((uint32_t)style->shadow_opacity * opa + 127u) / 255u);
        if(!occluded && shadow_opa != 0) {
            const vk_backend_shadow_t shadow = {
                shape, style->shadow_rgba, style->shadow_x, style->shadow_y,
                style->shadow_spread, style->shadow_softness, shadow_opa, occluder
            };
            vk_backend_draw_shadow_to(target, effects, &shadow);
        }
    }

    if(style != NULL && style->arc_sweep != 0) {
        vk_component_draw_arc_to(target, geometry, visual, style);
        return VK_GUI_PAINT_BACKGROUND | VK_GUI_PAINT_BORDER;
    }

    if((style == NULL || style->corner_mask == 0) &&
       (!size_overridden || vk_component_baked_radius(ctx, visual) == 0)) return 0;

    const vk_gui_node_t *n = vk_gui_node_get(ctx, node);
    bool has_bg = (visual->flags & VK_GUI_VIS_FLAG_NO_BG) == 0;
    bool image = (n != NULL && n->type == VK_GUI_NODE_IMAGE) || visual->type == VK_GUI_VIS_IMAGE;
    bool bg_grad = visual->type == VK_GUI_VIS_GRADIENT ||
                   (style != NULL && (style->color_mask & 8u) != 0u);
    bool border_grad = (visual->border_asset < ctx->h->asset_count &&
                        ctx->assets[visual->border_asset].type == VK_GUI_ASSET_GRADIENT) ||
                       (style != NULL && (style->color_mask & 32u) != 0u);
    bool fill = has_bg && !image && !bg_grad;
    uint16_t border = border_grad ? 0u : (visual->border_w > UINT16_MAX ? UINT16_MAX : (uint16_t)visual->border_w);
    if(!fill && border == 0u) return 0;
    const vk_backend_round_rect_t rounded = {
        shape, visual->bg_color, visual->border_color, border, (uint8_t)visual->opa, fill
    };
    vk_backend_draw_round_rect_to(target, effects, &rounded);
    return (fill ? VK_GUI_PAINT_BACKGROUND : 0) | (border > 0u ? VK_GUI_PAINT_BORDER : 0);
}

bool vk_component_paint_patch(const vk_gui_ctx_t *ctx, uint32_t node,
                              vk_gui_node_patch_t *patch, void *user)
{
    vk_component_paint_t *paint = user;
    if(ctx == NULL || ctx->h == NULL || patch == NULL || paint == NULL ||
       paint->entries == NULL) return false;
    vk_component_paint_ensure_index(ctx, paint);
    if(node < VK_PAINT_BITSET_MAX && !vk_paint_bit_get(paint->has_patch_bits, node)) {
        return false;
    }

    bool applied = false;
    uint32_t opacity = 255u;
    uint32_t lim = paint->active_count <= paint->capacity ? paint->active_count : paint->capacity;
    for(uint32_t i = 0; i < lim; i++) {
        const vk_component_paint_entry_t *entry = &paint->entries[i];
        uint32_t target = entry->cached_node;
        if(target == VK_GUI_NONE32) continue;
        if(target != node && !vk_gui_node_is_descendant(ctx, target, node)) continue;

        if(target == node) {
            if(entry->rotate_x || entry->rotate_y) {
                patch->rotate_x = (int16_t)(entry->rotate_x % 3600);
                patch->rotate_y = (int16_t)(entry->rotate_y % 3600);
                applied = true;
            }
            if(entry->color_mask & 1u) {
                patch->bg_color = entry->bg_color;
                patch->flags |= VK_GUI_PATCH_BG_COLOR;
                applied = true;
            }
            if(entry->color_mask & 2u) {
                patch->border_color = entry->border_color;
                patch->flags |= VK_GUI_PATCH_BORDER_COLOR;
                applied = true;
            }
            if(entry->color_mask & 4u) {
                patch->text_color = entry->text_color;
                patch->flags |= VK_GUI_PATCH_TEXT_COLOR;
                applied = true;
            }
            if(entry->color_mask & 8u) {
                patch->bg_color_2 = entry->bg_color_2;
                patch->flags |= VK_GUI_PATCH_BG_COLOR_2;
                applied = true;
            }
            if(entry->color_mask & 16u) {
                patch->grad_angle = entry->grad_angle;
                patch->flags |= VK_GUI_PATCH_GRAD_ANGLE;
                applied = true;
            }
            if(entry->color_mask & 32u) {
                patch->border_color_2 = entry->border_color_2;
                patch->flags |= VK_GUI_PATCH_BORDER_COLOR_2;
                applied = true;
            }
            if(entry->color_mask & 64u) {
                patch->border_grad_angle = entry->border_grad_angle;
                patch->flags |= VK_GUI_PATCH_BORDER_GRAD_ANGLE;
                applied = true;
            }
        }
        if(entry->opacity < 255u) {
            if(paint->compositing &&
               (target == paint->compositing_root ||
                vk_gui_node_is_descendant(ctx, target, paint->compositing_root))) {
                continue;
            }
            opacity = opacity * entry->opacity / 255u;
        }
    }
    if(opacity < 255u) {
        patch->opacity = (uint8_t)opacity;
        patch->flags |= VK_GUI_PATCH_OPACITY;
        applied = true;
    }
    return applied;
}

static bool vk_component_node_has_clip(const vk_gui_ctx_t *ctx, uint32_t node)
{
    const vk_gui_node_t *n = vk_gui_node_get(ctx, node);
    if(n == NULL) return false;
    if((n->flags & VK_GUI_NODE_FLAG_CLIP) != 0u) return true;
    vk_gui_node_properties_t props;
    return vk_gui_node_get_properties(ctx, node, &props) && props.clip_enabled;
}

static bool vk_component_node_alpha_mask(const vk_gui_ctx_t *ctx, uint32_t node,
                                         const vk_gui_node_geometry_t *geometry,
                                         const vk_gui_render_options_t *options,
                                         const uint8_t **out_mask, uint32_t *out_w, uint32_t *out_h)
{
    if(geometry->clip.w <= 0 || geometry->clip.h <= 0) return false;
    if(!vk_component_node_has_clip(ctx, node)) return false;
    const vk_gui_node_t *n = vk_gui_node_get(ctx, node);
    if(n == NULL) return false;
    uint32_t base_visual = n->visual;
    uint32_t vis_idx = options->select_visual != NULL
        ? options->select_visual(ctx, node, options->visual_user)
        : base_visual;
    if(vis_idx >= ctx->h->visual_count) vis_idx = base_visual;
    if(vis_idx >= ctx->h->visual_count) return false;
    const vk_gui_visual_t *vis = &ctx->visuals[vis_idx];
    if(vis->type != VK_GUI_VIS_MASK || vis->bg_asset >= ctx->h->asset_count) return false;
    const vk_gui_asset_t *a = &ctx->assets[vis->bg_asset];
    if(a->type != VK_GUI_ASSET_MASK_A8 || (a->flags & VK_GUI_ASSET_FMT_MASK) != 0u ||
       (a->flags & VK_GUI_ASSET_FLAG_EXTERNAL) != 0u || a->w == 0u || a->h == 0u ||
       a->stride != a->w)
        return false;
    uint32_t data_size = 0u;
    const uint8_t *mdata = vk_gui_asset_data(ctx, vis->bg_asset, &data_size);
    uint64_t need = (uint64_t)a->w * (uint64_t)a->h;
    if(mdata == NULL || need > data_size)
        return false;
    *out_mask = mdata;
    *out_w = a->w;
    *out_h = a->h;
    return true;
}

static bool vk_component_node_round_clip(const vk_gui_ctx_t *ctx, uint32_t node,
                                         const vk_gui_node_geometry_t *geometry,
                                         const vk_gui_render_options_t *options,
                                         const vk_component_paint_entry_t *entry,
                                         vk_backend_corners_t *out_corners)
{
    if(geometry->clip.w <= 0 || geometry->clip.h <= 0) return false;
    if(!vk_component_node_has_clip(ctx, node)) return false;

    vk_backend_corners_t corners = {0};
    const vk_gui_node_t *n = vk_gui_node_get(ctx, node);
    uint32_t base_visual = n != NULL ? n->visual : VK_GUI_NONE32;
    uint32_t vis_idx = options->select_visual != NULL
        ? options->select_visual(ctx, node, options->visual_user)
        : base_visual;
    if(vis_idx >= ctx->h->visual_count) vis_idx = base_visual;
    if(vis_idx < ctx->h->visual_count) {
        corners = vk_component_corners(ctx, &ctx->visuals[vis_idx], entry);
    } else if(entry != NULL) {
        if(entry->corner_mask & 1u) corners.top_left = entry->corners.top_left;
        if(entry->corner_mask & 2u) corners.top_right = entry->corners.top_right;
        if(entry->corner_mask & 4u) corners.bottom_right = entry->corners.bottom_right;
        if(entry->corner_mask & 8u) corners.bottom_left = entry->corners.bottom_left;
    }

    if(corners.top_left == 0u && corners.top_right == 0u &&
       corners.bottom_right == 0u && corners.bottom_left == 0u)
        return false;

    *out_corners = corners;
    return true;
}

bool vk_component_paint_subtree(const vk_gui_ctx_t *ctx, uint32_t node,
                                const vk_gui_node_geometry_t *geometry,
                                const vk_gui_render_options_t *options, void *user)
{
    vk_component_paint_t *paint = user;
    if(ctx == NULL || ctx->h == NULL || geometry == NULL || options == NULL ||
       paint == NULL || (paint->compositing && node == paint->compositing_root))
        return false;
    const vk_gui_node_t *n = vk_gui_node_get(ctx, node);
    if(n == NULL) return false;
    vk_component_paint_ensure_index(ctx, paint);

    const vk_component_paint_entry_t *entry = vk_component_paint_find(ctx, paint, node, false);
    /* The leaf renderer applies projection and blur before testing its
     * actual coverage. Layout bounds alone cannot reject a tiled draw. */
    if(entry == NULL && n->subtree <= 1u && ctx->dyn_node_count == 0u) return false;

    bool has_transform = vk_component_entry_transformed(entry);
    bool is_dyn = vk_gui_node_is_dynamic(ctx, node);
    bool has_children = vk_gui_node_first_child(ctx, node) != VK_GUI_NONE32 ||
                        (!is_dyn && n->subtree > 1u);
    bool has_group_opacity = (entry != NULL && entry->opacity < 255u && has_children);
    vk_backend_corners_t clip_corners = {0};
    bool has_round_clip = has_children &&
                          vk_component_node_round_clip(ctx, node, geometry, options,
                                                       entry, &clip_corners);
    const uint8_t *alpha_mask = NULL;
    uint32_t alpha_mask_w = 0u, alpha_mask_h = 0u;
    bool has_alpha_mask = has_children && !has_round_clip &&
                          vk_component_node_alpha_mask(ctx, node, geometry, options,
                                                       &alpha_mask, &alpha_mask_w, &alpha_mask_h);
    bool has_mask_clip = has_round_clip || has_alpha_mask;
    if(!has_transform && !has_group_opacity && !has_mask_clip) return false;

    uint32_t eff_opacity = 255u;
    if(paint->entries != NULL) {
        uint32_t lim = paint->active_count <= paint->capacity ? paint->active_count : paint->capacity;
        for(uint32_t i = 0; i < lim; i++) {
            const vk_component_paint_entry_t *anc = &paint->entries[i];
            uint32_t target = anc->cached_node;
            if(target == VK_GUI_NONE32 || anc->opacity >= 255u) continue;
            if(target != node && !vk_gui_node_is_descendant(ctx, target, node)) continue;
            if(paint->compositing && (target == paint->compositing_root ||
               vk_gui_node_is_descendant(ctx, target, paint->compositing_root))) continue;
            eff_opacity = eff_opacity * anc->opacity / 255u;
        }
    }

    if(eff_opacity == 0u || (entry != NULL && (entry->scale_x == 0 || entry->scale_y == 0)))
        return true;

    vk_gui_rect_t src_box;
#if VK_ENABLE_FRAME_PLAN
    vk_render_frame_t *frame = ctx->frame;
    if(frame && frame->preparing) {
        if(frame->count < frame->capacity &&
           vk_component_subtree_bounds(ctx, node, paint, &src_box)) {
            int64_t pivot = (int64_t)geometry->bounds.y * 2 + geometry->bounds.h;
            frame->layers[frame->count++] = (vk_frame_layer_t){
                src_box, node, node + n->subtree,
                pivot >= INT32_MIN && pivot <= INT32_MAX ? (int32_t)pivot : 0,
                has_transform ? entry->scale_y : 0
            };
        }
        return true;
    }
    const vk_frame_layer_t *cached = NULL;
    if(frame) {
        for(size_t i = 0; i < frame->count; i++) {
            if(frame->layers[i].node == node) { cached = &frame->layers[i]; break; }
        }
    }
    if(cached) src_box = cached->bounds;
    else
#endif
    if(!vk_component_subtree_bounds(ctx, node, paint, &src_box)) return true;
    if(!has_transform) {
        int64_t r0 = (int64_t)src_box.x + src_box.w;
        int64_t b0 = (int64_t)src_box.y + src_box.h;
        int64_t r1 = (int64_t)geometry->clip.x + geometry->clip.w;
        int64_t b1 = (int64_t)geometry->clip.y + geometry->clip.h;
        int32_t ix = src_box.x > geometry->clip.x ? src_box.x : geometry->clip.x;
        int32_t iy = src_box.y > geometry->clip.y ? src_box.y : geometry->clip.y;
        int64_t ir = r0 < r1 ? r0 : r1;
        int64_t ib = b0 < b1 ? b0 : b1;
        if(has_alpha_mask) {
            if(ix < geometry->bounds.x) ix = geometry->bounds.x;
            if(iy < geometry->bounds.y) iy = geometry->bounds.y;
            int64_t right = (int64_t)geometry->bounds.x + alpha_mask_w;
            int64_t bottom = (int64_t)geometry->bounds.y + alpha_mask_h;
            if(ir > right) ir = right;
            if(ib > bottom) ib = bottom;
        }
        if(ir <= ix || ib <= iy) return true;
        src_box = (vk_gui_rect_t){ix, iy, (int32_t)(ir - ix), (int32_t)(ib - iy)};
    }

    /* Reject a tile before clearing scratch or drawing the subtree. Use
     * the same destination bounds as the blitter, including its filter pad.
     * A tile containing the pivot is already a likely hit. */
    const vk_gui_rect_t clip = geometry->clip;
    int64_t cx = (int64_t)geometry->bounds.x + geometry->bounds.w / 2;
    int64_t cy = (int64_t)geometry->bounds.y + geometry->bounds.h / 2;
    if(cx < clip.x || cy < clip.y || (int64_t)clip.x + clip.w <= cx ||
       (int64_t)clip.y + clip.h <= cy) {
        vk_backend_rect_t dst = {src_box.x, src_box.y, src_box.w, src_box.h};
        if(!has_transform || vk_backend_transform_bounds(dst,
               geometry->bounds.x * 2 + geometry->bounds.w,
               geometry->bounds.y * 2 + geometry->bounds.h,
               entry->scale_x, entry->scale_y, entry->rotate, &dst)) {
            if((int64_t)dst.x + dst.w <= clip.x || (int64_t)dst.y + dst.h <= clip.y ||
               (int64_t)clip.x + clip.w <= dst.x || (int64_t)clip.y + clip.h <= dst.y)
                return true;
        }
    }

    /* Invert destination pixel centers for axis-aligned scale. Keep both
     * bilinear taps and the original horizontal origin (Q20 row phase). */
    if(has_transform && entry->rotate == 0 && entry->scale_y > 0) {
        const int64_t pivot = cy * 2 + (geometry->bounds.h & 1);
        const int64_t scale = entry->scale_y;
        const int64_t start = (pivot - 1) * scale + (2 * (int64_t)clip.y + 1 - pivot) * 1000;
        const int64_t end = start + (int64_t)(clip.h - 1) * 2000;
        const int64_t den = scale * 2;
        int64_t top = start / den - (start % den < 0);
        int64_t bottom = end / den - (end % den < 0) + 2;
        if(top < src_box.y) top = src_box.y;
        if(bottom > (int64_t)src_box.y + src_box.h) bottom = (int64_t)src_box.y + src_box.h;
        if(bottom <= top) return true;
        src_box.y = (int32_t)top;
        src_box.h = (int32_t)(bottom - top);
    }

    if(paint->compositing >= VK_LAYER_MAX_DEPTH) {
        paint->layer_unavailable = true;
        return false;
    }
    vk_backend_layer_pass_t pass;
    pass.blit = (vk_backend_layer_blit_t){
        .src_x = src_box.x,
        .src_y = src_box.y,
        .src_w = src_box.w,
        .src_h = src_box.h,
        .pivot_x2 = geometry->bounds.x * 2 + geometry->bounds.w,
        .pivot_y2 = geometry->bounds.y * 2 + geometry->bounds.h,
        .scale_x = entry != NULL ? entry->scale_x : 1000,
        .scale_y = entry != NULL ? entry->scale_y : 1000,
        .rotate_decideg = entry != NULL ? entry->rotate : 0,
        .opacity = (uint8_t)eff_opacity,
        .clip = {geometry->clip.x, geometry->clip.y, geometry->clip.w, geometry->clip.h},
    };
    /* Only the mounted, immutable asset section survives all draws in the
     * subtree. Rounded masks must operate on a writable layer. */
    vk_draw_target_t layer_draw = vk_backend_layer_pass_begin(
        &pass, paint->effects, has_mask_clip ? NULL : ctx->assets,
        ctx->h->sec[VK_GUI_SEC_ASSETS].size);
    if(!layer_draw.ops) {
        paint->layer_unavailable = true;
        return false;
    }

    /* Read the preceding paint once, before entering the isolated group.
     * Apply its rounded clip and opacity only at group composition. */
    if(entry && entry->blur_radius) {
        vk_backend_blur_t blur = {
            {vk_component_paint_rect(geometry->bounds), vk_component_paint_rect(geometry->clip), {0}},
            entry->blur_radius
        };
        if(!has_round_clip) {
            uint32_t idx = options->select_visual ? options->select_visual(ctx, node, options->visual_user) : n->visual;
            if(idx >= ctx->h->visual_count) idx = n->visual;
            if(idx < ctx->h->visual_count)
                blur.shape.corners = vk_component_corners(ctx, &ctx->visuals[idx], entry);
        }
        if(has_transform || !paint->effects ||
           !vk_backend_layer_backdrop(paint->effects->backdrop_surface, &blur, &pass.layer))
            paint->blur_unavailable = true;
    }

    const vk_draw_target_t *prev_target = paint->target;
    const vk_draw_target_t *dst_target = (options->target != NULL && options->target->ops != NULL)
                                             ? options->target : prev_target;

    paint->target = &layer_draw;
    /* A nested pass writes into its parent, never into the display.
     * Borrow only the unused tail. Siblings reuse the same tail. */
    const vk_backend_effects_t *outer = paint->effects;
    const uint32_t root = paint->compositing_root;
    const size_t used = (size_t)pass.layer.w * (size_t)pass.layer.h;
    const vk_backend_layer_surface_t *pool = outer->layer_surface;
    if(outer->fast_layer_surface && outer->fast_layer_surface->pixels == pass.layer.pixels)
        pool = outer->fast_layer_surface;
    vk_backend_layer_surface_t rest = {
        .pixels = pool->pixels + used, .alpha = pool->alpha + used,
        .pixel_capacity = pool->pixel_capacity - used
    };
    vk_backend_effects_t inner = {.layer_surface = &rest};
    if(pool == outer->fast_layer_surface && outer->layer_surface &&
       outer->layer_surface->pixels != pool->pixels && outer->layer_surface->alpha != pool->alpha) {
        inner.fast_layer_surface = &rest;
        inner.layer_surface = outer->layer_surface;
    }
    paint->effects = &inner;
    paint->compositing++;
    paint->compositing_root = node;

    const vk_gui_view_t sub_view = { node, is_dyn ? 1u : n->subtree, src_box };
    vk_gui_render_options_t sub_options = *options;
    sub_options.target = &layer_draw;
    sub_options.render_subtree = vk_component_paint_subtree;
    sub_options.subtree_user = paint;
    if(!vk_gui_render_view_with_options(ctx, &sub_view, &sub_options))
        paint->layer_unavailable = true;

    paint->compositing--;
    paint->compositing_root = root;
    paint->effects = outer;
    paint->target = prev_target;

    if(has_round_clip) {
        vk_backend_layer_apply_round_clip(
            &pass.layer,
            (vk_backend_rect_t){geometry->bounds.x, geometry->bounds.y,
                                geometry->bounds.w, geometry->bounds.h},
            clip_corners);
    } else if(has_alpha_mask && pass.layer.alpha != NULL && pass.layer.w > 0 && pass.layer.h > 0) {
        int32_t bx = geometry->bounds.x;
        int32_t by = geometry->bounds.y;
        for(int32_t ly = 0; ly < pass.layer.h; ly++) {
            int32_t my = (pass.layer.oy + ly) - by;
            size_t row = (size_t)ly * (size_t)pass.layer.w;
            if(my < 0 || (uint32_t)my >= alpha_mask_h) {
                memset(pass.layer.alpha + row, 0, (size_t)pass.layer.w);
                continue;
            }
            const uint8_t *mrow = alpha_mask + (size_t)my * (size_t)alpha_mask_w;
            for(int32_t lx = 0; lx < pass.layer.w; lx++) {
                int32_t mx = (pass.layer.ox + lx) - bx;
                if(mx < 0 || (uint32_t)mx >= alpha_mask_w) {
                    pass.layer.alpha[row + (size_t)lx] = 0u;
                } else {
                    uint8_t mv = mrow[(uint32_t)mx];
                    if(mv == 0u) pass.layer.alpha[row + (size_t)lx] = 0u;
                    else if(mv < 255u) {
                        pass.layer.alpha[row + (size_t)lx] =
                            (uint8_t)(((uint32_t)pass.layer.alpha[row + (size_t)lx] * mv + 127u) / 255u);
                    }
                }
            }
        }
    }

    vk_backend_layer_pass_end(&pass, dst_target, paint->effects);
    return true;
}

bool vk_component_paint_map_hit_point(const vk_gui_ctx_t *ctx, uint32_t node,
                                      int32_t screen_x, int32_t screen_y,
                                      int32_t *local_x, int32_t *local_y, void *user)
{
    if(ctx == NULL || ctx->h == NULL || local_x == NULL || local_y == NULL ||
       vk_gui_node_get(ctx, node) == NULL)
        return false;

    const vk_component_paint_t *paint = (const vk_component_paint_t *)user;
    if(paint == NULL || paint->entries == NULL) {
        *local_x = screen_x;
        *local_y = screen_y;
        return true;
    }

    uint32_t chain[64];
    uint32_t chain_len = 0;
    for(uint32_t cur = node; cur != VK_GUI_NONE32 && chain_len < 64u;
        cur = vk_gui_node_parent(ctx, cur)) {
        chain[chain_len++] = cur;
    }

    const vk_gui_rect_t viewport = {0, 0, (int32_t)vk_gui_width(ctx), (int32_t)vk_gui_height(ctx)};
    int32_t px = screen_x, py = screen_y;

    for(uint32_t k = chain_len; k-- > 0; ) {
        uint32_t anc = chain[k];
        const vk_component_paint_entry_t *entry = vk_component_paint_find(ctx, paint, anc, false);
        if(!vk_component_entry_transformed(entry)) continue;

        vk_gui_node_geometry_t geo;
        if(!vk_gui_node_get_geometry_in(ctx, anc, &viewport, &geo))
            return false;
        if(!vk_backend_transform_inv_point(px, py,
                                           geo.bounds.x * 2 + geo.bounds.w,
                                           geo.bounds.y * 2 + geo.bounds.h,
                                           entry->scale_x, entry->scale_y,
                                           entry->rotate, &px, &py))
            return false;
    }

    *local_x = px;
    *local_y = py;
    return true;
}
