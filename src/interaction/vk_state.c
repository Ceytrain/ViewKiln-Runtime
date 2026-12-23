#include <string.h>
#include "viewkiln/asset/vk_policy_blob.h"
#include "vk_page_internal.h"
#include "vk_state_internal.h"
#include "../scene/vk_scene_internal.h"

static void vk_component_nodes_leaving(vk_gui_ctx_t *ctx, uint32_t first, uint32_t count, void *user)
{
    (void)ctx;
    vk_component_policy_t *policy = user;
    if(policy->focused_node != VK_GUI_NONE32 &&
       policy->focused_node >= first && policy->focused_node - first < count) {
        policy->focused_node = VK_GUI_NONE32;
    }
    if(policy->storage.state == NULL || first >= policy->storage.state_capacity) return;
    uint32_t avail = policy->storage.state_capacity - first;
    if(count > avail) count = avail;
    memset(policy->storage.state + first, VK_COMPONENT_ST_NORMAL,
           count * sizeof(*policy->storage.state));
}

static bool vk_component_apply_scroll(vk_gui_ctx_t *ctx, uint32_t node,
                                      int32_t offset_x, int32_t offset_y)
{
    const vk_gui_children_geometry_t geometry = {
        .offset_x = -offset_x,
        .offset_y = -offset_y,
        .clip_to_parent = true,
    };
    return vk_gui_node_set_children_geometry(ctx, node, &geometry);
}

#define VK_SCROLL_CLIP_MASK (VK_GUI_NODE_FLAG_CLIP | VK_GUI_NODE_FLAG_SCROLL | VK_GUI_NODE_FLAG_SCROLL_X)

static bool vk_scroll_clipped_by_inner_ancestor(const vk_gui_ctx_t *ctx,
                                                uint32_t scroll_node, uint32_t desc)
{
    uint32_t cur = vk_gui_node_parent(ctx, desc);
    uint32_t guard = 0u;
    while(cur != VK_GUI_NONE32 && cur != scroll_node && guard < 128u) {
        const vk_gui_node_t *n = vk_gui_node_get(ctx, cur);
        if(n == NULL) break;
        if((n->flags & VK_SCROLL_CLIP_MASK) != 0u) return true;
        cur = vk_gui_node_parent(ctx, cur);
        guard++;
    }
    return false;
}

static int32_t vk_scroll_max_over(uint32_t viewport)
{
    int64_t third = (int64_t)viewport / 3;
    if(third < 16) third = 16;
    if(third > 64) third = 64;
    return (int32_t)third;
}

static int32_t vk_scroll_apply_rubber_band(int32_t cur, int32_t delta, int32_t max_off, int32_t max_over)
{
    if(delta == 0) return cur;
    int64_t next = (int64_t)cur + (int64_t)delta;
    bool pushing_low = (cur <= 0 && delta < 0) || (cur > 0 && next < 0);
    bool pushing_high = (cur >= max_off && delta > 0) || (cur < max_off && next > max_off);

    if(pushing_low) {
        int64_t extra = cur < 0 ? (int64_t)delta : next;
        int64_t base = cur < 0 ? (int64_t)cur : 0;
        int64_t over = -base;
        int64_t rem = (int64_t)max_over - over;
        if(rem < 0) rem = 0;
        int64_t damped = (extra * rem) / ((int64_t)max_over * 2);
        if(damped == 0 && extra < 0 && rem > max_over / 4) damped = -1;
        next = base + damped;
        if(next < -(int64_t)max_over) next = -(int64_t)max_over;
    } else if(pushing_high) {
        int64_t extra = cur > max_off ? (int64_t)delta : (next - (int64_t)max_off);
        int64_t base = cur > max_off ? (int64_t)cur : (int64_t)max_off;
        int64_t over = base - (int64_t)max_off;
        int64_t rem = (int64_t)max_over - over;
        if(rem < 0) rem = 0;
        int64_t damped = (extra * rem) / ((int64_t)max_over * 2);
        if(damped == 0 && extra > 0 && rem > max_over / 4) damped = 1;
        next = base + damped;
        if(next > (int64_t)max_off + (int64_t)max_over) next = (int64_t)max_off + (int64_t)max_over;
    }
    if(next < INT32_MIN) next = INT32_MIN;
    if(next > INT32_MAX) next = INT32_MAX;
    return (int32_t)next;
}

static int32_t vk_scroll_spring_step(int32_t cur, int32_t target, uint32_t dt_ms)
{
    int64_t diff = (int64_t)target - (int64_t)cur;
    if(diff == 0 || dt_ms == 0u) return cur;
    uint32_t clamped_dt = dt_ms > 64u ? 64u : dt_ms;
    int64_t step = (diff * (int64_t)clamped_dt) / 72;
    if(step == 0) step = diff > 0 ? 1 : -1;
    if((diff > 0 && step >= diff) || (diff < 0 && step <= diff)) return target;
    return (int32_t)((int64_t)cur + step);
}

static int32_t vk_scroll_wrap_mod(int64_t val, int32_t period)
{
    if(period <= 0) return 0;
    int64_t p = (int64_t)period;
    int64_t m = val % p;
    if(m < 0) m += p;
    return (int32_t)m;
}

static void vk_scroll_compute_loop_periods(const vk_gui_ctx_t *ctx, uint32_t node,
                                           int32_t *out_period_x, int32_t *out_period_y)
{
    *out_period_x = 0;
    *out_period_y = 0;
    if(ctx == NULL || ctx->h == NULL || node >= ctx->h->node_count) return;
    vk_gui_node_t root_layout;
    const vk_gui_node_t *root = vk_gui_node_layout(ctx, node, &root_layout);
    uint32_t end = node + root->subtree;
    if(end > ctx->h->node_count) end = ctx->h->node_count;

    bool has_child = false;
    int64_t min_x = 0, max_x_end = 0, first_x_end = 0;
    int64_t min_y = 0, max_y_end = 0, first_y_end = 0;
    uint32_t child = node + 1u;
    while(child < end) {
        vk_gui_node_t c_layout;
        const vk_gui_node_t *c = vk_gui_node_layout(ctx, child, &c_layout);
        int64_t cx = c->x;
        int64_t cx_end = (int64_t)c->x + (int64_t)c->w;
        int64_t cy = c->y;
        int64_t cy_end = (int64_t)c->y + (int64_t)c->h;
        if(!has_child) {
            min_x = cx; max_x_end = cx_end; first_x_end = cx_end;
            min_y = cy; max_y_end = cy_end; first_y_end = cy_end;
            has_child = true;
        } else {
            if(cx < min_x) { min_x = cx; first_x_end = cx_end; }
            if(cx_end > max_x_end) max_x_end = cx_end;
            if(cy < min_y) { min_y = cy; first_y_end = cy_end; }
            if(cy_end > max_y_end) max_y_end = cy_end;
        }
        uint32_t sub = c->subtree;
        child += sub > 0u ? sub : 1u;
    }
    if(!has_child) return;

    int64_t next_x_start = INT64_MAX;
    int64_t next_y_start = INT64_MAX;
    child = node + 1u;
    while(child < end) {
        vk_gui_node_t c_layout;
        const vk_gui_node_t *c = vk_gui_node_layout(ctx, child, &c_layout);
        if((int64_t)c->x >= first_x_end && (int64_t)c->x < next_x_start) next_x_start = c->x;
        if((int64_t)c->y >= first_y_end && (int64_t)c->y < next_y_start) next_y_start = c->y;
        uint32_t sub = c->subtree;
        child += sub > 0u ? sub : 1u;
    }

    int64_t gap_x = (next_x_start != INT64_MAX && next_x_start > first_x_end) ? (next_x_start - first_x_end) : 0;
    int64_t gap_y = (next_y_start != INT64_MAX && next_y_start > first_y_end) ? (next_y_start - first_y_end) : 0;
    int64_t span_x = (max_x_end - min_x) + gap_x;
    int64_t span_y = (max_y_end - min_y) + gap_y;
    if(span_x > 0) {
        if(span_x < (int64_t)root->w) span_x = (int64_t)root->w;
        if(span_x > INT16_MAX) span_x = INT16_MAX;
        *out_period_x = (int32_t)span_x;
    }
    if(span_y > 0) {
        if(span_y < (int64_t)root->h) span_y = (int64_t)root->h;
        if(span_y > INT16_MAX) span_y = INT16_MAX;
        *out_period_y = (int32_t)span_y;
    }
}

static void vk_scroll_apply_loop_children(vk_gui_ctx_t *ctx, const vk_component_scroll_t *scroll,
                                          bool clear_only)
{
    if(ctx == NULL || ctx->h == NULL || scroll->first >= ctx->h->node_count) return;
    vk_gui_node_t root_layout;
    const vk_gui_node_t *root = vk_gui_node_layout(ctx, scroll->first, &root_layout);
    uint32_t end = scroll->first + root->subtree;
    if(end > ctx->h->node_count) end = ctx->h->node_count;

    uint32_t child = scroll->first + 1u;
    while(child < end) {
        vk_gui_node_t c_layout;
        const vk_gui_node_t *c = vk_gui_node_layout(ctx, child, &c_layout);
        int16_t want_ox = 0;
        int16_t want_oy = 0;
        if(!clear_only) {
            if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_X) != 0u && scroll->period_x > 0 &&
               scroll->period_x <= INT16_MAX) {
                int64_t vis_x = (int64_t)c->x - (int64_t)scroll->offset_x;
                if(vis_x + (int64_t)c->w <= (int64_t)root->x) {
                    want_ox = (int16_t)scroll->period_x;
                }
            }
            if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_Y) != 0u && scroll->period_y > 0 &&
               scroll->period_y <= INT16_MAX) {
                int64_t vis_y = (int64_t)c->y - (int64_t)scroll->offset;
                if(vis_y + (int64_t)c->h <= (int64_t)root->y) {
                    want_oy = (int16_t)scroll->period_y;
                }
            }
        }
        vk_gui_node_properties_t props;
        if(!vk_gui_node_get_properties(ctx, child, &props)) {
            memset(&props, 0, sizeof(props));
        }
        if(props.offset_x != want_ox || props.offset_y != want_oy) {
            props.offset_x = want_ox;
            props.offset_y = want_oy;
            (void)vk_gui_node_set_properties(ctx, child, &props);
        }
        uint32_t sub = c->subtree;
        child += sub > 0u ? sub : 1u;
    }
}

static vk_component_scroll_t *vk_scroll_find(vk_component_policy_t *policy, uint32_t node)
{
    if(policy == NULL || policy->storage.scroll == NULL) return NULL;
    for(uint32_t i = 0u; i < policy->storage.scroll_capacity; i++) {
        if(policy->storage.scroll[i].used && policy->storage.scroll[i].first == node)
            return &policy->storage.scroll[i];
    }
    return NULL;
}

static const vk_component_scroll_t *vk_scroll_find_const(const vk_component_policy_t *policy, uint32_t node)
{
    if(policy == NULL || policy->storage.scroll == NULL) return NULL;
    for(uint32_t i = 0u; i < policy->storage.scroll_capacity; i++) {
        if(policy->storage.scroll[i].used && policy->storage.scroll[i].first == node)
            return &policy->storage.scroll[i];
    }
    return NULL;
}

static void vk_scroll_sync_thumb(vk_gui_ctx_t *ctx, const vk_component_scroll_t *scroll)
{
    if(ctx == NULL || ctx->h == NULL || scroll == NULL ||
       scroll->thumb_node == VK_GUI_NONE32 || scroll->thumb_node >= ctx->h->node_count ||
       scroll->track_node == VK_GUI_NONE32 || scroll->track_node >= ctx->h->node_count)
        return;

    vk_gui_node_t track_layout;
    const vk_gui_node_t *track = vk_gui_node_layout(ctx, scroll->track_node, &track_layout);
    vk_gui_node_t thumb_layout;
    const vk_gui_node_t *thumb = vk_gui_node_layout(ctx, scroll->thumb_node, &thumb_layout);
    bool is_loop = scroll->edge_mode == VK_COMPONENT_SCROLL_EDGE_LOOP;
    int64_t denom_x = is_loop ? (int64_t)scroll->period_x : (int64_t)scroll->max_offset_x;
    int64_t denom_y = is_loop ? (int64_t)scroll->period_y : (int64_t)scroll->max_offset;

    bool can_scroll = (((scroll->axes & VK_COMPONENT_SCROLL_AXIS_X) != 0u && denom_x > 0) ||
                       ((scroll->axes & VK_COMPONENT_SCROLL_AXIS_Y) != 0u && denom_y > 0));
    int16_t off_x = 0;
    int16_t off_y = 0;

    if(can_scroll) {
        if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_X) != 0u && denom_x > 0) {
            int64_t pad_l = (int64_t)thumb->x - (int64_t)track->x;
            if(pad_l < 0) pad_l = 0;
            int64_t travel_x = (int64_t)track->w - (int64_t)thumb->w - pad_l * 2;
            if(travel_x < 0) travel_x = (int64_t)track->w - (int64_t)thumb->w;
            if(travel_x > 0) {
                int64_t pos_x = scroll->offset_x;
                if(pos_x < 0) pos_x = 0;
                if(pos_x > denom_x) pos_x = denom_x;
                int64_t ox = (pos_x * travel_x) / denom_x;
                if(ox > INT16_MAX) ox = INT16_MAX;
                off_x = (int16_t)ox;
            }
        }
        if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_Y) != 0u && denom_y > 0) {
            int64_t pad_t = (int64_t)thumb->y - (int64_t)track->y;
            if(pad_t < 0) pad_t = 0;
            int64_t travel_y = (int64_t)track->h - (int64_t)thumb->h - pad_t * 2;
            if(travel_y < 0) travel_y = (int64_t)track->h - (int64_t)thumb->h;
            if(travel_y > 0) {
                int64_t pos_y = scroll->offset;
                if(pos_y < 0) pos_y = 0;
                if(pos_y > denom_y) pos_y = denom_y;
                int64_t oy = (pos_y * travel_y) / denom_y;
                if(oy > INT16_MAX) oy = INT16_MAX;
                off_y = (int16_t)oy;
            }
        }
    }

    vk_gui_node_properties_t props;
    if(!vk_gui_node_get_properties(ctx, scroll->thumb_node, &props)) {
        memset(&props, 0, sizeof(props));
    }
    bool want_hidden = !can_scroll;
    if(props.hidden != want_hidden || props.offset_x != off_x || props.offset_y != off_y) {
        props.hidden = want_hidden;
        props.offset_x = off_x;
        props.offset_y = off_y;
        (void)vk_gui_node_set_properties(ctx, scroll->thumb_node, &props);
    }
}

#if VK_ENABLE_SCROLL_FLING
#define VK_SCROLL_VEL_SHIFT    8
#define VK_SCROLL_VEL_SCALE    (1 << VK_SCROLL_VEL_SHIFT)
#define VK_SCROLL_VEL_MAX      (36 * VK_SCROLL_VEL_SCALE)
#define VK_SCROLL_VEL_START    (2 * VK_SCROLL_VEL_SCALE)
#define VK_SCROLL_VEL_STOP     48

static int32_t vk_scroll_update_vel(int32_t cur_vel, int32_t delta, bool in_overscroll)
{
    if(in_overscroll) return cur_vel / 2;
    int64_t sample = (int64_t)delta * VK_SCROLL_VEL_SCALE;
    int64_t next = ((int64_t)cur_vel * 3 + sample) / 4;
    if(next > VK_SCROLL_VEL_MAX) next = VK_SCROLL_VEL_MAX;
    if(next < -VK_SCROLL_VEL_MAX) next = -VK_SCROLL_VEL_MAX;
    return (int32_t)next;
}

static int32_t vk_scroll_decay_vel(int32_t vel, uint32_t dt_ms, bool in_overscroll)
{
    if(vel == 0) return 0;
    int64_t next;
    if(in_overscroll) {
        next = vel / 2;
        if(next > -VK_SCROLL_VEL_SCALE && next < VK_SCROLL_VEL_SCALE) return 0;
        return (int32_t)next;
    }
    uint32_t clamped = dt_ms > 64u ? 64u : dt_ms;
    int64_t retain = 1000 - (int64_t)clamped * 4;
    if(retain < 200) retain = 200;
    next = ((int64_t)vel * retain) / 1000;
    if(next > -VK_SCROLL_VEL_STOP && next < VK_SCROLL_VEL_STOP) return 0;
    return (int32_t)next;
}
#endif

static void vk_component_nodes_mounted(vk_gui_ctx_t *ctx, void *user)
{
    vk_component_policy_t *policy = user;
    policy->timer_overflow = false;
    if(policy->storage.timers && policy->storage.timer_capacity)
        memset(policy->storage.timers, 0, policy->storage.timer_capacity * sizeof(vk_component_timer_t));
    /* A new screen bundle may have no control table at all. */
    policy->value_controls = NULL;
    policy->value_controls_size = 0u;
    if(policy->storage.scroll != NULL && policy->storage.scroll_capacity != 0)
        memset(policy->storage.scroll, 0,
               policy->storage.scroll_capacity * sizeof(*policy->storage.scroll));
    if(policy->storage.values != NULL && policy->storage.value_capacity != 0)
        memset(policy->storage.values, 0,
               policy->storage.value_capacity * sizeof(*policy->storage.values));

    uint32_t slot = 0;
    for(uint32_t node = 0; node < ctx->h->node_count; node++) {
        vk_gui_node_t root_layout;
        const vk_gui_node_t *root = vk_gui_node_layout(ctx, node, &root_layout);
        uint8_t axes = 0u;
        if((root->flags & VK_GUI_NODE_FLAG_SCROLL) != 0u) axes |= VK_COMPONENT_SCROLL_AXIS_Y;
        if((root->flags & VK_GUI_NODE_FLAG_SCROLL_X) != 0u) axes |= VK_COMPONENT_SCROLL_AXIS_X;

        if(axes == 0u) {
            if((root->flags & VK_GUI_NODE_FLAG_CLIP) != 0u) {
                (void)vk_component_apply_scroll(ctx, node, 0, 0);
            }
            continue;
        }
        if(policy->storage.scroll == NULL || slot >= policy->storage.scroll_capacity) {
            /* Fall back to pure clipping if scroll slot capacity is exhausted */
            (void)vk_component_apply_scroll(ctx, node, 0, 0);
            continue;
        }

        int32_t max_offset_y = 0;
        int32_t max_offset_x = 0;
        int64_t bottom = (int64_t)root->y + root->h;
        int64_t right = (int64_t)root->x + root->w;
        int64_t content_y = bottom;
        int64_t content_x = right;
        uint32_t end = node + root->subtree;
        if(end > ctx->h->node_count) end = ctx->h->node_count;
        for(uint32_t child = node + 1u; child < end; ) {
            vk_gui_node_t c_layout;
            const vk_gui_node_t *c = vk_gui_node_layout(ctx, child, &c_layout);
            if((axes & VK_COMPONENT_SCROLL_AXIS_Y) != 0u) {
                int64_t edge_y = (int64_t)c->y + c->h;
                if(edge_y > content_y) content_y = edge_y;
            }
            if((axes & VK_COMPONENT_SCROLL_AXIS_X) != 0u) {
                int64_t edge_x = (int64_t)c->x + c->w;
                if(edge_x > content_x) content_x = edge_x;
            }
            if((c->flags & VK_SCROLL_CLIP_MASK) != 0u) {
                uint32_t sub = c->subtree;
                child += sub > 0u ? sub : 1u;
            } else {
                child++;
            }
        }
        if((axes & VK_COMPONENT_SCROLL_AXIS_Y) != 0u) {
            int64_t distance = content_y - bottom;
            if(distance < 0) distance = 0;
            max_offset_y = distance > INT32_MAX ? INT32_MAX : (int32_t)distance;
        }
        if((axes & VK_COMPONENT_SCROLL_AXIS_X) != 0u) {
            int64_t distance = content_x - right;
            if(distance < 0) distance = 0;
            max_offset_x = distance > INT32_MAX ? INT32_MAX : (int32_t)distance;
        }
        uint8_t edge_mode = VK_COMPONENT_SCROLL_EDGE_CLAMP;
        if((root->flags & VK_GUI_NODE_FLAG_SCROLL_LOOP) != 0u)
            edge_mode = VK_COMPONENT_SCROLL_EDGE_LOOP;
        else if((root->flags & VK_GUI_NODE_FLAG_SCROLL_BOUNCE) != 0u)
            edge_mode = VK_COMPONENT_SCROLL_EDGE_BOUNCE;

        int32_t period_x = 0, period_y = 0;
        if(edge_mode == VK_COMPONENT_SCROLL_EDGE_LOOP) {
            vk_scroll_compute_loop_periods(ctx, node, &period_x, &period_y);
        }

        if(vk_component_apply_scroll(ctx, node, 0, 0)) {
            policy->storage.scroll[slot] = (vk_component_scroll_t){
                .first = node,
                .count = root->subtree,
                .thumb_node = VK_GUI_NONE32,
                .track_node = VK_GUI_NONE32,
                .offset = 0,
                .max_offset = max_offset_y,
                .offset_x = 0,
                .max_offset_x = max_offset_x,
                .period_y = period_y,
                .period_x = period_x,
                .vel_x = 0,
                .vel_y = 0,
                .frac_x = 0,
                .frac_y = 0,
                .axes = axes,
                .edge_mode = edge_mode,
                .used = true,
                .bouncing = false,
            };
            if(edge_mode == VK_COMPONENT_SCROLL_EDGE_LOOP) {
                vk_scroll_apply_loop_children(ctx, &policy->storage.scroll[slot], false);
            }
            slot++;
        }
    }

    /* Apply initial hidden / checked flags from UIB1 node metadata */
    for(uint32_t node = 0u; node < ctx->h->node_count; node++) {
        const vk_gui_node_t *n = &ctx->nodes[node];
        if((n->flags & VK_GUI_NODE_FLAG_INIT_HIDDEN) != 0u) {
            vk_gui_node_properties_t props;
            if(!vk_gui_node_get_properties(ctx, node, &props)) {
                memset(&props, 0, sizeof(props));
            }
            if(!props.hidden) {
                props.hidden = true;
                (void)vk_gui_node_set_properties(ctx, node, &props);
                vk_gui_reflow_ancestors(ctx, node);
            }
        }
        if((n->flags & VK_GUI_NODE_FLAG_INIT_CHECKED) != 0u &&
           policy->storage.state != NULL && node < policy->storage.state_capacity) {
            (void)vk_component_policy_set_checked(policy, node, true);
        }
    }

    /* Bind custom scrollbar thumb nodes (VK_GUI_NODE_FLAG_SCROLL_THUMB) to matching scroll containers */
    if(policy->storage.scroll != NULL && slot > 0u) {
        for(uint32_t t = 0u; t < ctx->h->node_count; t++) {
            const vk_gui_node_t *tn = &ctx->nodes[t];
            if((tn->flags & VK_GUI_NODE_FLAG_SCROLL_THUMB) == 0u || tn->user_id == 0u) continue;
            uint32_t track = vk_gui_node_parent(ctx, t);
            if(track == VK_GUI_NONE32) continue;
            for(uint32_t i = 0u; i < slot; i++) {
                vk_component_scroll_t *sc = &policy->storage.scroll[i];
                if(sc->thumb_node != VK_GUI_NONE32 || sc->first == t) continue;
                if(ctx->nodes[sc->first].user_id == tn->user_id) {
                    sc->thumb_node = t;
                    sc->track_node = track;
                    vk_scroll_sync_thumb(ctx, sc);
                    break;
                }
            }
        }
    }
}

static bool vk_scroll_step_xy(vk_component_policy_t *policy, uint32_t node,
                              int32_t dx, int32_t dy, bool is_drag)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return false;
    vk_component_scroll_t *scroll = vk_scroll_find(policy, node);
    if(scroll == NULL || node >= policy->gui->h->node_count) return false;

    vk_gui_node_t root_layout;
    const vk_gui_node_t *root = vk_gui_node_layout(policy->gui, node, &root_layout);
    int64_t next_x = scroll->offset_x;
    int64_t next_y = scroll->offset;
    bool start_bounce = false;

    if(!is_drag) {
        scroll->vel_x = 0;
        scroll->vel_y = 0;
        scroll->frac_x = 0;
        scroll->frac_y = 0;
    }

    if(scroll->edge_mode == VK_COMPONENT_SCROLL_EDGE_LOOP) {
        if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_X) != 0u && scroll->period_x > 0) {
            next_x = vk_scroll_wrap_mod((int64_t)scroll->offset_x + (int64_t)dx, scroll->period_x);
        }
        if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_Y) != 0u && scroll->period_y > 0) {
            next_y = vk_scroll_wrap_mod((int64_t)scroll->offset + (int64_t)dy, scroll->period_y);
        }
        scroll->bouncing = false;
    } else if(scroll->edge_mode == VK_COMPONENT_SCROLL_EDGE_BOUNCE) {
        if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_X) != 0u) {
            int32_t over_x = vk_scroll_max_over(root->w);
            if(!is_drag) over_x = over_x / 2;
            next_x = vk_scroll_apply_rubber_band(scroll->offset_x, dx, scroll->max_offset_x, over_x);
            if(!is_drag && (next_x < 0 || next_x > scroll->max_offset_x)) start_bounce = true;
        }
        if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_Y) != 0u) {
            int32_t over_y = vk_scroll_max_over(root->h);
            if(!is_drag) over_y = over_y / 2;
            next_y = vk_scroll_apply_rubber_band(scroll->offset, dy, scroll->max_offset, over_y);
            if(!is_drag && (next_y < 0 || next_y > scroll->max_offset)) start_bounce = true;
        }
        scroll->bouncing = is_drag ? false : start_bounce;
    } else {
        if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_X) != 0u) {
            next_x += dx;
            if(next_x < 0) next_x = 0;
            if(next_x > scroll->max_offset_x) next_x = scroll->max_offset_x;
        }
        if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_Y) != 0u) {
            next_y += dy;
            if(next_y < 0) next_y = 0;
            if(next_y > scroll->max_offset) next_y = scroll->max_offset;
        }
        scroll->bouncing = false;
    }

#if VK_ENABLE_SCROLL_FLING
    if(is_drag) {
        scroll->frac_x = 0;
        scroll->frac_y = 0;
        if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_X) != 0u) {
            bool over_x = scroll->edge_mode != VK_COMPONENT_SCROLL_EDGE_LOOP &&
                          (next_x < 0 || next_x > scroll->max_offset_x);
            scroll->vel_x = vk_scroll_update_vel(scroll->vel_x, dx, over_x);
        }
        if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_Y) != 0u) {
            bool over_y = scroll->edge_mode != VK_COMPONENT_SCROLL_EDGE_LOOP &&
                          (next_y < 0 || next_y > scroll->max_offset);
            scroll->vel_y = vk_scroll_update_vel(scroll->vel_y, dy, over_y);
        }
    }
#endif

    if(next_x == scroll->offset_x && next_y == scroll->offset) return false;
    if(!vk_component_apply_scroll(policy->gui, node, (int32_t)next_x, (int32_t)next_y))
        return false;
    scroll->offset_x = (int32_t)next_x;
    scroll->offset = (int32_t)next_y;
    if(scroll->edge_mode == VK_COMPONENT_SCROLL_EDGE_LOOP) {
        vk_scroll_apply_loop_children(policy->gui, scroll, false);
    }
    vk_scroll_sync_thumb(policy->gui, scroll);
    return true;
}

bool vk_component_policy_scroll_drag_xy(vk_component_policy_t *policy, uint32_t node,
                                        int32_t dx, int32_t dy)
{
    return vk_scroll_step_xy(policy, node, dx, dy, true);
}

static int32_t vk_scroll_snap_target(int32_t pos, int32_t snap, int32_t max_off,
                                     int32_t period, uint8_t edge_mode)
{
    if(edge_mode == VK_COMPONENT_SCROLL_EDGE_LOOP) {
        if(snap <= 0 || period <= 0) return pos;
        int64_t idx = ((int64_t)pos + (int64_t)(snap / 2)) / (int64_t)snap;
        int64_t cand = idx * (int64_t)snap;
        return vk_scroll_wrap_mod(cand, period);
    }
    int32_t clamped = pos;
    if(clamped < 0) clamped = 0;
    else if(clamped > max_off) clamped = max_off;
    if(snap <= 0) return clamped;
    int64_t idx = ((int64_t)clamped + (int64_t)(snap / 2)) / (int64_t)snap;
    int64_t cand = idx * (int64_t)snap;
    if(cand < 0) cand = 0;
    else if(cand > (int64_t)max_off) cand = (int64_t)max_off;
    return (int32_t)cand;
}

static bool vk_scroll_needs_snap(const vk_component_scroll_t *scroll, int32_t cur_x, int32_t cur_y)
{
    if(scroll->snap_x > 0 && (scroll->axes & VK_COMPONENT_SCROLL_AXIS_X)) {
        if(vk_scroll_snap_target(cur_x, scroll->snap_x, scroll->max_offset_x,
                                 scroll->period_x, scroll->edge_mode) != cur_x)
            return true;
    }
    if(scroll->snap_y > 0 && (scroll->axes & VK_COMPONENT_SCROLL_AXIS_Y)) {
        if(vk_scroll_snap_target(cur_y, scroll->snap_y, scroll->max_offset,
                                 scroll->period_y, scroll->edge_mode) != cur_y)
            return true;
    }
    return false;
}

void vk_component_policy_scroll_release(vk_component_policy_t *policy, uint32_t node, bool allow_fling)
{
    vk_component_scroll_t *scroll = vk_scroll_find(policy, node);
    if(scroll == NULL) return;
    bool over_x = scroll->edge_mode != VK_COMPONENT_SCROLL_EDGE_LOOP &&
                  (scroll->offset_x < 0 || scroll->offset_x > scroll->max_offset_x);
    bool over_y = scroll->edge_mode != VK_COMPONENT_SCROLL_EDGE_LOOP &&
                  (scroll->offset < 0 || scroll->offset > scroll->max_offset);
    if(scroll->edge_mode == VK_COMPONENT_SCROLL_EDGE_BOUNCE && (over_x || over_y)) {
        scroll->vel_x = 0;
        scroll->vel_y = 0;
        scroll->frac_x = 0;
        scroll->frac_y = 0;
        scroll->bouncing = true;
        return;
    }
#if VK_ENABLE_SCROLL_FLING
    if(!allow_fling) {
        scroll->vel_x = 0;
        scroll->vel_y = 0;
        scroll->frac_x = 0;
        scroll->frac_y = 0;
        if(vk_scroll_needs_snap(scroll, scroll->offset_x, scroll->offset)) {
            scroll->bouncing = true;
        }
        return;
    }
    if(scroll->vel_x > -VK_SCROLL_VEL_START && scroll->vel_x < VK_SCROLL_VEL_START) scroll->vel_x = 0;
    if(scroll->vel_y > -VK_SCROLL_VEL_START && scroll->vel_y < VK_SCROLL_VEL_START) scroll->vel_y = 0;
    if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_X) == 0u ||
       (scroll->edge_mode != VK_COMPONENT_SCROLL_EDGE_LOOP && scroll->max_offset_x == 0))
        scroll->vel_x = 0;
    if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_Y) == 0u ||
       (scroll->edge_mode != VK_COMPONENT_SCROLL_EDGE_LOOP && scroll->max_offset == 0))
        scroll->vel_y = 0;
    if(scroll->vel_x == 0 && scroll->vel_y == 0 &&
       vk_scroll_needs_snap(scroll, scroll->offset_x, scroll->offset)) {
        scroll->bouncing = true;
    }
#else
    (void)allow_fling;
    scroll->vel_x = 0;
    scroll->vel_y = 0;
    if(vk_scroll_needs_snap(scroll, scroll->offset_x, scroll->offset)) {
        scroll->bouncing = true;
    }
#endif
}

bool vk_component_policy_scroll_stop(vk_component_policy_t *policy, uint32_t node)
{
    vk_component_scroll_t *scroll = vk_scroll_find(policy, node);
    if(scroll == NULL) return false;
    bool was_moving = scroll->bouncing || scroll->vel_x != 0 || scroll->vel_y != 0;
    scroll->vel_x = 0;
    scroll->vel_y = 0;
    scroll->frac_x = 0;
    scroll->frac_y = 0;
    scroll->bouncing = false;
    return was_moving;
}

bool vk_component_policy_scroll_node_xy(vk_component_policy_t *policy, uint32_t node,
                                        int32_t dx, int32_t dy)
{
    return vk_scroll_step_xy(policy, node, dx, dy, false);
}

bool vk_component_policy_scroll_tick(vk_component_policy_t *policy, uint32_t dt_ms)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL ||
       policy->storage.scroll == NULL || dt_ms == 0u)
        return false;
    uint32_t clamped_dt = dt_ms > 64u ? 64u : dt_ms;
    bool moved = false;
    for(uint32_t i = 0u; i < policy->storage.scroll_capacity; i++) {
        vk_component_scroll_t *scroll = &policy->storage.scroll[i];
        if(!scroll->used || scroll->first >= policy->gui->h->node_count) continue;
        if(!scroll->bouncing && scroll->vel_x == 0 && scroll->vel_y == 0) continue;

        vk_gui_node_t root_layout;
        const vk_gui_node_t *root = vk_gui_node_layout(policy->gui, scroll->first, &root_layout);
        int32_t next_x = scroll->offset_x;
        int32_t next_y = scroll->offset;

#if VK_ENABLE_SCROLL_FLING
        if(scroll->vel_x != 0) {
            int64_t step_q8 = ((int64_t)scroll->vel_x * (int64_t)clamped_dt) / 16 + (int64_t)scroll->frac_x;
            int32_t dx = (int32_t)(step_q8 / VK_SCROLL_VEL_SCALE);
            scroll->frac_x = (int32_t)(step_q8 % VK_SCROLL_VEL_SCALE);
            if(scroll->edge_mode == VK_COMPONENT_SCROLL_EDGE_LOOP) {
                if(scroll->period_x > 0)
                    next_x = vk_scroll_wrap_mod((int64_t)next_x + (int64_t)dx, scroll->period_x);
                scroll->vel_x = vk_scroll_decay_vel(scroll->vel_x, clamped_dt, false);
            } else if(scroll->edge_mode == VK_COMPONENT_SCROLL_EDGE_BOUNCE) {
                int32_t over_x = vk_scroll_max_over(root->w);
                next_x = vk_scroll_apply_rubber_band(next_x, dx, scroll->max_offset_x, over_x);
                bool in_over = next_x < 0 || next_x > scroll->max_offset_x;
                scroll->vel_x = vk_scroll_decay_vel(scroll->vel_x, clamped_dt, in_over);
                if(in_over && scroll->vel_x == 0) {
                    scroll->frac_x = 0;
                    scroll->bouncing = true;
                }
            } else {
                int64_t cand = (int64_t)next_x + (int64_t)dx;
                if(cand <= 0) {
                    next_x = 0;
                    scroll->vel_x = 0;
                    scroll->frac_x = 0;
                } else if(cand >= scroll->max_offset_x) {
                    next_x = scroll->max_offset_x;
                    scroll->vel_x = 0;
                    scroll->frac_x = 0;
                } else {
                    next_x = (int32_t)cand;
                    scroll->vel_x = vk_scroll_decay_vel(scroll->vel_x, clamped_dt, false);
                }
            }
            if(scroll->vel_x == 0) scroll->frac_x = 0;
        }
        if(scroll->vel_y != 0) {
            int64_t step_q8 = ((int64_t)scroll->vel_y * (int64_t)clamped_dt) / 16 + (int64_t)scroll->frac_y;
            int32_t dy = (int32_t)(step_q8 / VK_SCROLL_VEL_SCALE);
            scroll->frac_y = (int32_t)(step_q8 % VK_SCROLL_VEL_SCALE);
            if(scroll->edge_mode == VK_COMPONENT_SCROLL_EDGE_LOOP) {
                if(scroll->period_y > 0)
                    next_y = vk_scroll_wrap_mod((int64_t)next_y + (int64_t)dy, scroll->period_y);
                scroll->vel_y = vk_scroll_decay_vel(scroll->vel_y, clamped_dt, false);
            } else if(scroll->edge_mode == VK_COMPONENT_SCROLL_EDGE_BOUNCE) {
                int32_t over_y = vk_scroll_max_over(root->h);
                next_y = vk_scroll_apply_rubber_band(next_y, dy, scroll->max_offset, over_y);
                bool in_over = next_y < 0 || next_y > scroll->max_offset;
                scroll->vel_y = vk_scroll_decay_vel(scroll->vel_y, clamped_dt, in_over);
                if(in_over && scroll->vel_y == 0) {
                    scroll->frac_y = 0;
                    scroll->bouncing = true;
                }
            } else {
                int64_t cand = (int64_t)next_y + (int64_t)dy;
                if(cand <= 0) {
                    next_y = 0;
                    scroll->vel_y = 0;
                    scroll->frac_y = 0;
                } else if(cand >= scroll->max_offset) {
                    next_y = scroll->max_offset;
                    scroll->vel_y = 0;
                    scroll->frac_y = 0;
                } else {
                    next_y = (int32_t)cand;
                    scroll->vel_y = vk_scroll_decay_vel(scroll->vel_y, clamped_dt, false);
                }
            }
            if(scroll->vel_y == 0) scroll->frac_y = 0;
        }
#endif

        if(!scroll->bouncing && scroll->vel_x == 0 && scroll->vel_y == 0 &&
           vk_scroll_needs_snap(scroll, next_x, next_y)) {
            scroll->bouncing = true;
        }

        if(scroll->bouncing) {
            int32_t target_x = vk_scroll_snap_target(next_x, scroll->snap_x, scroll->max_offset_x,
                                                     scroll->period_x, scroll->edge_mode);
            int32_t target_y = vk_scroll_snap_target(next_y, scroll->snap_y, scroll->max_offset,
                                                     scroll->period_y, scroll->edge_mode);

            if(scroll->vel_x == 0) next_x = vk_scroll_spring_step(next_x, target_x, clamped_dt);
            if(scroll->vel_y == 0) next_y = vk_scroll_spring_step(next_y, target_y, clamped_dt);
            if(scroll->vel_x == 0 && scroll->vel_y == 0 &&
               next_x == target_x && next_y == target_y) {
                scroll->bouncing = false;
            }
        }

        if(next_x != scroll->offset_x || next_y != scroll->offset) {
            if(vk_component_apply_scroll(policy->gui, scroll->first, next_x, next_y)) {
                scroll->offset_x = next_x;
                scroll->offset = next_y;
                if(scroll->edge_mode == VK_COMPONENT_SCROLL_EDGE_LOOP) {
                    vk_scroll_apply_loop_children(policy->gui, scroll, false);
                }
                vk_scroll_sync_thumb(policy->gui, scroll);
                moved = true;
            }
        }
    }
    return moved;
}

bool vk_component_policy_scroll_active(const vk_component_policy_t *policy)
{
    if(policy == NULL || policy->storage.scroll == NULL) return false;
    for(uint32_t i = 0u; i < policy->storage.scroll_capacity; i++) {
        const vk_component_scroll_t *sc = &policy->storage.scroll[i];
        if(sc->used && (sc->bouncing || sc->vel_x != 0 || sc->vel_y != 0)) return true;
    }
    return false;
}

bool vk_component_policy_scroll_metrics(const vk_component_policy_t *policy, uint32_t node,
                                        vk_component_scroll_metrics_t *out)
{
    if(out == NULL || policy == NULL || policy->gui == NULL || policy->gui->h == NULL ||
       node >= policy->gui->h->node_count)
        return false;
    const vk_component_scroll_t *scroll = vk_scroll_find_const(policy, node);
    if(scroll == NULL) return false;
    vk_gui_node_t root_layout;
    const vk_gui_node_t *root = vk_gui_node_layout(policy->gui, node, &root_layout);
    int32_t vw = (int32_t)root->w;
    int32_t vh = (int32_t)root->h;
    bool is_loop = scroll->edge_mode == VK_COMPONENT_SCROLL_EDGE_LOOP;
    out->offset_x = scroll->offset_x;
    out->offset_y = scroll->offset;
    out->max_offset_x = is_loop ? scroll->period_x : scroll->max_offset_x;
    out->max_offset_y = is_loop ? scroll->period_y : scroll->max_offset;
    out->viewport_w = vw;
    out->viewport_h = vh;
    out->content_w = is_loop ? scroll->period_x : (vw + scroll->max_offset_x);
    out->content_h = is_loop ? scroll->period_y : (vh + scroll->max_offset);
    out->axes = scroll->axes;
    out->edge_mode = scroll->edge_mode;
    out->bouncing = scroll->bouncing;
    out->flinging = scroll->vel_x != 0 || scroll->vel_y != 0;
    return true;
}

bool vk_component_policy_scroll_set_edge_mode(vk_component_policy_t *policy, uint32_t node,
                                              uint8_t edge_mode)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL ||
       edge_mode > VK_COMPONENT_SCROLL_EDGE_LOOP)
        return false;
    vk_component_scroll_t *scroll = vk_scroll_find(policy, node);
    if(scroll == NULL) return false;
    if(scroll->edge_mode == edge_mode) return true;
    if(scroll->edge_mode == VK_COMPONENT_SCROLL_EDGE_LOOP) {
        vk_scroll_apply_loop_children(policy->gui, scroll, true);
    }
    scroll->edge_mode = edge_mode;
    scroll->bouncing = false;
    scroll->vel_x = 0;
    scroll->vel_y = 0;
    scroll->frac_x = 0;
    scroll->frac_y = 0;
    if(edge_mode == VK_COMPONENT_SCROLL_EDGE_LOOP) {
        vk_scroll_compute_loop_periods(policy->gui, node, &scroll->period_x, &scroll->period_y);
        if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_X) != 0u && scroll->period_x > 0)
            scroll->offset_x = vk_scroll_wrap_mod(scroll->offset_x, scroll->period_x);
        if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_Y) != 0u && scroll->period_y > 0)
            scroll->offset = vk_scroll_wrap_mod(scroll->offset, scroll->period_y);
        (void)vk_component_apply_scroll(policy->gui, node, scroll->offset_x, scroll->offset);
        vk_scroll_apply_loop_children(policy->gui, scroll, false);
    } else {
        int32_t cx = scroll->offset_x;
        int32_t cy = scroll->offset;
        if(cx < 0) cx = 0; else if(cx > scroll->max_offset_x) cx = scroll->max_offset_x;
        if(cy < 0) cy = 0; else if(cy > scroll->max_offset) cy = scroll->max_offset;
        if(cx != scroll->offset_x || cy != scroll->offset) {
            (void)vk_component_apply_scroll(policy->gui, node, cx, cy);
            scroll->offset_x = cx;
            scroll->offset = cy;
        }
    }
    vk_scroll_sync_thumb(policy->gui, scroll);
    return true;
}

bool vk_component_policy_scroll_set_snap(vk_component_policy_t *policy, uint32_t node,
                                         int32_t snap_x, int32_t snap_y)
{
    vk_component_scroll_t *scroll = vk_scroll_find(policy, node);
    if(scroll == NULL || snap_x < 0 || snap_y < 0) return false;
    scroll->snap_x = snap_x;
    scroll->snap_y = snap_y;
    return true;
}

bool vk_component_policy_scroll_node(vk_component_policy_t *policy, uint32_t node, int32_t dy)
{
    return vk_component_policy_scroll_node_xy(policy, node, 0, dy);
}

int32_t vk_component_policy_scroll_offset(const vk_component_policy_t *policy, uint32_t node)
{
    if(policy == NULL || policy->storage.scroll == NULL) return 0;
    for(uint32_t i = 0; i < policy->storage.scroll_capacity; i++)
        if(policy->storage.scroll[i].used && policy->storage.scroll[i].first == node)
            return policy->storage.scroll[i].offset;
    return 0;
}

int32_t vk_component_policy_scroll_offset_x(const vk_component_policy_t *policy, uint32_t node)
{
    if(policy == NULL || policy->storage.scroll == NULL) return 0;
    for(uint32_t i = 0; i < policy->storage.scroll_capacity; i++)
        if(policy->storage.scroll[i].used && policy->storage.scroll[i].first == node)
            return policy->storage.scroll[i].offset_x;
    return 0;
}

bool vk_component_policy_refresh_scroll(vk_component_policy_t *policy, uint32_t scroll_node)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL ||
       policy->storage.scroll == NULL)
        return false;

    vk_gui_ctx_t *ctx = policy->gui;
    if(scroll_node >= ctx->h->node_count) return false;

    vk_component_scroll_t *scroll = NULL;
    for(uint32_t i = 0; i < policy->storage.scroll_capacity; i++) {
        if(policy->storage.scroll[i].used && policy->storage.scroll[i].first == scroll_node) {
            scroll = &policy->storage.scroll[i];
            break;
        }
    }
    if(scroll == NULL) return false;

    const vk_gui_rect_t screen_vp = {0, 0, (int32_t)vk_gui_width(ctx), (int32_t)vk_gui_height(ctx)};
    vk_gui_node_geometry_t scroll_geo;
    if(!vk_gui_node_get_geometry_in(ctx, scroll_node, &screen_vp, &scroll_geo))
        return false;

    int64_t scroll_bottom = (int64_t)scroll_geo.bounds.y + scroll_geo.bounds.h;
    int64_t scroll_right = (int64_t)scroll_geo.bounds.x + scroll_geo.bounds.w;
    int64_t content_y = scroll_bottom;
    int64_t content_x = scroll_right;
    const vk_gui_node_t *root = &ctx->nodes[scroll_node];
    uint32_t end = scroll_node + root->subtree;
    if(end > ctx->h->node_count) end = ctx->h->node_count;

    for(uint32_t child = scroll_node + 1u; child < end; ) {
        const vk_gui_node_t *c = &ctx->nodes[child];
        vk_gui_node_geometry_t cgeo;
        if(vk_gui_node_get_geometry_in(ctx, child, &screen_vp, &cgeo) && cgeo.visible) {
            int64_t edge_y = (int64_t)cgeo.bounds.y + cgeo.bounds.h + (int64_t)scroll->offset;
            if(edge_y > content_y) content_y = edge_y;
            int64_t edge_x = (int64_t)cgeo.bounds.x + cgeo.bounds.w + (int64_t)scroll->offset_x;
            if(edge_x > content_x) content_x = edge_x;
        }
        if((c->flags & VK_SCROLL_CLIP_MASK) != 0u) {
            uint32_t sub = c->subtree;
            child += sub > 0u ? sub : 1u;
        } else {
            child++;
        }
    }

    if(ctx->dyn_node_count > 0u) {
        uint32_t base = ctx->h->node_count;
        for(uint32_t s = 0u; s < ctx->storage.dyn_node_capacity; s++) {
            uint32_t d = base + s;
            if(vk_gui_node_get(ctx, d) == NULL ||
               !vk_gui_node_is_descendant(ctx, scroll_node, d) ||
               vk_scroll_clipped_by_inner_ancestor(ctx, scroll_node, d))
                continue;
            vk_gui_node_geometry_t dgeo;
            if(!vk_gui_node_get_geometry_in(ctx, d, &screen_vp, &dgeo) || !dgeo.visible)
                continue;
            int64_t edge_y = (int64_t)dgeo.bounds.y + dgeo.bounds.h + (int64_t)scroll->offset;
            if(edge_y > content_y) content_y = edge_y;
            int64_t edge_x = (int64_t)dgeo.bounds.x + dgeo.bounds.w + (int64_t)scroll->offset_x;
            if(edge_x > content_x) content_x = edge_x;
        }
    }

    int32_t max_off_y = 0;
    if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_Y) != 0u) {
        int64_t dist_y = content_y - scroll_bottom;
        if(dist_y < 0) dist_y = 0;
        max_off_y = dist_y > INT32_MAX ? INT32_MAX : (int32_t)dist_y;
    }
    int32_t max_off_x = 0;
    if((scroll->axes & VK_COMPONENT_SCROLL_AXIS_X) != 0u) {
        int64_t dist_x = content_x - scroll_right;
        if(dist_x < 0) dist_x = 0;
        max_off_x = dist_x > INT32_MAX ? INT32_MAX : (int32_t)dist_x;
    }
    scroll->max_offset = max_off_y;
    scroll->max_offset_x = max_off_x;
    if(scroll->edge_mode == VK_COMPONENT_SCROLL_EDGE_LOOP) {
        vk_scroll_compute_loop_periods(ctx, scroll_node, &scroll->period_x, &scroll->period_y);
        int32_t wy = (scroll->axes & VK_COMPONENT_SCROLL_AXIS_Y) && scroll->period_y > 0
                         ? vk_scroll_wrap_mod(scroll->offset, scroll->period_y)
                         : 0;
        int32_t wx = (scroll->axes & VK_COMPONENT_SCROLL_AXIS_X) && scroll->period_x > 0
                         ? vk_scroll_wrap_mod(scroll->offset_x, scroll->period_x)
                         : 0;
        if(wy != scroll->offset || wx != scroll->offset_x) {
            if(!vk_component_apply_scroll(ctx, scroll_node, wx, wy)) return false;
            scroll->offset = wy;
            scroll->offset_x = wx;
        }
        vk_scroll_apply_loop_children(ctx, scroll, false);
        vk_scroll_sync_thumb(ctx, scroll);
        return true;
    }

    int32_t clamped_y = scroll->offset;
    if(clamped_y > max_off_y) clamped_y = max_off_y;
    if(clamped_y < 0) clamped_y = 0;
    int32_t clamped_x = scroll->offset_x;
    if(clamped_x > max_off_x) clamped_x = max_off_x;
    if(clamped_x < 0) clamped_x = 0;
    scroll->bouncing = false;
    scroll->vel_x = 0;
    scroll->vel_y = 0;
    scroll->frac_x = 0;
    scroll->frac_y = 0;
    if(clamped_y != scroll->offset || clamped_x != scroll->offset_x) {
        if(!vk_component_apply_scroll(ctx, scroll_node, clamped_x, clamped_y)) return false;
        scroll->offset = clamped_y;
        scroll->offset_x = clamped_x;
    }
    vk_scroll_sync_thumb(ctx, scroll);
    return true;
}

static bool vk_component_check_records(const vk_gui_blob_header_t *h, uint32_t idx,
                                       uint32_t record_size, uint32_t *out_count)
{
    uint32_t size = h->sec[idx].size;
    uint32_t pad = size % record_size;
    if(pad > 3) return false;

    const uint8_t *sec = vk_gui_blob_section(h, idx);
    for(uint32_t i = 0; i < pad; i++)
        if(sec[size - 1 - i] != 0) return false;

    *out_count = size / record_size;
    return true;
}

static vk_gui_err_t vk_component_audit_sections(const vk_gui_blob_header_t *h)
{
    uint32_t screen_count = 0, state_count = 0;
    if(!vk_component_check_records(h, VK_COMPONENT_SEC_SCREENS,
                                   sizeof(vk_component_screen_t), &screen_count) ||
       !vk_component_check_records(h, VK_COMPONENT_SEC_STATES,
                                   sizeof(vk_component_state_rec_t), &state_count))
        return VK_GUI_E_SECTION;

    const vk_component_screen_t *screens =
        (const vk_component_screen_t *)vk_gui_blob_section(h, VK_COMPONENT_SEC_SCREENS);
    const vk_component_state_rec_t *states =
        (const vk_component_state_rec_t *)vk_gui_blob_section(h, VK_COMPONENT_SEC_STATES);
    const vk_gui_node_t *nodes = (const vk_gui_node_t *)vk_gui_blob_section(h, VK_GUI_SEC_NODES);

    if(screen_count == 0) return VK_GUI_E_REFERENCE;
    uint32_t pos = 0;
    for(uint32_t s = 0; s < screen_count; s++) {
        if(screens[s].first != pos || screens[s].count == 0 || pos >= h->node_count)
            return VK_GUI_E_REFERENCE;
        if(screens[s].count != nodes[pos].subtree)
            return VK_GUI_E_REFERENCE;
        if((uint64_t)pos + screens[s].count > h->node_count)
            return VK_GUI_E_REFERENCE;
        pos += screens[s].count;
    }
    if(pos != h->node_count) return VK_GUI_E_REFERENCE;

    for(uint32_t i = 0; i < h->node_count; i++)
        if(nodes[i].state_off != VK_GUI_NONE32 && nodes[i].state_off >= state_count)
            return VK_GUI_E_REFERENCE;

    for(uint32_t i = 0; i < state_count; i++)
        for(uint32_t k = 0; k < VK_COMPONENT_STATE_COUNT - 1; k++)
            if(states[i].v[k] != VK_GUI_NONE32 && states[i].v[k] >= h->visual_count)
                return VK_GUI_E_REFERENCE;

    return VK_GUI_OK;
}

vk_gui_err_t vk_component_state_audit(const uint8_t *blob, uint32_t size)
{
    vk_gui_err_t error = vk_gui_blob_audit(blob, size);
    if(error != VK_GUI_OK) return error;
    return vk_component_audit_sections((const vk_gui_blob_header_t *)blob);
}

static bool vk_component_valid_slice(const void *ptr, uint32_t cap)
{
    return cap == 0 || (ptr != NULL && cap <= VK_GUI_MAX_NODES);
}

static bool vk_component_valid_storage(const vk_component_policy_storage_t *storage)
{
    return storage != NULL &&
           storage->state != NULL && storage->state_capacity != 0 &&
           vk_component_valid_slice(storage->state, storage->state_capacity) &&
           vk_component_valid_slice(storage->text, storage->text_capacity) &&
           (storage->dyn_glyph_capacity == 0 || storage->dyn_glyphs != NULL) &&
           vk_component_valid_slice(storage->scroll, storage->scroll_capacity) &&
           vk_component_valid_slice(storage->values, storage->value_capacity) &&
           vk_component_valid_slice(storage->overrides, storage->override_capacity) &&
           (storage->asset_override_capacity == 0 || storage->asset_overrides != NULL) &&
           vk_component_valid_slice(storage->repaint, storage->repaint_capacity) &&
           vk_component_valid_slice(storage->dyn_nodes, storage->dyn_node_capacity);
}

static vk_gui_storage_t vk_component_policy_to_gui_storage(const vk_component_policy_storage_t *storage)
{
    return (vk_gui_storage_t){
        .layout = storage->layout,
        .text = storage->text,
        .text_count = storage->text_capacity,
        .dyn_glyphs = storage->dyn_glyphs,
        .dyn_glyph_capacity = storage->dyn_glyph_capacity,
        .overrides = storage->overrides,
        .override_capacity = storage->override_capacity,
        .asset_overrides = storage->asset_overrides,
        .asset_override_capacity = storage->asset_override_capacity,
        .repaint = storage->repaint,
        .repaint_capacity = storage->repaint_capacity,
        .dyn_nodes = storage->dyn_nodes,
        .dyn_node_capacity = storage->dyn_node_capacity,
    };
}

vk_gui_err_t vk_component_policy_init(vk_component_policy_t *policy, vk_gui_ctx_t *ctx,
                                      const vk_component_policy_storage_t *storage,
                                      const uint8_t *blob, uint32_t size)
{
    if(policy == NULL || ctx == NULL || !vk_component_valid_storage(storage))
        return VK_GUI_E_FORMAT;

    vk_gui_err_t error = vk_component_state_audit(blob, size);
    if(error != VK_GUI_OK) return error;

    const vk_gui_blob_header_t *h = (const vk_gui_blob_header_t *)blob;
    if(storage->state_capacity < h->node_count) return VK_GUI_E_TOOMANY;
    if(!vk_gui_layout_fits(h,&storage->layout)) return VK_GUI_E_FORMAT;

    vk_component_policy_storage_t requested = *storage;
    vk_gui_session_unload(ctx);
    memset(policy, 0, sizeof(*policy));
    memset(requested.state, 0, requested.state_capacity * sizeof(*requested.state));
    if(requested.scroll_capacity != 0)
        memset(requested.scroll, 0, requested.scroll_capacity * sizeof(*requested.scroll));
    if(requested.value_capacity != 0)
        memset(requested.values, 0, requested.value_capacity * sizeof(*requested.values));

    const vk_gui_storage_t gui_storage = vk_component_policy_to_gui_storage(&requested);
    error = vk_gui_session_init_with_audit(ctx, blob, size, &gui_storage,
                                           vk_component_audit_sections);
    if(error != VK_GUI_OK) return error;

    policy->gui = ctx;
    policy->storage = requested;
    policy->hovered = VK_GUI_NONE32;
    policy->pressed = VK_GUI_NONE32;
    policy->drag_container = VK_GUI_NONE32;
    policy->pointer_capture = VK_GUI_NONE32;
    policy->focused_node = VK_GUI_NONE32;
    policy->lifecycle.leaving = vk_component_nodes_leaving;
    policy->lifecycle.mounted = vk_component_nodes_mounted;
    policy->lifecycle.user = policy;
    vk_gui_hook_subscribe(ctx, &policy->lifecycle);
    vk_component_nodes_mounted(ctx, policy);
    return VK_GUI_OK;
}

vk_gui_err_t vk_component_policy_reload(vk_component_policy_t *policy,
                                        const vk_component_policy_storage_t *storage,
                                        const uint8_t *blob, uint32_t size)
{
    if(policy == NULL || policy->gui == NULL || !vk_component_valid_storage(storage))
        return VK_GUI_E_FORMAT;

    vk_gui_ctx_t *ctx = policy->gui;
    vk_gui_err_t error = vk_component_state_audit(blob, size);
    if(error != VK_GUI_OK) return error;
    if(ctx->extension_audit != NULL && ctx->extension_audit != vk_component_audit_sections) {
        error = ctx->extension_audit((const vk_gui_blob_header_t *)blob);
        if(error != VK_GUI_OK) return error;
    }

    const vk_gui_blob_header_t *h = (const vk_gui_blob_header_t *)blob;
    if(storage->state_capacity < h->node_count) return VK_GUI_E_TOOMANY;
    if(!vk_gui_layout_fits(h,&storage->layout)) return VK_GUI_E_FORMAT;

    vk_component_policy_storage_t requested = *storage;
    const vk_gui_storage_t gui_storage = vk_component_policy_to_gui_storage(&requested);

    bool had_pointer_hook = policy->pointer_lifecycle.leaving != NULL;
    vk_gui_hook_unsubscribe(ctx, &policy->pointer_lifecycle);
    vk_gui_hook_unsubscribe(ctx, &policy->lifecycle);

    policy->storage = requested;
    policy->screen = 0;
    policy->nav_depth = 0;
    policy->overlay_count = 0;
    policy->hovered = VK_GUI_NONE32;
    policy->pressed = VK_GUI_NONE32;
    policy->drag_container = VK_GUI_NONE32;
    policy->pointer_capture = VK_GUI_NONE32;
    policy->focused_node = VK_GUI_NONE32;
    policy->dragging = false;
    policy->input_down = false;
    memset(requested.state, 0, requested.state_capacity * sizeof(*requested.state));
    if(requested.scroll_capacity != 0)
        memset(requested.scroll, 0, requested.scroll_capacity * sizeof(*requested.scroll));
    if(requested.value_capacity != 0)
        memset(requested.values, 0, requested.value_capacity * sizeof(*requested.values));

    policy->lifecycle.leaving = vk_component_nodes_leaving;
    policy->lifecycle.mounted = vk_component_nodes_mounted;
    policy->lifecycle.user = policy;
    vk_gui_hook_subscribe(ctx, &policy->lifecycle);
    if(had_pointer_hook) vk_gui_hook_subscribe(ctx, &policy->pointer_lifecycle);

    return vk_gui_session_reload_with_storage(ctx, blob, size, &gui_storage);
}

void vk_component_policy_deinit(vk_component_policy_t *policy)
{
    if(policy == NULL) return;
    if(policy->gui != NULL) {
        vk_gui_hook_unsubscribe(policy->gui, &policy->pointer_lifecycle);
        vk_gui_hook_unsubscribe(policy->gui, &policy->lifecycle);
    }
    if(policy->storage.state != NULL && policy->storage.state_capacity != 0)
        memset(policy->storage.state, 0,
               policy->storage.state_capacity * sizeof(*policy->storage.state));
    if(policy->storage.scroll != NULL && policy->storage.scroll_capacity != 0)
        memset(policy->storage.scroll, 0,
               policy->storage.scroll_capacity * sizeof(*policy->storage.scroll));
    if(policy->storage.values != NULL && policy->storage.value_capacity != 0)
        memset(policy->storage.values, 0,
               policy->storage.value_capacity * sizeof(*policy->storage.values));
    memset(policy, 0, sizeof(*policy));
    policy->hovered = VK_GUI_NONE32;
    policy->pressed = VK_GUI_NONE32;
    policy->drag_container = VK_GUI_NONE32;
    policy->pointer_capture = VK_GUI_NONE32;
    policy->focused_node = VK_GUI_NONE32;
}

uint8_t vk_component_policy_state_get(const vk_component_policy_t *policy, uint32_t node)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return VK_COMPONENT_STF_NONE;
    if(node >= policy->storage.state_capacity || vk_gui_node_get(policy->gui, node) == NULL)
        return VK_COMPONENT_STF_NONE;
    return policy->storage.state[node];
}

uint8_t vk_component_policy_state_query(const void *user, uint32_t node)
{
    const vk_component_policy_t *policy = (const vk_component_policy_t *)user;
    uint8_t state = vk_component_policy_state_get(policy, node);
    /* Match :active on the pressed element's ancestors without changing
     * the actual pointer target, capture, click dispatch or stored bits. */
    if(policy && policy->input_down && policy->pressed > node &&
       !(state & VK_COMPONENT_STF_DISABLED) &&
       (vk_component_policy_state_get(policy, policy->pressed) & VK_COMPONENT_STF_PRESSED)) {
        const vk_gui_node_t *ancestor = vk_gui_node_get(policy->gui, node);
        if(ancestor && policy->pressed - node < ancestor->subtree) state |= VK_COMPONENT_STF_PRESSED;
    }
    return state;
}

static bool vk_component_apply_state_bits(vk_component_policy_t *policy, uint32_t idx,
                                          uint8_t set_mask, uint8_t clear_mask)
{
    uint8_t cur = policy->storage.state[idx];
    uint8_t next = (uint8_t)((cur & (uint8_t)~clear_mask) | set_mask);
    if(next == cur) return false;
    policy->storage.state[idx] = next;
    return true;
}

void vk_component_policy_state_set(vk_component_policy_t *policy, uint32_t node, uint8_t state)
{
    (void)vk_component_policy_set_state(policy, node, state, false);
}

bool vk_component_policy_state_update(vk_component_policy_t *policy, uint32_t node,
                                      uint8_t set_mask, uint8_t clear_mask, bool recursive)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return false;
    vk_gui_ctx_t *ctx = policy->gui;
    const vk_gui_node_t *gn = vk_gui_node_get(ctx, node);
    if(gn == NULL || node >= policy->storage.state_capacity) return false;

    bool changed = vk_component_apply_state_bits(policy, node, set_mask, clear_mask);
    const bool root_changed = changed;
    if(recursive) {
        if(node < ctx->h->node_count) {
            uint32_t end = node + gn->subtree;
            if(end > ctx->h->node_count) end = ctx->h->node_count;
            if(end > policy->storage.state_capacity) end = policy->storage.state_capacity;
            /* Clearing a group can change a descendant without changing the
             * group itself. Preorder lets one interval cover each changed
             * branch while we still propagate the bits to every child. */
            uint32_t covered = root_changed ? end : node + 1u;
            for(uint32_t i = node + 1u; i < end; i++) {
                if(!vk_component_apply_state_bits(policy, i, set_mask, clear_mask)) continue;
                changed = true;
                if(i < covered) continue;
                vk_gui_repaint_node(ctx, i);
                covered = i + ctx->nodes[i].subtree;
            }
        }
        if(ctx->dyn_node_count > 0u) {
            uint32_t base = ctx->h->node_count;
            for(uint32_t s = 0u; s < ctx->storage.dyn_node_capacity; s++) {
                uint32_t d = base + s;
                if(d >= policy->storage.state_capacity) break;
                if(d == node || vk_gui_node_get(ctx, d) == NULL) continue;
                if(vk_gui_node_is_descendant(ctx, node, d) &&
                   vk_component_apply_state_bits(policy, d, set_mask, clear_mask)) {
                    changed = true;
                    if(!root_changed) vk_gui_repaint_node(ctx, d);
                }
            }
        }
    }
    if(changed) {
        ctx->dirty = true;
        if(root_changed) vk_gui_repaint_node(ctx, node);
        else if(policy->repaint_effects) policy->repaint_effects(ctx, node, policy->repaint_user);
    }
    return changed;
}

bool vk_component_policy_set_state(vk_component_policy_t *policy, uint32_t node,
                                   uint8_t state, bool recursive)
{
    return vk_component_policy_state_update(policy, node, state, UINT8_C(0xFF), recursive);
}

bool vk_component_policy_set_checked(vk_component_policy_t *policy, uint32_t node, bool on)
{
    return vk_component_policy_state_update(policy, node,
                                            on ? VK_COMPONENT_STF_CHECKED : VK_COMPONENT_STF_NONE,
                                            on ? VK_COMPONENT_STF_NONE : VK_COMPONENT_STF_CHECKED,
                                            true);
}

bool vk_component_policy_set_disabled(vk_component_policy_t *policy, uint32_t node, bool on)
{
    return vk_component_policy_state_update(policy, node,
                                            on ? VK_COMPONENT_STF_DISABLED : VK_COMPONENT_STF_NONE,
                                            on ? (uint8_t)(VK_COMPONENT_STF_HOVERED | VK_COMPONENT_STF_PRESSED)
                                               : VK_COMPONENT_STF_DISABLED,
                                            true);
}

bool vk_component_policy_set_focus(vk_component_policy_t *policy, uint32_t node, bool on)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL ||
       node >= policy->storage.state_capacity || vk_gui_node_get(policy->gui, node) == NULL)
        return false;
    const uint32_t previous = policy->focused_node;
    if(on && previous != VK_GUI_NONE32 && previous != node) {
        (void)vk_component_policy_state_update(policy, previous,
                                               VK_COMPONENT_STF_NONE,
                                               VK_COMPONENT_STF_FOCUS, true);
    }
    /* The recursive paint bit can already be set by a parent or a style
     * effect. A change of input owner does not require a paint change. */
    bool changed = vk_component_policy_state_update(policy, node,
                                                    on ? VK_COMPONENT_STF_FOCUS : VK_COMPONENT_STF_NONE,
                                                    on ? VK_COMPONENT_STF_NONE : VK_COMPONENT_STF_FOCUS,
                                                    true);
    if(on) policy->focused_node = node;
    else if(previous == node) policy->focused_node = VK_GUI_NONE32;
    return changed || previous != policy->focused_node;
}

uint32_t vk_component_policy_focused_node(const vk_component_policy_t *policy)
{
    return policy != NULL ? policy->focused_node : VK_GUI_NONE32;
}

static vk_gui_view_t vk_component_state_screen_view(const vk_component_policy_t *policy)
{
    vk_gui_view_t v = {0, 0, {0, 0, 0, 0}};
    const vk_gui_ctx_t *ctx = policy->gui;
    if(ctx == NULL || ctx->h == NULL) return v;
    v.first = 0u;
    v.count = ctx->h->node_count;
    v.viewport = (vk_gui_rect_t){0, 0, (int32_t)vk_gui_width(ctx), (int32_t)vk_gui_height(ctx)};
    uint32_t count = ctx->h->sec[VK_COMPONENT_SEC_SCREENS].size / sizeof(vk_component_screen_t);
    if(count > 0u) {
        uint32_t cur = policy->screen < count ? policy->screen : 0u;
        const vk_component_screen_t *screens =
            (const vk_component_screen_t *)vk_gui_blob_section(ctx->h, VK_COMPONENT_SEC_SCREENS);
        v.first = screens[cur].first;
        v.count = screens[cur].count;
    }
    return v;
}

uint32_t vk_component_policy_move_focus(vk_component_policy_t *policy, int32_t direction)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return VK_GUI_NONE32;

    vk_gui_view_t view = vk_component_state_screen_view(policy);
    uint32_t next = VK_GUI_NONE32;
    uint32_t cand = policy->focused_node;
    uint32_t node_cap = vk_gui_node_capacity(policy->gui);
    uint32_t total_budget = view.count + vk_gui_node_dynamic_count(policy->gui);
    for(uint32_t i = 0; i < total_budget; i++) {
        cand = vk_gui_scene_next_focusable(policy->gui, &view, cand, direction);
        if(cand == VK_GUI_NONE32) break;
        if((vk_component_policy_state_get(policy, cand) & VK_COMPONENT_STF_DISABLED) == 0u) {
            next = cand;
            break;
        }
    }

    uint32_t prev = policy->focused_node;
    if(prev != next) {
        if(prev != VK_GUI_NONE32 && prev < node_cap)
            (void)vk_component_policy_set_focus(policy, prev, false);
        policy->focused_node = next;
        if(next != VK_GUI_NONE32)
            (void)vk_component_policy_set_focus(policy, next, true);
    }
    else if(next != VK_GUI_NONE32 &&
            (vk_component_policy_state_get(policy, next) & VK_COMPONENT_STF_FOCUS) == 0u) {
        (void)vk_component_policy_set_focus(policy, next, true);
    }
    return policy->focused_node;
}

uint32_t vk_component_policy_handle_key(vk_component_policy_t *policy, const vk_backend_event_t *ev)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL || ev == NULL) return 0;

    if(ev->type == VK_BACKEND_EV_ENCODER) {
        if(ev->dy != 0) (void)vk_component_policy_move_focus(policy, ev->dy);
        return 0;
    }
    if(ev->type != VK_BACKEND_EV_KEY_DOWN) return 0;

    switch(ev->key) {
        case VK_KEY_TAB:
            (void)vk_component_policy_move_focus(policy, (ev->mods & VK_KEY_MOD_SHIFT) != 0u ? -1 : 1);
            return 0;
        case VK_KEY_DOWN:
        case VK_KEY_RIGHT:
            (void)vk_component_policy_move_focus(policy, 1);
            return 0;
        case VK_KEY_UP:
        case VK_KEY_LEFT:
            (void)vk_component_policy_move_focus(policy, -1);
            return 0;
        case VK_KEY_ENTER:
        case VK_KEY_SPACE: {
            uint32_t node = policy->focused_node;
            const vk_gui_node_t *gn = vk_gui_node_get(policy->gui, node);
            if(gn == NULL) return 0;
            vk_gui_view_t view = vk_component_state_screen_view(policy);
            uint32_t anchor = node;
            while(anchor != VK_GUI_NONE32 && vk_gui_node_is_dynamic(policy->gui, anchor)) {
                anchor = vk_gui_node_parent(policy->gui, anchor);
            }
            if(anchor == VK_GUI_NONE32 || anchor < view.first || anchor - view.first >= view.count)
                return 0;
            if((vk_component_policy_state_get(policy, node) & VK_COMPONENT_STF_DISABLED) != 0u ||
               !vk_gui_node_is_focusable(policy->gui, node, &view.viewport)) {
                return 0;
            }
            uint32_t user_id = gn->user_id;
            if(policy->pointer_event_ids.up != 0) {
                const vk_component_pointer_event_t up_ev = {
                    VK_COMPONENT_POINTER_UP, node, 0, 0
                };
                (void)vk_gui_event_dispatch(policy->gui, node, policy->pointer_event_ids.up,
                                            &up_ev, sizeof(up_ev));
            }
            return user_id;
        }
        default:
            return 0;
    }
}

bool vk_component_marquee_tick(vk_gui_ctx_t *ctx, uint32_t text_node, int32_t viewport_w,
                               uint32_t dt_ms, vk_component_marquee_t *m)
{
    if(ctx == NULL || ctx->h == NULL || m == NULL) return false;
    vk_gui_node_t n_layout;
    const vk_gui_node_t *n = vk_gui_node_layout(ctx, text_node, &n_layout);
    if(n == NULL) return false;

    int32_t vp = viewport_w > 0 ? viewport_w : (int32_t)n->w;
    int32_t text_w = (int32_t)n->w;
    if((n->flags & VK_GUI_NODE_FLAG_DYNAMIC) != 0u) {
        int32_t sw = vk_gui_text_slot_width(ctx, n->text);
        if(sw >= 0) text_w = sw;
    }

    int32_t overflow = text_w - vp;
    if(overflow <= 0) {
        if(m->offset_x != 0 || m->started) {
            m->offset_x = 0;
            m->pause_ms = 0;
            m->frac_ms = 0;
            m->at_end = false;
            m->started = false;
            vk_gui_node_properties_t props;
            if(vk_gui_node_get_properties(ctx, text_node, &props) && props.offset_x != 0) {
                props.offset_x = 0;
                (void)vk_gui_node_set_properties(ctx, text_node, &props);
            }
        }
        return false;
    }

    uint32_t speed = m->speed_px_s > 0u ? (uint32_t)m->speed_px_s : 32u;
    uint32_t dwell = m->pause_cfg_ms > 0u ? (uint32_t)m->pause_cfg_ms : 1000u;

    if(!m->started) {
        m->started = true;
        m->offset_x = 0;
        m->pause_ms = dwell;
        m->frac_ms = 0;
        m->at_end = false;
    }

    if(m->pause_ms > 0u) {
        if(dt_ms >= m->pause_ms) {
            dt_ms -= m->pause_ms;
            m->pause_ms = 0u;
            if(m->at_end) {
                m->offset_x = 0;
                m->at_end = false;
                m->pause_ms = dwell;
                m->frac_ms = 0u;
                dt_ms = 0u;
            }
        } else {
            m->pause_ms -= dt_ms;
            dt_ms = 0u;
        }
    }

    if(dt_ms > 0u && !m->at_end) {
        uint64_t accum = (uint64_t)m->frac_ms + (uint64_t)dt_ms * (uint64_t)speed;
        int32_t step = (int32_t)(accum / 1000u);
        m->frac_ms = (uint32_t)(accum % 1000u);
        if(step > 0) {
            if(m->offset_x + step >= overflow) {
                m->offset_x = overflow;
                m->at_end = true;
                m->pause_ms = dwell;
                m->frac_ms = 0u;
            } else {
                m->offset_x += step;
            }
        }
    }

    int16_t want_ox = (int16_t)(-m->offset_x);
    vk_gui_node_properties_t props;
    if(vk_gui_node_get_properties(ctx, text_node, &props) && props.offset_x != want_ox) {
        props.offset_x = want_ox;
        (void)vk_gui_node_set_properties(ctx, text_node, &props);
    }
    return true;
}

static uint32_t vk_state_screen_count(const vk_gui_ctx_t *ctx)
{
    return ctx == NULL || ctx->h == NULL
        ? 0u
        : ctx->h->sec[VK_COMPONENT_SEC_SCREENS].size / sizeof(vk_component_screen_t);
}

static void vk_state_screen_switch(vk_component_policy_t *policy, uint32_t idx)
{
    vk_gui_ctx_t *ctx = policy->gui;
    uint32_t count = vk_state_screen_count(ctx);
    if(count > 0u && idx >= count) return;
    uint32_t cur = count > 0u && policy->screen >= count ? 0u : policy->screen;
    if(cur == idx) {
        policy->screen = cur;
        return;
    }
    vk_gui_view_t view = vk_component_state_screen_view(policy);
    vk_gui_hook_nodes_leaving(ctx, view.first, view.count);
    policy->screen = idx;
    ctx->dirty = true;
    vk_gui_repaint_all(ctx);
}

uint32_t vk_component_policy_screen_current_uid(const vk_component_policy_t *policy)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL || policy->gui->nodes == NULL)
        return 0u;
    const vk_gui_ctx_t *ctx = policy->gui;
    if(ctx->h->node_count == 0u) return 0u;
    uint32_t count = vk_state_screen_count(ctx);
    if(count > 0u) {
        const vk_component_screen_t *screens =
            (const vk_component_screen_t *)vk_gui_blob_section(ctx->h, VK_COMPONENT_SEC_SCREENS);
        uint32_t cur = policy->screen < count ? policy->screen : 0u;
        uint32_t first = screens[cur].first;
        if(first < ctx->h->node_count) return ctx->nodes[first].user_id;
    }
    return ctx->nodes[0].user_id;
}

uint32_t vk_component_policy_screen_find_by_uid(const vk_component_policy_t *policy, uint32_t uid)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL || uid == 0u)
        return VK_GUI_NONE32;
    const vk_gui_ctx_t *ctx = policy->gui;
    uint32_t count = vk_state_screen_count(ctx);
    if(count == 0u) return VK_GUI_NONE32;
    const vk_component_screen_t *screens =
        (const vk_component_screen_t *)vk_gui_blob_section(ctx->h, VK_COMPONENT_SEC_SCREENS);
    for(uint32_t i = 0u; i < count; i++) {
        uint32_t first = screens[i].first;
        if(first < ctx->h->node_count && ctx->nodes[first].user_id == uid) {
            return i;
        }
    }
    return VK_GUI_NONE32;
}

bool vk_component_policy_screen_push(vk_component_policy_t *policy, uint32_t idx)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return false;
    uint32_t count = vk_state_screen_count(policy->gui);
    if(count == 0u || idx >= count) return false;
    uint32_t cur = policy->screen < count ? policy->screen : 0u;
    if(cur == idx) return true;
    if(policy->nav_depth >= VK_COMPONENT_NAV_STACK_MAX) {
        for(uint32_t i = 1u; i < VK_COMPONENT_NAV_STACK_MAX; i++) {
            policy->nav_stack[i - 1u] = policy->nav_stack[i];
        }
        policy->nav_depth = VK_COMPONENT_NAV_STACK_MAX - 1u;
    }
    policy->nav_stack[policy->nav_depth++] = cur;
    vk_state_screen_switch(policy, idx);
    return true;
}

bool vk_component_policy_screen_push_uid(vk_component_policy_t *policy, uint32_t uid)
{
    uint32_t idx = vk_component_policy_screen_find_by_uid(policy, uid);
    if(idx == VK_GUI_NONE32) return false;
    return vk_component_policy_screen_push(policy, idx);
}

bool vk_component_policy_screen_pop(vk_component_policy_t *policy)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL || policy->nav_depth == 0u)
        return false;
    uint32_t prev = policy->nav_stack[--policy->nav_depth];
    vk_state_screen_switch(policy, prev);
    return true;
}

bool vk_component_policy_screen_replace(vk_component_policy_t *policy, uint32_t idx)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return false;
    uint32_t count = vk_state_screen_count(policy->gui);
    if(count == 0u || idx >= count) return false;
    vk_state_screen_switch(policy, idx);
    return true;
}

bool vk_component_policy_screen_replace_uid(vk_component_policy_t *policy, uint32_t uid)
{
    uint32_t idx = vk_component_policy_screen_find_by_uid(policy, uid);
    if(idx == VK_GUI_NONE32) return false;
    return vk_component_policy_screen_replace(policy, idx);
}

uint32_t vk_component_policy_screen_depth(const vk_component_policy_t *policy)
{
    return policy != NULL ? (uint32_t)policy->nav_depth : 0u;
}

static void vk_overlay_position_center(vk_gui_ctx_t *ctx, uint32_t node)
{
    vk_gui_node_t n_layout;
    const vk_gui_node_t *n = vk_gui_node_layout(ctx, node, &n_layout);
    if(n == NULL || ctx->h == NULL) return;
    /* Auto-center root-level overlays authored at (0, 0) without hardcoded screen coordinates */
    if(n->x == 0 && n->y == 0 && n->w > 0 && n->h > 0 &&
       (uint32_t)n->w < vk_gui_width(ctx) && (uint32_t)n->h < vk_gui_height(ctx)) {
        int32_t cx = ((int32_t)vk_gui_width(ctx) - (int32_t)n->w) / 2;
        int32_t cy = ((int32_t)vk_gui_height(ctx) - (int32_t)n->h) / 2;
        vk_gui_node_properties_t props;
        if(!vk_gui_node_get_properties(ctx, node, &props)) memset(&props, 0, sizeof(props));
        props.offset_x = (int16_t)cx;
        props.offset_y = (int16_t)cy;
        props.hidden = false;
        (void)vk_gui_node_set_properties(ctx, node, &props);
    }
}

bool vk_component_policy_overlay_open(vk_component_policy_t *policy, uint32_t node, bool modal)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL ||
       policy->storage.overlays == NULL || policy->storage.overlay_capacity == 0u)
        return false;
    if(vk_gui_node_get(policy->gui, node) == NULL) return false;

    for(uint32_t i = 0u; i < policy->overlay_count; i++) {
        if(policy->storage.overlays[i].node == node) {
            for(uint32_t j = i + 1u; j < policy->overlay_count; j++) {
                policy->storage.overlays[j - 1u] = policy->storage.overlays[j];
            }
            policy->storage.overlays[policy->overlay_count - 1u] = (vk_component_overlay_t){
                .node = node,
                .modal = modal,
            };
            vk_overlay_position_center(policy->gui, node);
            vk_gui_node_properties_t props;
            if(vk_gui_node_get_properties(policy->gui, node, &props) && props.hidden) {
                props.hidden = false;
                (void)vk_gui_node_set_properties(policy->gui, node, &props);
            }
            vk_gui_repaint_all(policy->gui);
            return true;
        }
    }
    if(policy->overlay_count >= policy->storage.overlay_capacity) return false;
    policy->storage.overlays[policy->overlay_count++] = (vk_component_overlay_t){
        .node = node,
        .modal = modal,
    };
    vk_overlay_position_center(policy->gui, node);
    vk_gui_node_properties_t props;
    if(vk_gui_node_get_properties(policy->gui, node, &props) && props.hidden) {
        props.hidden = false;
        (void)vk_gui_node_set_properties(policy->gui, node, &props);
    }
    vk_gui_repaint_all(policy->gui);
    return true;
}

bool vk_component_policy_overlay_open_anchored(vk_component_policy_t *policy, uint32_t node,
                                               uint32_t anchor_node, bool modal)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return false;
    vk_gui_node_t n_layout;
    const vk_gui_node_t *n = vk_gui_node_layout(policy->gui, node, &n_layout);
    if(n == NULL) return false;

    if(anchor_node == VK_GUI_NONE32) {
        return vk_component_policy_overlay_open(policy, node, modal);
    }

    int32_t vp_w = (int32_t)vk_gui_width(policy->gui);
    int32_t vp_h = (int32_t)vk_gui_height(policy->gui);
    vk_gui_rect_t vp = { 0, 0, vp_w, vp_h };
    vk_gui_node_geometry_t ag;
    if(!vk_gui_node_get_geometry_in(policy->gui, anchor_node, &vp, &ag)) {
        return vk_component_policy_overlay_open(policy, node, modal);
    }

    int32_t ov_w = (int32_t)n->w;
    int32_t ov_h = (int32_t)n->h;
    int32_t gap = 6;
    int32_t pad = 8;

    int32_t tx = ag.bounds.x;
    int32_t ty = ag.bounds.y + ag.bounds.h + gap;
    if(ty + ov_h > vp_h - pad) {
        ty = ag.bounds.y - ov_h - gap;
    }
    if(ty < pad) ty = pad;
    if(ty + ov_h > vp_h - pad) ty = vp_h - ov_h - pad;
    if(tx + ov_w > vp_w - pad) tx = vp_w - ov_w - pad;
    if(tx < pad) tx = pad;

    vk_gui_node_properties_t props;
    if(!vk_gui_node_get_properties(policy->gui, node, &props)) memset(&props, 0, sizeof(props));
    props.offset_x = (int16_t)(tx - (int32_t)n->x);
    props.offset_y = (int16_t)(ty - (int32_t)n->y);
    props.hidden = false;
    (void)vk_gui_node_set_properties(policy->gui, node, &props);

    /* Register overlay without re-centering */
    for(uint32_t i = 0u; i < policy->overlay_count; i++) {
        if(policy->storage.overlays[i].node == node) {
            for(uint32_t j = i + 1u; j < policy->overlay_count; j++) {
                policy->storage.overlays[j - 1u] = policy->storage.overlays[j];
            }
            policy->storage.overlays[policy->overlay_count - 1u] = (vk_component_overlay_t){
                .node = node,
                .modal = modal,
            };
            vk_gui_repaint_all(policy->gui);
            return true;
        }
    }
    if(policy->overlay_count >= policy->storage.overlay_capacity) return false;
    policy->storage.overlays[policy->overlay_count++] = (vk_component_overlay_t){
        .node = node,
        .modal = modal,
    };
    vk_gui_repaint_all(policy->gui);
    return true;
}

bool vk_component_policy_overlay_close(vk_component_policy_t *policy, uint32_t node)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL ||
       policy->storage.overlays == NULL)
        return false;
    for(uint32_t i = 0u; i < policy->overlay_count; i++) {
        if(policy->storage.overlays[i].node == node) {
            for(uint32_t j = i + 1u; j < policy->overlay_count; j++) {
                policy->storage.overlays[j - 1u] = policy->storage.overlays[j];
            }
            policy->overlay_count--;
            vk_gui_node_properties_t props;
            if(vk_gui_node_get_properties(policy->gui, node, &props) && !props.hidden) {
                props.hidden = true;
                (void)vk_gui_node_set_properties(policy->gui, node, &props);
            }
            vk_gui_repaint_all(policy->gui);
            return true;
        }
    }
    return false;
}

bool vk_component_policy_overlay_close_top(vk_component_policy_t *policy)
{
    if(policy == NULL || policy->overlay_count == 0u || policy->storage.overlays == NULL)
        return false;
    uint32_t top_node = policy->storage.overlays[policy->overlay_count - 1u].node;
    return vk_component_policy_overlay_close(policy, top_node);
}

uint32_t vk_component_policy_overlay_count(const vk_component_policy_t *policy)
{
    return policy != NULL ? policy->overlay_count : 0u;
}

bool vk_component_policy_select_child(vk_component_policy_t *policy, uint32_t container,
                                      int32_t index, uint8_t mode)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return false;
    vk_gui_ctx_t *ctx = policy->gui;
    if(container >= ctx->h->node_count || mode > 1u) return false;
    const vk_gui_node_t *p = &ctx->nodes[container];
    uint32_t end = container + (p->subtree > 0u ? p->subtree : 1u);
    if(end > ctx->h->node_count) end = ctx->h->node_count;

    /* An incoming child may release the only slot available to hide the
     * outgoing one. Check the final count before mutating either branch. */
    uint32_t required = ctx->override_count;
    uint32_t show = VK_GUI_NONE32;
    uint32_t first = VK_GUI_NONE32;
    int32_t idx = 0;
    for(uint32_t c = container + 1u; c < end; ) {
        const vk_gui_node_t *cn = &ctx->nodes[c];
        uint32_t sub = cn->subtree > 0u ? cn->subtree : 1u;
        bool match = (idx == index);
        if(mode == 1u) {
            (void)vk_component_policy_set_checked(policy, c, match);
        } else {
            if(match) show = c;
            if(vk_gui_scene_plan_hidden(ctx, c, !match, &required) && first == VK_GUI_NONE32)
                first = c;
        }
        idx++;
        c += sub;
    }
    if(first == VK_GUI_NONE32) return true;
    if(required > ctx->storage.override_capacity) return false;

    /* Direct children share the same reflow ancestors. Capture paint extents
     * around the whole edit, then solve layout once for the final selection.
     * The geometry setters already invalidate old and new subtree bounds. */
    uint32_t root = vk_gui_reflow_root(ctx, first);
    uint32_t scope = root == VK_GUI_NONE32 ? container : root;
    if(policy->repaint_effects) policy->repaint_effects(ctx, scope, policy->repaint_user);
    vk_gui_node_properties_t props;
    if(show != VK_GUI_NONE32 && vk_gui_node_get_properties(ctx, show, &props) && props.hidden) {
        props.hidden = false;
        if(!vk_gui_node_set_properties(ctx, show, &props)) return false;
    }
    for(uint32_t c = first; c < end; ) {
        if(c != show && vk_gui_node_get_properties(ctx, c, &props) && !props.hidden) {
            props.hidden = true;
            if(!vk_gui_node_set_properties(ctx, c, &props)) return false;
        }
        uint32_t sub = ctx->nodes[c].subtree;
        c += sub ? sub : 1u;
    }
    if(root != VK_GUI_NONE32) vk_gui_reflow_from(ctx, root);
    if(policy->repaint_effects) policy->repaint_effects(ctx, scope, policy->repaint_user);
    return true;
}

/* Named VKB timers and independent handles share the same workspace and clock. */
static bool timer_register(vk_component_policy_t *policy, uint32_t event_id,
                           uint32_t delay_ms, bool repeat, vk_timer_handle_t *handle)
{
    if(!policy || !event_id) return false;
    vk_component_timer_t *slots = policy->storage.timers;
    vk_component_timer_t *chosen = NULL;
    for(uint32_t i = 0; slots && i < policy->storage.timer_capacity; ++i) {
        vk_component_timer_t *t = &slots[i];
        if(t->active) {
            if(!handle && !t->independent && t->event_id == event_id) {
                chosen = t;
                break;
            }
        } else if(!chosen) {
            /* Do not alias a stale handle on generation wrap. */
            if(handle && t->generation == (UINT32_MAX >> 3)) continue;
            chosen = t;
            if(handle) break;
        }
    }
    if(!chosen) {
        policy->timer_overflow = true;
        return false;
    }
    chosen->event_id = event_id;
    chosen->remaining_ms = delay_ms;
    chosen->period_ms = repeat ? (delay_ms ? delay_ms : 1u) : 0u;
    chosen->active = true;
    chosen->pending = false;
    chosen->independent = handle != NULL;
    if(handle) {
        ++chosen->generation;
        *handle = (vk_timer_handle_t){(uint32_t)(chosen - slots), chosen->generation};
    }
    return true;
}

bool vk_component_policy_timer_set(vk_component_policy_t *policy, uint32_t event_id,
                                   uint32_t delay_ms, bool repeat)
{
    return timer_register(policy, event_id, delay_ms, repeat, NULL);
}

bool vk_component_policy_timer_start(vk_component_policy_t *policy, uint32_t event_id,
                                     uint32_t delay_ms, bool repeat, vk_timer_handle_t *out)
{
    return out && timer_register(policy, event_id, delay_ms, repeat, out);
}

bool vk_component_policy_timer_stop(vk_component_policy_t *policy, vk_timer_handle_t handle)
{
    if(!policy || !policy->storage.timers || handle.slot >= policy->storage.timer_capacity)
        return false;
    vk_component_timer_t *t = &policy->storage.timers[handle.slot];
    if(!t->active || !t->independent || t->generation != handle.generation) return false;
    t->active = t->pending = false;
    return true;
}

bool vk_component_policy_timer_cancel(vk_component_policy_t *policy, uint32_t event_id)
{
    if(!policy || !policy->storage.timers) return false;
    for(uint32_t i = 0; i < policy->storage.timer_capacity; ++i) {
        vk_component_timer_t *t = &policy->storage.timers[i];
        if(t->active && !t->independent && t->event_id == event_id) {
            t->active = t->pending = false;
            return true;
        }
    }
    return false;
}

bool vk_component_policy_timer_next(const vk_component_policy_t *policy, uint32_t *delay_ms)
{
    if(!policy || !policy->storage.timers || !delay_ms) return false;
    bool found = false;
    uint32_t wait = UINT32_MAX;
    for(uint32_t i = 0; i < policy->storage.timer_capacity; ++i) {
        const vk_component_timer_t *t = &policy->storage.timers[i];
        if(!t->active) continue;
        found = true;
        if(t->pending) { wait = 0; break; }
        if(t->remaining_ms < wait) wait = t->remaining_ms;
    }
    if(found) *delay_ms = wait;
    return found;
}

/* Mark once before any callback. Lateness orders overdue timers and keeps
 * periodic registrations on phase without replaying missed intervals. */
bool vk_component_policy_timer_begin(vk_component_policy_t *policy, uint32_t dt,
                                     vk_timer_batch_t *batch)
{
    if(!policy || !policy->storage.timers) return false;
    bool ready = false;
    uint32_t oldest = 0;
    for(uint32_t i = 0; i < policy->storage.timer_capacity; ++i) {
        vk_component_timer_t *t = &policy->storage.timers[i];
        if(!t->active) continue;
        if(t->pending) {
            uint32_t late = t->remaining_ms + dt;
            t->remaining_ms = late < dt ? UINT32_MAX : late;
        } else if(dt >= t->remaining_ms) {
            t->remaining_ms = dt - t->remaining_ms;
            t->pending = true;
        } else {
            t->remaining_ms -= dt;
            continue;
        }
        if(t->remaining_ms > oldest) oldest = t->remaining_ms;
        ready = true;
    }
    if(ready && batch) *batch = (vk_timer_batch_t){.late=oldest};
    return ready;
}

/* One pass per distinct deadline. Cancellation or a new registration clears
 * pending, so a stale event cannot be delivered after a callback reuses a slot. */
uint32_t vk_component_policy_timer_take(vk_component_policy_t *policy, vk_timer_batch_t *batch)
{
    if(!policy || !policy->storage.timers || !batch) return 0;
    for(;;) {
        while(batch->index < policy->storage.timer_capacity) {
            vk_component_timer_t *t = &policy->storage.timers[batch->index++];
            if(!t->pending) continue;
            if(t->remaining_ms != batch->late) {
                if(t->remaining_ms > batch->next) batch->next = t->remaining_ms;
                batch->more = true;
                continue;
            }
            t->pending = false;
            t->active = t->period_ms != 0;
            if(t->active)
                t->remaining_ms = t->period_ms - (batch->late ? batch->late % t->period_ms : 0u);
            return t->event_id;
        }
        if(!batch->more) return 0;
        *batch = (vk_timer_batch_t){.late=batch->next};
    }
}

uint32_t vk_component_policy_timer_tick(vk_component_policy_t *policy, uint32_t dt_ms,
                                        uint32_t *out_events, uint32_t max_events)
{
    vk_timer_batch_t batch;
    uint32_t count = 0;
    if(vk_component_policy_timer_begin(policy, dt_ms, &batch) && out_events) {
        while(count < max_events) {
            uint32_t event = vk_component_policy_timer_take(policy, &batch);
            if(!event) break;
            out_events[count++] = event;
        }
    }
    return count;
}

bool vk_component_policy_timer_active(const vk_component_policy_t *policy)
{
    if(policy == NULL || policy->storage.timers == NULL) return false;
    for(uint32_t i = 0u; i < policy->storage.timer_capacity; i++) {
        if(policy->storage.timers[i].active) return true;
    }
    return false;
}
