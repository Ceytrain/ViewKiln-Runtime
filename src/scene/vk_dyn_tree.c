#include <string.h>
#include "vk_scene_internal.h"

static vk_gui_dyn_node_t *vk_gui_dyn_slot_ptr(const vk_gui_ctx_t *ctx, uint32_t node)
{
    if(ctx == NULL || ctx->h == NULL || ctx->storage.dyn_nodes == NULL) return NULL;
    if(node < ctx->h->node_count) return NULL;
    uint32_t slot = node - ctx->h->node_count;
    if(slot >= ctx->storage.dyn_node_capacity) return NULL;
    vk_gui_dyn_node_t *d = &ctx->storage.dyn_nodes[slot];
    return d->used ? d : NULL;
}

static uint32_t vk_gui_dyn_find_head(const vk_gui_ctx_t *ctx, uint32_t parent)
{
    if(ctx == NULL || ctx->h == NULL) return VK_GUI_NONE32;
    const vk_gui_dyn_node_t *pd = vk_gui_dyn_slot_ptr(ctx, parent);
    if(pd != NULL) return pd->first_child;
    if(parent >= ctx->h->node_count || ctx->dyn_node_count == 0u ||
       ctx->storage.dyn_nodes == NULL) {
        return VK_GUI_NONE32;
    }
    for(uint32_t s = 0; s < ctx->storage.dyn_node_capacity; s++) {
        const vk_gui_dyn_node_t *d = &ctx->storage.dyn_nodes[s];
        if(d->used && d->parent == parent && d->prev_sibling == VK_GUI_NONE32) {
            return ctx->h->node_count + s;
        }
    }
    return VK_GUI_NONE32;
}

const vk_gui_node_t *vk_gui_node_get(const vk_gui_ctx_t *ctx, uint32_t node)
{
    if(ctx == NULL || ctx->h == NULL) return NULL;
    if(node < ctx->h->node_count) return &ctx->nodes[node];
    const vk_gui_dyn_node_t *d = vk_gui_dyn_slot_ptr(ctx, node);
    return d != NULL ? &d->node : NULL;
}

bool vk_gui_node_is_dynamic(const vk_gui_ctx_t *ctx, uint32_t node)
{
    return vk_gui_dyn_slot_ptr(ctx, node) != NULL;
}

uint32_t vk_gui_node_capacity(const vk_gui_ctx_t *ctx)
{
    if(ctx == NULL || ctx->h == NULL) return 0u;
    uint64_t cap = (uint64_t)ctx->h->node_count + ctx->storage.dyn_node_capacity;
    return cap <= UINT32_MAX ? (uint32_t)cap : UINT32_MAX;
}

uint32_t vk_gui_node_dynamic_count(const vk_gui_ctx_t *ctx)
{
    return (ctx != NULL && ctx->h != NULL) ? ctx->dyn_node_count : 0u;
}

uint32_t vk_gui_node_first_child(const vk_gui_ctx_t *ctx, uint32_t parent)
{
    if(vk_gui_node_get(ctx, parent) == NULL) return VK_GUI_NONE32;
    const vk_gui_dyn_node_t *pd = vk_gui_dyn_slot_ptr(ctx, parent);
    if(pd != NULL) return pd->first_child;
    if(ctx->nodes[parent].subtree > 1u && parent + 1u < ctx->h->node_count) {
        return parent + 1u;
    }
    return vk_gui_dyn_find_head(ctx, parent);
}

uint32_t vk_gui_node_next_sibling(const vk_gui_ctx_t *ctx, uint32_t node)
{
    if(ctx == NULL || ctx->h == NULL) return VK_GUI_NONE32;
    const vk_gui_dyn_node_t *d = vk_gui_dyn_slot_ptr(ctx, node);
    if(d != NULL) return d->next_sibling;
    if(node >= ctx->h->node_count) return VK_GUI_NONE32;

    uint32_t p = vk_gui_node_parent(ctx, node);
    if(p == VK_GUI_NONE32) return VK_GUI_NONE32;
    uint32_t next_st = node + ctx->nodes[node].subtree;
    uint32_t p_end = p + ctx->nodes[p].subtree;
    return next_st < p_end ? next_st : vk_gui_dyn_find_head(ctx, p);
}

bool vk_gui_node_is_descendant(const vk_gui_ctx_t *ctx, uint32_t root, uint32_t node)
{
#if VK_ENABLE_FRAME_PLAN
    if(ctx && root < ctx->indexed_nodes && node < ctx->indexed_nodes)
        return node >= root && node - root < vk_gui_static_span(ctx, root);
#endif
    if(vk_gui_node_get(ctx, root) == NULL || vk_gui_node_get(ctx, node) == NULL) {
        return false;
    }
    if(!vk_gui_node_is_dynamic(ctx, root)) {
        uint32_t cur = node;
        if(cur >= ctx->h->node_count) {
            for(uint32_t step = 0; step <= VK_GUI_DYN_MAX_DEPTH; step++) {
                const vk_gui_dyn_node_t *d = vk_gui_dyn_slot_ptr(ctx, cur);
                if(d == NULL) return false;
                cur = d->parent;
                if(cur < ctx->h->node_count) break;
            }
            if(cur >= ctx->h->node_count) return false;
        }
        return cur >= root && cur - root < ctx->nodes[root].subtree;
    }

    if(node < ctx->h->node_count) return false;
    uint32_t cur = node;
    for(uint32_t step = 0; step <= VK_GUI_DYN_MAX_DEPTH; step++) {
        if(cur == root) return true;
        const vk_gui_dyn_node_t *d = vk_gui_dyn_slot_ptr(ctx, cur);
        if(d == NULL || d->parent == VK_GUI_NONE32 || d->parent < ctx->h->node_count) {
            return false;
        }
        cur = d->parent;
    }
    return false;
}

static uint32_t vk_gui_dyn_depth_from(const vk_gui_ctx_t *ctx, uint32_t node)
{
    if(ctx == NULL || ctx->h == NULL) return VK_GUI_DYN_MAX_DEPTH + 1u;
    if(node < ctx->h->node_count) return 0u;
    uint32_t depth = 0u;
    uint32_t cur = node;
    while(depth <= VK_GUI_DYN_MAX_DEPTH) {
        const vk_gui_dyn_node_t *d = vk_gui_dyn_slot_ptr(ctx, cur);
        if(d == NULL) return VK_GUI_DYN_MAX_DEPTH + 1u;
        depth++;
        cur = d->parent;
        if(cur < ctx->h->node_count) return depth;
    }
    return VK_GUI_DYN_MAX_DEPTH + 1u;
}

static uint32_t vk_gui_dyn_subtree_depth(const vk_gui_ctx_t *ctx, uint32_t root)
{
    uint32_t stack[VK_GUI_DYN_MAX_DEPTH];
    uint32_t sp = 0u;
    uint32_t max_depth = 1u;
    uint32_t cur = root;

    for(;;) {
        if(sp + 1u > max_depth) max_depth = sp + 1u;
        const vk_gui_dyn_node_t *d = vk_gui_dyn_slot_ptr(ctx, cur);
        if(d != NULL && d->first_child != VK_GUI_NONE32) {
            if(sp >= VK_GUI_DYN_MAX_DEPTH) return VK_GUI_DYN_MAX_DEPTH + 1u;
            stack[sp++] = cur;
            cur = d->first_child;
            continue;
        }
        while(sp > 0u) {
            if(cur == root) return max_depth;
            const vk_gui_dyn_node_t *cd = vk_gui_dyn_slot_ptr(ctx, cur);
            if(cd != NULL && cd->next_sibling != VK_GUI_NONE32) {
                cur = cd->next_sibling;
                break;
            }
            cur = stack[--sp];
        }
        if(sp == 0u && cur == root) break;
    }
    return max_depth;
}

static void vk_gui_dyn_attach(vk_gui_ctx_t *ctx, uint32_t parent,
                              uint32_t before_sibling, uint32_t node_idx)
{
    vk_gui_dyn_node_t *d = vk_gui_dyn_slot_ptr(ctx, node_idx);
    if(d == NULL) return;

    vk_gui_dyn_node_t *pd = vk_gui_dyn_slot_ptr(ctx, parent);
    uint32_t head = pd != NULL ? pd->first_child : vk_gui_dyn_find_head(ctx, parent);
    d->parent = parent;

    if(head == VK_GUI_NONE32) {
        d->prev_sibling = VK_GUI_NONE32;
        d->next_sibling = VK_GUI_NONE32;
        if(pd != NULL) pd->first_child = node_idx;
        return;
    }

    if(before_sibling != VK_GUI_NONE32) {
        vk_gui_dyn_node_t *bd = vk_gui_dyn_slot_ptr(ctx, before_sibling);
        if(bd != NULL) {
            uint32_t prev = bd->prev_sibling;
            d->prev_sibling = prev;
            d->next_sibling = before_sibling;
            bd->prev_sibling = node_idx;
            if(prev != VK_GUI_NONE32) {
                vk_gui_dyn_node_t *prev_d = vk_gui_dyn_slot_ptr(ctx, prev);
                if(prev_d != NULL) prev_d->next_sibling = node_idx;
            }
            else if(pd != NULL) {
                pd->first_child = node_idx;
            }
            return;
        }
    }

    uint32_t tail = head;
    for(uint32_t guard = 0; guard < ctx->storage.dyn_node_capacity; guard++) {
        vk_gui_dyn_node_t *td = vk_gui_dyn_slot_ptr(ctx, tail);
        if(td == NULL) break;
        if(td->next_sibling == VK_GUI_NONE32) {
            td->next_sibling = node_idx;
            d->prev_sibling = tail;
            d->next_sibling = VK_GUI_NONE32;
            return;
        }
        tail = td->next_sibling;
    }
}

static void vk_gui_dyn_detach(vk_gui_ctx_t *ctx, uint32_t node_idx)
{
    vk_gui_dyn_node_t *d = vk_gui_dyn_slot_ptr(ctx, node_idx);
    if(d == NULL) return;

    uint32_t prev = d->prev_sibling;
    uint32_t next = d->next_sibling;
    if(prev != VK_GUI_NONE32) {
        vk_gui_dyn_node_t *prev_d = vk_gui_dyn_slot_ptr(ctx, prev);
        if(prev_d != NULL) prev_d->next_sibling = next;
    }
    else {
        vk_gui_dyn_node_t *pd = vk_gui_dyn_slot_ptr(ctx, d->parent);
        if(pd != NULL && pd->first_child == node_idx) {
            pd->first_child = next;
        }
    }
    if(next != VK_GUI_NONE32) {
        vk_gui_dyn_node_t *next_d = vk_gui_dyn_slot_ptr(ctx, next);
        if(next_d != NULL) next_d->prev_sibling = prev;
    }
    d->parent = VK_GUI_NONE32;
    d->prev_sibling = VK_GUI_NONE32;
    d->next_sibling = VK_GUI_NONE32;
}

static uint32_t vk_gui_dyn_str_count(const vk_gui_ctx_t *ctx)
{
    uint32_t sec_size = ctx->h->sec[VK_GUI_SEC_STRINGS].size;
    if(sec_size < ctx->h->string_size) return 0u;
    return (sec_size - ctx->h->string_size) / (uint32_t)sizeof(vk_gui_str_t);
}

static bool vk_gui_dyn_flags_valid(const vk_gui_ctx_t *ctx, uint32_t flags, uint32_t text)
{
    uint32_t allowed = VK_GUI_NODE_FLAG_HIT | VK_GUI_NODE_FLAG_DYNAMIC |
                       VK_GUI_NODE_FLAG_SCROLL | VK_GUI_NODE_FLAG_FOCUSABLE |
                       VK_GUI_NODE_FLAG_CLIP | VK_GUI_NODE_FLAG_SCROLL_X |
                       VK_GUI_NODE_FLAG_SCROLL_BOUNCE | VK_GUI_NODE_FLAG_SCROLL_LOOP |
                       VK_GUI_NODE_FLAG_SCROLL_THUMB | VK_GUI_NODE_FLAG_ELLIPSIS |
                       VK_GUI_NODE_FLAG_MULTILINE | VK_GUI_NODE_FLAG_INIT_HIDDEN |
                       VK_GUI_NODE_FLAG_INIT_CHECKED | VK_GUI_NODE_FLAG_AUTO_REFLOW |
                       VK_GUI_NODE_FMT_MASK;
    if((flags & ~allowed) != 0u) return false;
    if(flags & VK_GUI_NODE_FLAG_DYNAMIC) {
        uint32_t fmt = (flags & VK_GUI_NODE_FMT_MASK) >> VK_GUI_NODE_FMT_SHIFT;
        return fmt <= VK_GUI_FMT_BOOL && text != VK_GUI_NONE32;
    }
    if(text != VK_GUI_NONE32 && text >= vk_gui_dyn_str_count(ctx)) return false;
    return true;
}

static bool vk_gui_dyn_desc_valid(const vk_gui_ctx_t *ctx, const vk_gui_node_desc_t *desc)
{
    if(desc == NULL || desc->type > VK_GUI_NODE_IMAGE) return false;
    if(desc->w > INT32_MAX / 2 || desc->h > INT32_MAX / 2) return false;
    if(!vk_gui_dyn_flags_valid(ctx, desc->flags, desc->text)) return false;
    if(desc->visual != VK_GUI_NONE32 && desc->visual >= ctx->h->visual_count) return false;
    if(desc->glyph_count != 0u &&
       (desc->glyph_run > ctx->h->glyph_run_count ||
        desc->glyph_count > ctx->h->glyph_run_count - desc->glyph_run)) {
        return false;
    }
    return true;
}

static bool vk_gui_dyn_before_valid(const vk_gui_ctx_t *ctx, uint32_t parent, uint32_t before_sibling)
{
    if(before_sibling == VK_GUI_NONE32) return true;
    const vk_gui_dyn_node_t *bd = vk_gui_dyn_slot_ptr(ctx, before_sibling);
    return bd != NULL && bd->parent == parent;
}

static int32_t vk_gui_dyn_clamp_coord(int64_t value)
{
    if(value < INT32_MIN / 2) return INT32_MIN / 2;
    if(value > INT32_MAX / 2) return INT32_MAX / 2;
    return (int32_t)value;
}

static uint32_t vk_gui_dyn_next_gen(uint32_t gen)
{
    gen += 1u;
    return gen == 0u ? 1u : gen;
}

uint32_t vk_gui_node_create(vk_gui_ctx_t *ctx, uint32_t parent, uint32_t before_sibling,
                            const vk_gui_node_desc_t *desc)
{
    if(ctx == NULL || ctx->h == NULL || ctx->state != VK_GUI_STATE_MOUNTED) return VK_GUI_NONE32;
    if(vk_gui_node_get(ctx, parent) == NULL || !vk_gui_dyn_desc_valid(ctx, desc)) return VK_GUI_NONE32;
    if(!vk_gui_dyn_before_valid(ctx, parent, before_sibling)) return VK_GUI_NONE32;

    uint32_t pdepth = vk_gui_dyn_depth_from(ctx, parent);
    if(pdepth + 1u > VK_GUI_DYN_MAX_DEPTH) return VK_GUI_NONE32;

    if(ctx->storage.dyn_nodes == NULL || ctx->storage.dyn_node_capacity == 0u ||
       (uint64_t)ctx->h->node_count + ctx->storage.dyn_node_capacity >= VK_GUI_NONE32) {
        vk_gui_report_error(ctx, VK_GUI_E_TOOMANY, parent, 0u);
        return VK_GUI_NONE32;
    }

    uint32_t free_slot = VK_GUI_NONE32;
    for(uint32_t s = 0; s < ctx->storage.dyn_node_capacity; s++) {
        if(!ctx->storage.dyn_nodes[s].used) {
            free_slot = s;
            break;
        }
    }
    if(free_slot == VK_GUI_NONE32) {
        vk_gui_report_error(ctx, VK_GUI_E_TOOMANY, parent, 0u);
        return VK_GUI_NONE32;
    }

    uint32_t new_idx = ctx->h->node_count + free_slot;
    vk_gui_dyn_node_t *d = &ctx->storage.dyn_nodes[free_slot];
    d->node = (vk_gui_node_t){
        .type = desc->type,
        .flags = desc->flags,
        .x = desc->x,
        .y = desc->y,
        .w = desc->w,
        .h = desc->h,
        .state_off = desc->state_off,
        .subtree = 1u,
        .visual = desc->visual,
        .text = desc->text,
        .glyph_run = desc->glyph_run,
        .glyph_count = desc->glyph_count,
        .user_id = desc->user_id,
    };
    d->parent = VK_GUI_NONE32;
    d->first_child = VK_GUI_NONE32;
    d->next_sibling = VK_GUI_NONE32;
    d->prev_sibling = VK_GUI_NONE32;
    d->generation = vk_gui_dyn_next_gen(d->generation);
    d->used = true;

    vk_gui_dyn_attach(ctx, parent, before_sibling, new_idx);
    ctx->dyn_node_count++;
    ctx->dirty = true;
    vk_gui_repaint_node(ctx, new_idx);
    return new_idx;
}

typedef struct {
    uint32_t tmpl_end;
    uint32_t tmpl_idx;
    uint32_t dyn_idx;
} vk_gui_dyn_clone_frame_t;

uint32_t vk_gui_node_clone_subtree(vk_gui_ctx_t *ctx, uint32_t parent, uint32_t before_sibling,
                                   uint32_t template_root, int32_t local_x, int32_t local_y,
                                   uint32_t user_id_offset)
{
    if(ctx == NULL || ctx->h == NULL || ctx->state != VK_GUI_STATE_MOUNTED) return VK_GUI_NONE32;
    if(vk_gui_node_get(ctx, parent) == NULL) return VK_GUI_NONE32;
    if(!vk_gui_dyn_before_valid(ctx, parent, before_sibling)) return VK_GUI_NONE32;
    if(template_root >= ctx->h->node_count) return VK_GUI_NONE32;

    uint32_t count = ctx->nodes[template_root].subtree;
    if(count == 0u || (uint64_t)template_root + count > ctx->h->node_count) return VK_GUI_NONE32;

    if(ctx->storage.dyn_nodes == NULL || ctx->storage.dyn_node_capacity < count ||
       (uint64_t)ctx->h->node_count + ctx->storage.dyn_node_capacity >= VK_GUI_NONE32) {
        vk_gui_report_error(ctx, VK_GUI_E_TOOMANY, template_root, count);
        return VK_GUI_NONE32;
    }

    uint32_t free_slots = 0u;
    for(uint32_t s = 0; s < ctx->storage.dyn_node_capacity; s++) {
        if(!ctx->storage.dyn_nodes[s].used) {
            free_slots++;
            if(free_slots >= count) break;
        }
    }
    if(free_slots < count) {
        vk_gui_report_error(ctx, VK_GUI_E_TOOMANY, template_root, count);
        return VK_GUI_NONE32;
    }

    uint32_t pdepth = vk_gui_dyn_depth_from(ctx, parent);
    if(pdepth + 1u > VK_GUI_DYN_MAX_DEPTH) return VK_GUI_NONE32;

    uint32_t end_stack[VK_GUI_DYN_MAX_DEPTH];
    uint32_t sp = 0u;
    if(count > 1u) end_stack[sp++] = template_root + count;
    for(uint32_t i = template_root + 1u; i < template_root + count; i++) {
        while(sp > 0u && end_stack[sp - 1u] <= i) sp--;
        if(sp == 0u || pdepth + sp + 1u > VK_GUI_DYN_MAX_DEPTH) return VK_GUI_NONE32;
        uint32_t sub = ctx->nodes[i].subtree;
        if(sub == 0u || (uint64_t)i + sub > template_root + count) return VK_GUI_NONE32;
        if(sub > 1u) {
            if(sp >= VK_GUI_DYN_MAX_DEPTH) return VK_GUI_NONE32;
            end_stack[sp++] = i + sub;
        }
    }

    vk_gui_dyn_clone_frame_t stack[VK_GUI_DYN_MAX_DEPTH];
    sp = 0u;
    uint32_t slot_cursor = 0u;
    uint32_t cloned_root = VK_GUI_NONE32;

    for(uint32_t i = template_root; i < template_root + count; i++) {
        while(sp > 0u && stack[sp - 1u].tmpl_end <= i) sp--;
        while(slot_cursor < ctx->storage.dyn_node_capacity &&
              ctx->storage.dyn_nodes[slot_cursor].used) {
            slot_cursor++;
        }
        uint32_t new_idx = ctx->h->node_count + slot_cursor;
        vk_gui_dyn_node_t *d = &ctx->storage.dyn_nodes[slot_cursor];
        vk_gui_node_t src_layout;
        const vk_gui_node_t *src = vk_gui_node_layout(ctx, i, &src_layout);
        slot_cursor++;

        d->node = *src;
        d->node.subtree = 1u;
        if(i == template_root) {
            d->node.x = local_x;
            d->node.y = local_y;
        }
        else {
            vk_gui_node_t sp_node_layout;
            const vk_gui_node_t *sp_node = vk_gui_node_layout(ctx, stack[sp - 1u].tmpl_idx, &sp_node_layout);
            d->node.x = vk_gui_dyn_clamp_coord((int64_t)src->x - (int64_t)sp_node->x);
            d->node.y = vk_gui_dyn_clamp_coord((int64_t)src->y - (int64_t)sp_node->y);
        }
        if(src->user_id != 0u && (uint64_t)src->user_id + user_id_offset <= UINT32_MAX) {
            d->node.user_id = src->user_id + user_id_offset;
        }

        d->parent = VK_GUI_NONE32;
        d->first_child = VK_GUI_NONE32;
        d->next_sibling = VK_GUI_NONE32;
        d->prev_sibling = VK_GUI_NONE32;
        d->generation = vk_gui_dyn_next_gen(d->generation);
        d->used = true;
        ctx->dyn_node_count++;

        if(i == template_root) {
            cloned_root = new_idx;
            vk_gui_dyn_attach(ctx, parent, before_sibling, new_idx);
        }
        else {
            vk_gui_dyn_attach(ctx, stack[sp - 1u].dyn_idx, VK_GUI_NONE32, new_idx);
        }
        if(src->subtree > 1u) {
            stack[sp++] = (vk_gui_dyn_clone_frame_t){
                .tmpl_end = i + src->subtree,
                .tmpl_idx = i,
                .dyn_idx = new_idx,
            };
        }
    }

    ctx->dirty = true;
    vk_gui_repaint_node(ctx, cloned_root);
    return cloned_root;
}

bool vk_gui_node_destroy(vk_gui_ctx_t *ctx, uint32_t node)
{
    if(ctx == NULL || ctx->h == NULL || ctx->state != VK_GUI_STATE_MOUNTED ||
       !vk_gui_node_is_dynamic(ctx, node)) {
        return false;
    }

    vk_gui_rect_t old_bounds = {0};
    if(vk_gui_scene_subtree_bounds(ctx, node, &old_bounds)) {
        vk_gui_repaint_add(ctx, &old_bounds);
    }

    vk_gui_dyn_detach(ctx, node);

    uint32_t work = node;
    vk_gui_dyn_node_t *root_d = vk_gui_dyn_slot_ptr(ctx, work);
    if(root_d != NULL) root_d->next_sibling = VK_GUI_NONE32;

    while(work != VK_GUI_NONE32) {
        uint32_t cur = work;
        vk_gui_dyn_node_t *d = vk_gui_dyn_slot_ptr(ctx, cur);
        if(d == NULL) break;
        work = d->next_sibling;

        vk_gui_hook_nodes_leaving(ctx, cur, 1u);
        vk_gui_scene_clear_node_override(ctx, cur);
        if(vk_gui_asset_get_override(ctx, cur) != NULL) {
            vk_gui_asset_clear_override(ctx, cur);
        }

        uint32_t child = d->first_child;
        if(child != VK_GUI_NONE32) {
            uint32_t tail = child;
            for(uint32_t guard = 0; guard < ctx->storage.dyn_node_capacity; guard++) {
                vk_gui_dyn_node_t *td = vk_gui_dyn_slot_ptr(ctx, tail);
                if(td == NULL) break;
                if(td->next_sibling == VK_GUI_NONE32) {
                    td->next_sibling = work;
                    break;
                }
                tail = td->next_sibling;
            }
            work = child;
        }

        d->used = false;
        d->generation = vk_gui_dyn_next_gen(d->generation);
        d->parent = VK_GUI_NONE32;
        d->first_child = VK_GUI_NONE32;
        d->prev_sibling = VK_GUI_NONE32;
        d->next_sibling = VK_GUI_NONE32;
        if(ctx->dyn_node_count > 0u) ctx->dyn_node_count--;
    }

    ctx->dirty = true;
    return true;
}

bool vk_gui_node_set_rect(vk_gui_ctx_t *ctx, uint32_t node,
                          int32_t local_x, int32_t local_y, uint32_t w, uint32_t h)
{
    if(ctx == NULL || ctx->h == NULL || ctx->state != VK_GUI_STATE_MOUNTED) return false;
    vk_gui_dyn_node_t *d = vk_gui_dyn_slot_ptr(ctx, node);
    if(d == NULL || w > INT32_MAX / 2 || h > INT32_MAX / 2) return false;
    if(d->node.x == local_x && d->node.y == local_y && d->node.w == w && d->node.h == h) {
        return true;
    }

    vk_gui_rect_t before = {0};
    bool had_before = vk_gui_scene_subtree_bounds(ctx, node, &before);
    d->node.x = local_x;
    d->node.y = local_y;
    d->node.w = w;
    d->node.h = h;
    ctx->dirty = true;
    if(had_before) vk_gui_repaint_add(ctx, &before);
    vk_gui_repaint_node(ctx, node);
    return true;
}

bool vk_gui_node_set_visual(vk_gui_ctx_t *ctx, uint32_t node, uint32_t visual)
{
    if(ctx == NULL || ctx->h == NULL || ctx->state != VK_GUI_STATE_MOUNTED) return false;
    vk_gui_dyn_node_t *d = vk_gui_dyn_slot_ptr(ctx, node);
    if(d == NULL) return false;
    if(visual != VK_GUI_NONE32 && visual >= ctx->h->visual_count) return false;
    if(d->node.visual == visual) return true;
    d->node.visual = visual;
    ctx->dirty = true;
    vk_gui_repaint_node(ctx, node);
    return true;
}

bool vk_gui_node_set_flags(vk_gui_ctx_t *ctx, uint32_t node, uint32_t flags)
{
    if(ctx == NULL || ctx->h == NULL || ctx->state != VK_GUI_STATE_MOUNTED) return false;
    vk_gui_dyn_node_t *d = vk_gui_dyn_slot_ptr(ctx, node);
    if(d == NULL || !vk_gui_dyn_flags_valid(ctx, flags, d->node.text)) return false;
    if(d->node.flags == flags) return true;

    uint32_t changed = d->node.flags ^ flags;
    d->node.flags = flags;
    ctx->dirty = true;
    if(changed & (VK_GUI_NODE_FLAG_DYNAMIC | VK_GUI_NODE_FMT_MASK |
                  VK_GUI_NODE_FLAG_SCROLL | VK_GUI_NODE_FLAG_CLIP | VK_GUI_NODE_FLAG_SCROLL_X)) {
        vk_gui_repaint_node(ctx, node);
    }
    return true;
}

bool vk_gui_node_set_text_slot(vk_gui_ctx_t *ctx, uint32_t node, uint32_t slot, bool is_dynamic)
{
    if(ctx == NULL || ctx->h == NULL || ctx->state != VK_GUI_STATE_MOUNTED) return false;
    vk_gui_dyn_node_t *d = vk_gui_dyn_slot_ptr(ctx, node);
    if(d == NULL) return false;
    uint32_t new_flags = is_dynamic ? (d->node.flags | VK_GUI_NODE_FLAG_DYNAMIC)
                                    : (d->node.flags & ~VK_GUI_NODE_FLAG_DYNAMIC);
    if(!vk_gui_dyn_flags_valid(ctx, new_flags, slot)) return false;
    if(d->node.flags == new_flags && d->node.text == slot) return true;
    d->node.flags = new_flags;
    d->node.text = slot;
    ctx->dirty = true;
    vk_gui_repaint_node(ctx, node);
    return true;
}

bool vk_gui_node_reparent(vk_gui_ctx_t *ctx, uint32_t node,
                          uint32_t new_parent, uint32_t before_sibling)
{
    if(ctx == NULL || ctx->h == NULL || ctx->state != VK_GUI_STATE_MOUNTED) return false;
    vk_gui_dyn_node_t *d = vk_gui_dyn_slot_ptr(ctx, node);
    if(d == NULL || vk_gui_node_get(ctx, new_parent) == NULL) return false;
    if(vk_gui_node_is_descendant(ctx, node, new_parent)) return false;
    if(before_sibling == node || !vk_gui_dyn_before_valid(ctx, new_parent, before_sibling)) {
        return false;
    }

    uint32_t new_pdepth = vk_gui_dyn_depth_from(ctx, new_parent);
    uint32_t rel_depth = vk_gui_dyn_subtree_depth(ctx, node);
    if(new_pdepth > VK_GUI_DYN_MAX_DEPTH || rel_depth > VK_GUI_DYN_MAX_DEPTH ||
       new_pdepth + rel_depth > VK_GUI_DYN_MAX_DEPTH) {
        return false;
    }

    vk_gui_rect_t before = {0};
    bool had_before = vk_gui_scene_subtree_bounds(ctx, node, &before);
    vk_gui_dyn_detach(ctx, node);
    vk_gui_dyn_attach(ctx, new_parent, before_sibling, node);
    ctx->dirty = true;
    if(had_before) vk_gui_repaint_add(ctx, &before);
    vk_gui_repaint_node(ctx, node);
    return true;
}
