#include <stddef.h>
#include <string.h>
#include "vk_scene_internal.h"

static vk_gui_rect_t vk_gui_subtree_bounds(const vk_gui_ctx_t *ctx, uint32_t node);
static void vk_gui_mark_change(vk_gui_ctx_t *ctx, uint32_t node, const vk_gui_rect_t *before);

static uint32_t vk_gui_override_index(const vk_gui_ctx_t *ctx, uint32_t node)
{
    uint32_t lo = 0, hi = ctx->override_count;
    while(lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        uint32_t mid_node = ctx->storage.overrides[mid].node;
        if(mid_node == node) return mid;
        if(mid_node < node) lo = mid + 1;
        else hi = mid;
    }
    return VK_GUI_NONE32;
}

bool vk_gui_node_get_properties(const vk_gui_ctx_t *ctx, uint32_t node, vk_gui_node_properties_t *out)
{
    if(ctx == NULL || out == NULL || vk_gui_node_get(ctx, node) == NULL) return false;
    uint32_t index = vk_gui_override_index(ctx, node);
    *out = index == VK_GUI_NONE32 ? (vk_gui_node_properties_t){0} : ctx->storage.overrides[index].properties;
    return true;
}

bool vk_gui_scene_children_geometry(const vk_gui_ctx_t *ctx, uint32_t node,
                                    vk_gui_children_geometry_t *out)
{
    if(ctx == NULL || out == NULL || vk_gui_node_get(ctx, node) == NULL) return false;
    uint32_t index = vk_gui_override_index(ctx, node);
    *out = index == VK_GUI_NONE32 ? (vk_gui_children_geometry_t){0} : ctx->storage.overrides[index].children;
    return true;
}

void vk_gui_scene_clear_node_override(vk_gui_ctx_t *ctx, uint32_t node)
{
    if(ctx == NULL || ctx->h == NULL || ctx->storage.overrides == NULL) return;
    uint32_t index = vk_gui_override_index(ctx, node);
    if(index == VK_GUI_NONE32) return;
    for(uint32_t i = index + 1; i < ctx->override_count; i++) {
        ctx->storage.overrides[i - 1] = ctx->storage.overrides[i];
    }
    ctx->override_count--;
}

static bool vk_gui_properties_equal(const vk_gui_node_properties_t *a,
                                     const vk_gui_node_properties_t *b)
{
    return a->offset_x == b->offset_x && a->offset_y == b->offset_y &&
           a->hidden == b->hidden && a->clip_enabled == b->clip_enabled &&
           a->hit_disabled == b->hit_disabled &&
           a->width_enabled == b->width_enabled &&
           (!a->width_enabled || a->width == b->width) &&
           a->height_enabled == b->height_enabled &&
           (!a->height_enabled || a->height == b->height) &&
           (!a->clip_enabled || (a->clip_x == b->clip_x && a->clip_y == b->clip_y &&
                                 a->clip_width == b->clip_width && a->clip_height == b->clip_height));
}

static bool vk_gui_properties_equal_except_hit(const vk_gui_node_properties_t *a,
                                                const vk_gui_node_properties_t *b)
{
    vk_gui_node_properties_t x = *a, y = *b;
    x.hit_disabled = y.hit_disabled = false;
    return vk_gui_properties_equal(&x, &y);
}

static bool vk_gui_children_geometry_equal(const vk_gui_children_geometry_t *a,
                                           const vk_gui_children_geometry_t *b)
{
    return a->offset_x == b->offset_x && a->offset_y == b->offset_y &&
           a->clip_to_parent == b->clip_to_parent;
}

static bool vk_gui_override_empty(const vk_gui_node_override_t *entry)
{
    const vk_gui_node_properties_t empty_properties = {0};
    const vk_gui_children_geometry_t empty_children = {0};
    return vk_gui_properties_equal(&entry->properties, &empty_properties) &&
           vk_gui_children_geometry_equal(&entry->children, &empty_children);
}

bool vk_gui_scene_plan_hidden(const vk_gui_ctx_t *ctx, uint32_t node, bool hidden, uint32_t *count)
{
    uint32_t index = vk_gui_override_index(ctx, node);
    if(index == VK_GUI_NONE32) {
        if(hidden) ++*count;
        return hidden;
    }
    vk_gui_node_override_t entry = ctx->storage.overrides[index];
    if(entry.properties.hidden == hidden) return false;
    entry.properties.hidden = hidden;
    if(!hidden && vk_gui_override_empty(&entry)) --*count;
    return true;
}

static bool vk_gui_save_override(vk_gui_ctx_t *ctx, uint32_t index,
                                 const vk_gui_node_override_t *entry)
{
    if(vk_gui_override_empty(entry)) {
        if(index == VK_GUI_NONE32) return true;
        for(uint32_t i = index + 1; i < ctx->override_count; i++)
            ctx->storage.overrides[i - 1] = ctx->storage.overrides[i];
        ctx->override_count--;
    }
    else {
        if(index == VK_GUI_NONE32) {
            if(ctx->override_count >= ctx->storage.override_capacity) return false;
            uint32_t pos = ctx->override_count++;
            while(pos > 0 && ctx->storage.overrides[pos - 1].node > entry->node) {
                ctx->storage.overrides[pos] = ctx->storage.overrides[pos - 1];
                pos--;
            }
            ctx->storage.overrides[pos] = *entry;
        }
        else {
            ctx->storage.overrides[index] = *entry;
        }
    }
    ctx->dirty = true;
    return true;
}

bool vk_gui_node_is_hidden(const vk_gui_ctx_t *ctx, uint32_t node)
{
    if(ctx == NULL || ctx->h == NULL || node == VK_GUI_NONE32) return false;
    /* Static ancestors precede their descendants in the sorted override
     * slice. Dynamic slots can have parents with higher indices. */
    for(uint32_t i = 0; i < ctx->override_count; ++i) {
        const vk_gui_node_override_t *entry = &ctx->storage.overrides[i];
        if(node < ctx->h->node_count && entry->node > node) break;
        if(entry->properties.hidden && vk_gui_node_is_descendant(ctx, entry->node, node)) return true;
    }
    return false;
}

bool vk_gui_node_set_properties(vk_gui_ctx_t *ctx, uint32_t node, const vk_gui_node_properties_t *properties)
{
    if(ctx == NULL || vk_gui_node_get(ctx, node) == NULL) return false;
    vk_gui_node_properties_t value = properties ? *properties : (vk_gui_node_properties_t){0};
    if(value.width_enabled && (value.width < 0 || value.width > INT32_MAX / 2)) return false;
    if(value.height_enabled && (value.height < 0 || value.height > INT32_MAX / 2)) return false;
    uint32_t index = vk_gui_override_index(ctx, node);
    vk_gui_node_override_t entry = index == VK_GUI_NONE32 ? (vk_gui_node_override_t){.node = node}
                                                         : ctx->storage.overrides[index];
    if(vk_gui_properties_equal(&entry.properties, &value)) return true;

    const bool visual = entry.properties.hit_disabled != value.hit_disabled
                            ? !vk_gui_properties_equal_except_hit(&entry.properties, &value)
                            : true;

    const bool invisible_both =
        (entry.properties.hidden && value.hidden) || vk_gui_node_is_hidden(ctx, vk_gui_node_parent(ctx, node));
    vk_gui_rect_t before = (visual && !invisible_both) ? vk_gui_subtree_bounds(ctx, node)
                                                       : (vk_gui_rect_t){0};
    entry.properties = value;
    bool saved = vk_gui_save_override(ctx, index, &entry);
    if(saved && visual && !invisible_both) vk_gui_mark_change(ctx, node, &before);
    return saved;
}

bool vk_gui_node_set_children_geometry(vk_gui_ctx_t *ctx, uint32_t node,
                                        const vk_gui_children_geometry_t *geometry)
{
    if(ctx == NULL || vk_gui_node_get(ctx, node) == NULL) return false;
    vk_gui_children_geometry_t value = geometry ? *geometry : (vk_gui_children_geometry_t){0};
    uint32_t index = vk_gui_override_index(ctx, node);
    vk_gui_node_override_t entry = index == VK_GUI_NONE32 ? (vk_gui_node_override_t){.node = node}
                                                         : ctx->storage.overrides[index];
    if(vk_gui_children_geometry_equal(&entry.children, &value)) return true;
    vk_gui_rect_t before = vk_gui_subtree_bounds(ctx, node);
    entry.children = value;
    bool saved = vk_gui_save_override(ctx, index, &entry);
    if(saved) vk_gui_mark_change(ctx, node, &before);
    return saved;
}

static int32_t vk_gui_draw_coordinate(int64_t value)
{
    if(value < INT32_MIN / 2) return INT32_MIN / 2;
    if(value > INT32_MAX / 2) return INT32_MAX / 2;
    return (int32_t)value;
}

static uint32_t vk_gui_collect_dyn_chain(const vk_gui_ctx_t *ctx, uint32_t node,
                                         uint32_t dyn_chain[VK_GUI_DYN_MAX_DEPTH],
                                         uint32_t *out_count)
{
    uint32_t count = 0u;
    uint32_t cur = node;
    while(cur >= ctx->h->node_count && count < VK_GUI_DYN_MAX_DEPTH) {
        if(vk_gui_node_get(ctx, cur) == NULL) {
            cur = VK_GUI_NONE32;
            break;
        }
        dyn_chain[count++] = cur;
        cur = vk_gui_node_parent(ctx, cur);
        if(cur == VK_GUI_NONE32) break;
    }
    *out_count = count;
    return cur < ctx->h->node_count ? cur : VK_GUI_NONE32;
}

static void vk_gui_rect_union_xy(vk_gui_rect_t *acc, int64_t x0, int64_t y0, int64_t x1, int64_t y1)
{
    if(x1 <= x0 || y1 <= y0) return;
    if(acc->w <= 0 || acc->h <= 0) {
        acc->x = vk_gui_draw_coordinate(x0);
        acc->y = vk_gui_draw_coordinate(y0);
        acc->w = (int32_t)(x1 - x0);
        acc->h = (int32_t)(y1 - y0);
        return;
    }
    int64_t l = acc->x < x0 ? acc->x : x0;
    int64_t t = acc->y < y0 ? acc->y : y0;
    int64_t r = (int64_t)acc->x + acc->w;
    int64_t b = (int64_t)acc->y + acc->h;
    if(x1 > r) r = x1;
    if(y1 > b) b = y1;
    acc->x = vk_gui_draw_coordinate(l);
    acc->y = vk_gui_draw_coordinate(t);
    acc->w = (int32_t)(r - l);
    acc->h = (int32_t)(b - t);
}

void vk_gui_scene_expand_dyn_extents(const vk_gui_ctx_t *ctx, uint32_t node,
                                     int32_t width, int32_t line_height,
                                     int32_t min_x, int32_t min_y,
                                     int32_t max_x, int32_t max_y,
                                     vk_gui_rect_t *bounds)
{
    if(ctx == NULL || bounds == NULL || max_x <= min_x || max_y <= min_y) return;
    const vk_gui_node_t *n = vk_gui_node_get(ctx, node);
    if(n == NULL) return;
    int32_t bx = bounds->x, by = bounds->y, bw = bounds->w, bh = bounds->h;
    int64_t sy = (n->flags & VK_GUI_NODE_FLAG_MULTILINE) ? (int64_t)by
                                                         : (int64_t)by + (bh - line_height) / 2;
    uint32_t align = n->visual < ctx->h->visual_count ? ctx->visuals[n->visual].text_align
                                                      : VK_GUI_TEXT_ALIGN_LEFT;
    int64_t sx = bx;
    if(align == VK_GUI_TEXT_ALIGN_CENTER) sx += (bw - width) / 2;
    else if(align == VK_GUI_TEXT_ALIGN_RIGHT) sx += bw - width;
    vk_gui_rect_union_xy(bounds, sx + min_x, sy + min_y, sx + max_x, sy + max_y);
    if(align == VK_GUI_TEXT_ALIGN_LEFT && n->type == VK_GUI_NODE_BUTTON) {
        int64_t cx = (int64_t)bx + (bw - width) / 2;
        vk_gui_rect_union_xy(bounds, cx + min_x, sy + min_y, cx + max_x, sy + max_y);
    }
}

void vk_gui_scene_expand_text_bounds(const vk_gui_ctx_t *ctx, uint32_t node, vk_gui_rect_t *bounds)
{
    if(ctx == NULL || ctx->h == NULL || bounds == NULL) return;
    const vk_gui_node_t *n = vk_gui_node_get(ctx, node);
    if(n == NULL) return;
    if((n->flags & VK_GUI_NODE_FLAG_DYNAMIC) != 0u) {
        const vk_gui_dyn_t *d = vk_gui_scene_text(ctx, n->text);
        if(d == NULL || d->count == 0u || d->font_asset >= ctx->h->asset_count ||
           ctx->storage.dyn_glyphs == NULL ||
           d->glyph_offset > ctx->storage.dyn_glyph_capacity ||
           d->count > ctx->storage.dyn_glyph_capacity - d->glyph_offset) {
            return;
        }
        const vk_gui_dyn_glyph_t *base = &ctx->storage.dyn_glyphs[d->glyph_offset];
        bool any = false;
        int32_t min_x = 0, min_y = 0, max_x = 0, max_y = 0;
        for(uint32_t g = 0u; g < d->count; g++) {
            if(base[g].glyph >= ctx->glyph_count) continue;
            const vk_gui_glyph_t *gl = &ctx->glyphs[base[g].glyph];
            if(gl->w == 0u || gl->h == 0u) continue;
            int32_t gx0 = base[g].x, gy0 = base[g].y;
            int32_t gx1 = gx0 + (int32_t)gl->w, gy1 = gy0 + (int32_t)gl->h;
            if(!any) { min_x = gx0; min_y = gy0; max_x = gx1; max_y = gy1; any = true; }
            else {
                if(gx0 < min_x) min_x = gx0;
                if(gy0 < min_y) min_y = gy0;
                if(gx1 > max_x) max_x = gx1;
                if(gy1 > max_y) max_y = gy1;
            }
        }
        if(any) {
            int32_t lh = (int32_t)ctx->assets[d->font_asset].w;
            vk_gui_scene_expand_dyn_extents(ctx, node, d->width, lh,
                                            min_x, min_y, max_x, max_y, bounds);
        }
    }
    else if(n->glyph_count > 0u &&
            n->glyph_run <= ctx->h->glyph_run_count &&
            n->glyph_count <= ctx->h->glyph_run_count - n->glyph_run) {
        bool any = false;
        int32_t min_x = 0, min_y = 0, max_x = 0, max_y = 0;
        for(uint32_t g = 0u; g < n->glyph_count; g++) {
            const vk_gui_glyph_run_t *r = &ctx->runs[n->glyph_run + g];
            if(r->glyph >= ctx->glyph_count) continue;
            const vk_gui_glyph_t *gl = &ctx->glyphs[r->glyph];
            if(gl->w == 0u || gl->h == 0u) continue;
            int32_t gx0 = r->x, gy0 = r->y;
            int32_t gx1 = gx0 + (int32_t)gl->w, gy1 = gy0 + (int32_t)gl->h;
            if(!any) { min_x = gx0; min_y = gy0; max_x = gx1; max_y = gy1; any = true; }
            else {
                if(gx0 < min_x) min_x = gx0;
                if(gy0 < min_y) min_y = gy0;
                if(gx1 > max_x) max_x = gx1;
                if(gy1 > max_y) max_y = gy1;
            }
        }
        if(any) {
            int32_t bx = bounds->x, by = bounds->y;
            vk_gui_rect_union_xy(bounds, (int64_t)bx + min_x, (int64_t)by + min_y,
                                 (int64_t)bx + max_x, (int64_t)by + max_y);
        }
    }
}

static vk_gui_rect_t vk_gui_node_box(const vk_gui_ctx_t *ctx, uint32_t node)
{
    uint32_t dyn_chain[VK_GUI_DYN_MAX_DEPTH];
    uint32_t dyn_count = 0u;
    uint32_t anchor = vk_gui_collect_dyn_chain(ctx, node, dyn_chain, &dyn_count);

    int64_t x = 0, y = 0;
    int32_t width = 0, height = 0;

    if(anchor != VK_GUI_NONE32) {
        vk_gui_node_t an_layout;
        const vk_gui_node_t *an = vk_gui_node_layout(ctx, anchor, &an_layout);
        x = an->x;
        y = an->y;
        width = (int32_t)an->w;
        height = (int32_t)an->h;
        for(uint32_t i = 0; i < ctx->override_count; i++) {
            const vk_gui_node_override_t *entry = &ctx->storage.overrides[i];
            if(entry->node > anchor) break;
            if(!vk_gui_node_is_descendant(ctx, entry->node, anchor)) continue;
            x += entry->properties.offset_x;
            y += entry->properties.offset_y;
            if(entry->node != node) {
                x += entry->children.offset_x;
                y += entry->children.offset_y;
            }
            else {
                if(entry->properties.width_enabled) width = entry->properties.width;
                if(entry->properties.height_enabled) height = entry->properties.height;
            }
        }
    }

    for(uint32_t k = dyn_count; k-- > 0; ) {
        uint32_t d_idx = dyn_chain[k];
        const vk_gui_node_t *dn = vk_gui_node_get(ctx, d_idx);
        if(dn == NULL) break;
        x += dn->x;
        y += dn->y;
        if(d_idx == node) {
            width = (int32_t)dn->w;
            height = (int32_t)dn->h;
        }
        uint32_t ov_i = vk_gui_override_index(ctx, d_idx);
        if(ov_i != VK_GUI_NONE32) {
            const vk_gui_node_override_t *entry = &ctx->storage.overrides[ov_i];
            x += entry->properties.offset_x;
            y += entry->properties.offset_y;
            if(d_idx != node) {
                x += entry->children.offset_x;
                y += entry->children.offset_y;
            }
            else {
                if(entry->properties.width_enabled) width = entry->properties.width;
                if(entry->properties.height_enabled) height = entry->properties.height;
            }
        }
    }

    return (vk_gui_rect_t){vk_gui_draw_coordinate(x), vk_gui_draw_coordinate(y),
                           width, height};
}

static vk_gui_rect_t vk_gui_node_bounds(const vk_gui_ctx_t *ctx, uint32_t node)
{
    vk_gui_rect_t r = vk_gui_node_box(ctx, node);
    vk_gui_scene_expand_text_bounds(ctx, node, &r);
    return r;
}

bool vk_gui_scene_node_box(const vk_gui_ctx_t *ctx, uint32_t node, vk_gui_rect_t *out)
{
    if(ctx == NULL || out == NULL || vk_gui_node_get(ctx, node) == NULL) return false;
    *out = vk_gui_node_box(ctx, node);
    return true;
}

bool vk_gui_scene_node_bounds(const vk_gui_ctx_t *ctx, uint32_t node, vk_gui_rect_t *out)
{
    if(ctx == NULL || out == NULL || vk_gui_node_get(ctx, node) == NULL) return false;
    *out = vk_gui_node_bounds(ctx, node);
    return true;
}

static vk_gui_rect_t vk_gui_rect_union(const vk_gui_rect_t *a, const vk_gui_rect_t *b)
{
    int64_t ax2 = (int64_t)a->x + a->w, ay2 = (int64_t)a->y + a->h;
    int64_t bx2 = (int64_t)b->x + b->w, by2 = (int64_t)b->y + b->h;
    int64_t l = a->x < b->x ? a->x : b->x;
    int64_t t = a->y < b->y ? a->y : b->y;
    int64_t r = ax2 > bx2 ? ax2 : bx2;
    int64_t bot = ay2 > by2 ? ay2 : by2;
    return (vk_gui_rect_t){vk_gui_draw_coordinate(l), vk_gui_draw_coordinate(t),
                          (int32_t)(r - l), (int32_t)(bot - t)};
}

static vk_gui_rect_t vk_gui_subtree_bounds(const vk_gui_ctx_t *ctx, uint32_t node)
{
    vk_gui_rect_t bounds = vk_gui_node_bounds(ctx, node);
    bool have = bounds.w > 0 && bounds.h > 0;

    if(!vk_gui_node_is_dynamic(ctx, node)) {
        uint32_t last = node + ctx->nodes[node].subtree;
        for(uint32_t i = node + 1u; i < last; i++) {
            vk_gui_rect_t child = vk_gui_node_bounds(ctx, i);
            if(child.w <= 0 || child.h <= 0) continue;
            bounds = have ? vk_gui_rect_union(&bounds, &child) : child;
            have = true;
        }
    }

    if(ctx->dyn_node_count > 0u && ctx->storage.dyn_nodes != NULL) {
        for(uint32_t s = 0; s < ctx->storage.dyn_node_capacity; s++) {
            if(!ctx->storage.dyn_nodes[s].used) continue;
            uint32_t d_idx = ctx->h->node_count + s;
            if(d_idx == node || !vk_gui_node_is_descendant(ctx, node, d_idx)) continue;
            vk_gui_rect_t child = vk_gui_node_bounds(ctx, d_idx);
            if(child.w <= 0 || child.h <= 0) continue;
            bounds = have ? vk_gui_rect_union(&bounds, &child) : child;
            have = true;
        }
    }

    return have ? bounds : (vk_gui_rect_t){0};
}

bool vk_gui_scene_subtree_bounds(const vk_gui_ctx_t *ctx, uint32_t node, vk_gui_rect_t *out)
{
    if(ctx == NULL || out == NULL || vk_gui_node_get(ctx, node) == NULL) return false;
    *out = vk_gui_subtree_bounds(ctx, node);
    return true;
}

static void vk_gui_mark_change(vk_gui_ctx_t *ctx, uint32_t node, const vk_gui_rect_t *before)
{
    vk_gui_rect_t after = vk_gui_subtree_bounds(ctx, node);
    vk_gui_repaint_add(ctx, before);
    vk_gui_repaint_add(ctx, &after);
}

static void vk_gui_intersect(vk_gui_rect_t *rect, const vk_gui_rect_t *other)
{
    int64_t right = (int64_t)rect->x + rect->w;
    int64_t bottom = (int64_t)rect->y + rect->h;
    int64_t other_right = (int64_t)other->x + other->w;
    int64_t other_bottom = (int64_t)other->y + other->h;
    if(other_right < right) right = other_right;
    if(other_bottom < bottom) bottom = other_bottom;
    if(other->x > rect->x) rect->x = other->x;
    if(other->y > rect->y) rect->y = other->y;
    rect->w = right > rect->x ? (int32_t)(right - rect->x) : 0;
    rect->h = bottom > rect->y ? (int32_t)(bottom - rect->y) : 0;
}

static void vk_gui_apply_override_clip(vk_gui_rect_t *dst_clip, int64_t ex, int64_t ey,
                                       int32_t ew, int32_t eh,
                                       const vk_gui_node_override_t *entry, bool is_self)
{
    const vk_gui_node_properties_t *p = &entry->properties;
    bool clip_children = entry->children.clip_to_parent && !is_self;
    if(!clip_children && !p->clip_enabled) return;

    vk_gui_rect_t clip = {
        vk_gui_draw_coordinate(ex),
        vk_gui_draw_coordinate(ey),
        ew,
        eh
    };
    if(clip_children) vk_gui_intersect(dst_clip, &clip);
    if(p->clip_enabled) {
        clip.x = vk_gui_draw_coordinate((int64_t)clip.x + p->clip_x);
        clip.y = vk_gui_draw_coordinate((int64_t)clip.y + p->clip_y);
        clip.w = p->clip_width;
        clip.h = p->clip_height;
        vk_gui_intersect(dst_clip, &clip);
    }
}

bool vk_gui_node_get_geometry_in(const vk_gui_ctx_t *ctx, uint32_t node, const vk_gui_rect_t *viewport,
                             vk_gui_node_geometry_t *out)
{
    if(ctx == NULL || ctx->h == NULL || vk_gui_node_get(ctx, node) == NULL ||
       viewport == NULL || out == NULL || viewport->w < 0 || viewport->h < 0) {
        return false;
    }

    uint32_t dyn_chain[VK_GUI_DYN_MAX_DEPTH];
    uint32_t dyn_count = 0u;
    uint32_t anchor = vk_gui_collect_dyn_chain(ctx, node, dyn_chain, &dyn_count);

    int64_t ox = 0, oy = 0;
    int32_t width = 0, height = 0;
    out->clip = *viewport;
    out->visible = true;
    out->width_overridden = false;
    out->height_overridden = false;
    out->hit_disabled = false;

    if(anchor != VK_GUI_NONE32) {
        vk_gui_node_t an_layout;
        const vk_gui_node_t *an = vk_gui_node_layout(ctx, anchor, &an_layout);
        width = (int32_t)an->w;
        height = (int32_t)an->h;

        for(uint32_t i = 0; i < ctx->override_count; i++) {
            const vk_gui_node_override_t *entry = &ctx->storage.overrides[i];
            if(entry->node > anchor) break;
            if(!vk_gui_node_is_descendant(ctx, entry->node, anchor)) continue;

            const vk_gui_node_properties_t *p = &entry->properties;
            vk_gui_node_t en_layout;
            const vk_gui_node_t *en = vk_gui_node_layout(ctx, entry->node, &en_layout);
            if(p->hidden) out->visible = false;
            if(p->hit_disabled) out->hit_disabled = true;

            int64_t ex = (int64_t)en->x + ox + p->offset_x;
            int64_t ey = (int64_t)en->y + oy + p->offset_y;
            int32_t ew = p->width_enabled ? p->width : (int32_t)en->w;
            int32_t eh = p->height_enabled ? p->height : (int32_t)en->h;
            bool is_self = (entry->node == node);
            if(is_self && p->width_enabled) {
                out->width_overridden = true;
                width = p->width;
            }
            if(is_self && p->height_enabled) {
                out->height_overridden = true;
                height = p->height;
            }
            vk_gui_apply_override_clip(&out->clip, ex, ey, ew, eh, entry, is_self);

            ox += p->offset_x;
            oy += p->offset_y;
            if(!is_self) {
                ox += entry->children.offset_x;
                oy += entry->children.offset_y;
            }
        }
        ox += an->x;
        oy += an->y;
    }

    for(uint32_t k = dyn_count; k-- > 0; ) {
        uint32_t d_idx = dyn_chain[k];
        const vk_gui_node_t *dn = vk_gui_node_get(ctx, d_idx);
        if(dn == NULL) return false;
        ox += dn->x;
        oy += dn->y;
        bool is_self = (d_idx == node);
        if(is_self) {
            width = (int32_t)dn->w;
            height = (int32_t)dn->h;
        }
        uint32_t ov_i = vk_gui_override_index(ctx, d_idx);
        if(ov_i != VK_GUI_NONE32) {
            const vk_gui_node_override_t *entry = &ctx->storage.overrides[ov_i];
            const vk_gui_node_properties_t *p = &entry->properties;
            if(p->hidden) out->visible = false;
            if(p->hit_disabled) out->hit_disabled = true;

            int64_t ex = ox + p->offset_x;
            int64_t ey = oy + p->offset_y;
            int32_t ew = p->width_enabled ? p->width : (int32_t)dn->w;
            int32_t eh = p->height_enabled ? p->height : (int32_t)dn->h;
            if(is_self && p->width_enabled) {
                out->width_overridden = true;
                width = p->width;
            }
            if(is_self && p->height_enabled) {
                out->height_overridden = true;
                height = p->height;
            }
            vk_gui_apply_override_clip(&out->clip, ex, ey, ew, eh, entry, is_self);

            ox += p->offset_x;
            oy += p->offset_y;
            if(!is_self) {
                ox += entry->children.offset_x;
                oy += entry->children.offset_y;
            }
        }
    }

    out->bounds = (vk_gui_rect_t){
        vk_gui_draw_coordinate(ox),
        vk_gui_draw_coordinate(oy),
        width,
        height
    };
    return true;
}

/* Layout and axis are chosen by the compiler. Only collapse the slots of
 * hidden children. A fixed container keeps its background and hit bounds. */
static bool vk_gui_reflow_extent(const vk_gui_node_t *node, vk_gui_node_properties_t *props,
                                 int32_t delta)
{
    if(node->flags & VK_GUI_NODE_FLAG_REFLOW_FIXED) return false;
    bool row = (node->flags & VK_GUI_NODE_FLAG_REFLOW_ROW) != 0u;
    bool *enabled = row ? &props->width_enabled : &props->height_enabled;
    int32_t *extent = row ? &props->width : &props->height;
    int32_t want = (int32_t)(row ? node->w : node->h) + delta;
    if(want < 0) want = 0;
    if(*enabled == (delta != 0) && (delta == 0 || *extent == want)) return false;
    *enabled = delta != 0;
    *extent = want;
    return true;
}

/* One fixed-axis container, one direct child. The compiler proves symmetric
 * insets for center, and a constant trailing inset for end. Recompute from
 * base boxes so multiple height writers never accumulate rounding drift. */
static void vk_gui_align_child(vk_gui_ctx_t *ctx, uint32_t container, uint32_t flags)
{
    vk_gui_node_t outer_layout, inner_layout;
    const vk_gui_node_t *outer = vk_gui_node_layout(ctx, container, &outer_layout);
    const vk_gui_node_t *inner = vk_gui_node_layout(ctx, container + 1u, &inner_layout);
    vk_gui_node_properties_t props;
    int32_t height = (int32_t)outer->h;
    if(vk_gui_node_get_properties(ctx, container, &props) && props.height_enabled)
        height = props.height;
    if(!vk_gui_node_get_properties(ctx, container + 1u, &props)) memset(&props, 0, sizeof(props));
    int32_t child_height = props.height_enabled ? props.height : (int32_t)inner->h;
    int32_t gap = height - child_height;
    int64_t offset = (flags & VK_GUI_NODE_FLAG_REFLOW_CENTER)
        ? (int64_t)(gap > 0 ? (gap + 1) / 2 : gap / 2) + outer->y - inner->y
        : (int64_t)gap - outer->h + inner->h;
    if(offset != props.offset_y && offset >= INT16_MIN && offset <= INT16_MAX) {
        props.offset_y = (int16_t)offset;
        (void)vk_gui_node_set_properties(ctx, container + 1u, &props);
    }
}

static int32_t vk_gui_reflow_children(vk_gui_ctx_t *ctx, uint32_t container)
{
    const vk_gui_node_t *p = &ctx->nodes[container];
    uint32_t end = container + (p->subtree > 0u ? p->subtree : 1u);
    if(end > ctx->h->node_count) end = ctx->h->node_count;
    bool row = (p->flags & VK_GUI_NODE_FLAG_REFLOW_ROW) != 0u;
    int32_t shift = 0;
    for(uint32_t c = container + 1u; c < end; ) {
        vk_gui_node_t cn_layout;
        const vk_gui_node_t *cn = vk_gui_node_layout(ctx, c, &cn_layout);
        uint32_t next = c + (cn->subtree > 0u ? cn->subtree : 1u);
        vk_gui_node_properties_t cp;
        if(!vk_gui_node_get_properties(ctx, c, &cp)) memset(&cp, 0, sizeof(cp));
        if(cp.hidden) {
            int32_t slot = (int32_t)(row ? cn->w : cn->h);
            if(next < end) {
                vk_gui_node_t next_layout;
                const vk_gui_node_t *after=vk_gui_node_layout(ctx,next,&next_layout);
                int32_t gap = row ? after->x - cn->x : after->y - cn->y;
                if(gap > 0) slot = gap;
            }
            shift -= slot;
        } else {
            int16_t *offset = row ? &cp.offset_x : &cp.offset_y;
            bool changed = *offset != (int16_t)shift;
            *offset = (int16_t)shift;
            if(row && cp.width_enabled) shift += cp.width - (int32_t)cn->w;
            if(!row && cp.height_enabled) shift += cp.height - (int32_t)cn->h;
            if(changed) (void)vk_gui_node_set_properties(ctx, c, &cp);
        }
        c = next;
    }
    return shift;
}

uint32_t vk_gui_reflow_root(const vk_gui_ctx_t *ctx, uint32_t node)
{
    if(ctx == NULL || ctx->h == NULL || node >= ctx->h->node_count) return VK_GUI_NONE32;
    uint32_t top_reflow = VK_GUI_NONE32;
    uint32_t cur = vk_gui_node_parent(ctx, node);
    while(cur != VK_GUI_NONE32 && cur < ctx->h->node_count) {
        if((ctx->nodes[cur].flags & VK_GUI_NODE_FLAG_AUTO_REFLOW) != 0u) {
            top_reflow = cur;
        }
        cur = vk_gui_node_parent(ctx, cur);
    }
    return top_reflow;
}

void vk_gui_reflow_from(vk_gui_ctx_t *ctx, uint32_t top_reflow)
{
    if(ctx && ctx->h && top_reflow < ctx->h->node_count &&
       (ctx->nodes[top_reflow].flags & VK_GUI_NODE_FLAG_AUTO_REFLOW)) {
        /* The edited node and every shifted/resized branch already invalidate
         * their old and new bounds via vk_gui_node_set_properties. The layout
         * root is a traversal boundary, not necessarily a changed surface. */
        /* Reverse preorder is child-before-parent for every subtree. The
         * validated extent bounds the loop without recursion or a depth cap. */
        uint32_t end = top_reflow + ctx->nodes[top_reflow].subtree;
        for(uint32_t i=end;i>top_reflow;) {
            --i;
            if(!(ctx->nodes[i].flags & VK_GUI_NODE_FLAG_AUTO_REFLOW)) continue;
            uint32_t align = ctx->nodes[i].flags & (VK_GUI_NODE_FLAG_REFLOW_CENTER | VK_GUI_NODE_FLAG_REFLOW_END);
            if(align) {
                if(ctx->nodes[i].subtree > 1u && i + 1u < end) vk_gui_align_child(ctx, i, align);
                continue;
            }
            int32_t delta=vk_gui_reflow_children(ctx,i);
            vk_gui_node_properties_t tp;
            if(!vk_gui_node_get_properties(ctx,i,&tp)) memset(&tp,0,sizeof(tp));
            vk_gui_node_t scratch;
            if(vk_gui_reflow_extent(vk_gui_node_layout(ctx,i,&scratch),&tp,delta))
                (void)vk_gui_node_set_properties(ctx,i,&tp);
        }
    }
}

void vk_gui_reflow_ancestors(vk_gui_ctx_t *ctx, uint32_t node)
{
    vk_gui_reflow_from(ctx, vk_gui_reflow_root(ctx, node));
}
