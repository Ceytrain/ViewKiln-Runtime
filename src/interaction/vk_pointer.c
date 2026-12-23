#include <stddef.h>
#include "viewkiln/asset/vk_policy_blob.h"
#include "vk_state_internal.h"
#include "vk_page_internal.h"

static void vk_component_set_hover(vk_component_policy_t *policy, uint32_t node);

static uint8_t vk_component_node_state(const vk_component_policy_t *policy, uint32_t node)
{
    return node < policy->storage.state_capacity ? policy->storage.state[node] : VK_COMPONENT_STF_NONE;
}

static void vk_component_reset_targets(vk_component_policy_t *policy)
{
    policy->hovered = VK_GUI_NONE32;
    policy->pressed = VK_GUI_NONE32;
    policy->pointer_capture = VK_GUI_NONE32;
    policy->dragging = false;
    policy->input_down = false;
    policy->click_suppressed = false;
    policy->long_press_fired = false;
    policy->press_hold_ms = 0u;
    policy->last_swipe_uid = VK_GUI_NONE32;
    policy->last_swipe_dir = (uint8_t)VK_COMPONENT_SWIPE_NONE;
    policy->last_click_uid = VK_GUI_NONE32;
    policy->last_click_age_ms = UINT32_MAX;
    policy->last_dblclick_uid = VK_GUI_NONE32;
    policy->drag_container = VK_GUI_NONE32;
}

static bool vk_component_contains_node(uint32_t first, uint32_t count, uint32_t node)
{
    return node >= first && node - first < count;
}

static void vk_component_pointer_nodes_leaving(vk_gui_ctx_t *ctx, uint32_t first, uint32_t count, void *user)
{
    (void)ctx;
    vk_component_policy_t *policy = user;
    if(vk_component_contains_node(first, count, policy->pressed) ||
       vk_component_contains_node(first, count, policy->pointer_capture) ||
       vk_component_contains_node(first, count, policy->drag_container)) {
        vk_component_policy_pointer_cancel(policy);
    }
    else if(vk_component_contains_node(first, count, policy->hovered)) {
        vk_component_set_hover(policy, VK_GUI_NONE32);
    }
}

static vk_component_policy_t *vk_component_prepare_pointer(vk_component_policy_t *policy)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return NULL;
    if(policy->pointer_lifecycle.leaving != NULL) return policy;
    vk_component_reset_targets(policy);
    policy->pointer_lifecycle.leaving = vk_component_pointer_nodes_leaving;
    policy->pointer_lifecycle.user = policy;
    vk_gui_hook_subscribe(policy->gui, &policy->pointer_lifecycle);
    return policy;
}

static void vk_component_emit_pointer(const vk_component_policy_t *policy,
                         vk_component_pointer_event_kind_t kind, uint32_t target)
{
    if(target == VK_GUI_NONE32) return;
    vk_gui_ctx_t *ctx = policy->gui;
    const vk_component_pointer_event_t event = {kind, target, policy->pointer_x, policy->pointer_y};
    if(policy->pointer_dispatch_enabled) {
        const vk_gui_event_id_t ids[] = {policy->pointer_event_ids.down, policy->pointer_event_ids.move,
                                     policy->pointer_event_ids.up, policy->pointer_event_ids.cancel};
        if(vk_gui_event_dispatch(ctx, target, ids[kind], &event, sizeof(event))) return;
    }
    if(policy->pointer_handler) policy->pointer_handler(ctx, &event, policy->pointer_user);
}

void vk_component_policy_pointer_set_event_ids(vk_component_policy_t *policy,
                                               const vk_component_pointer_event_ids_t *ids)
{
    policy = vk_component_prepare_pointer(policy);
    if(policy == NULL) return;
    if(policy->input_down) vk_component_policy_pointer_cancel(policy);
    if(ids != NULL) policy->pointer_event_ids = *ids;
    policy->pointer_dispatch_enabled = ids != NULL;
}

void vk_component_policy_pointer_set_handler(vk_component_policy_t *policy,
                                             vk_component_pointer_handler_t handler, void *user)
{
    policy = vk_component_prepare_pointer(policy);
    if(policy == NULL) return;
    if(policy->pointer_handler == handler && policy->pointer_user == user) return;
    if(policy->input_down) vk_component_policy_pointer_cancel(policy);
    policy->pointer_handler = handler;
    policy->pointer_user = user;
}

bool vk_component_policy_pointer_capture(vk_component_policy_t *policy, uint32_t node)
{
    if(policy == NULL || policy->gui == NULL || !policy->input_down || policy->dragging ||
       node == VK_GUI_NONE32 || policy->pressed != node)
        return false;
    policy->pointer_capture = node;
    return true;
}

typedef struct {
    const vk_component_policy_t *policy;
    uint32_t node, order;
} policy_hit_t;

static bool vk_component_select_hit(uint32_t node, uint32_t order, void *user)
{
    policy_hit_t *hit = user;
    if((vk_component_node_state(hit->policy, node) & VK_COMPONENT_STF_DISABLED) == 0u &&
       (hit->node == VK_GUI_NONE32 || order >= hit->order)) {
        hit->node = node;
        hit->order = order;
    }
    return true;
}

static uint32_t vk_component_hit_test(const vk_component_policy_t *policy, int32_t x, int32_t y)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return VK_GUI_NONE32;
    vk_gui_view_t view = vk_component_policy_page_view(policy);
    policy_hit_t hit = {.policy = policy, .node = VK_GUI_NONE32};
    if(policy->overlay_count > 0u && policy->storage.overlays != NULL) {
        vk_gui_layer_t layers[17];
        uint32_t lc = 0u;
        layers[lc++] = (vk_gui_layer_t){ .view = view, .modal = false };
        const vk_gui_rect_t full_vp = {
            0, 0, (int32_t)vk_gui_width(policy->gui), (int32_t)vk_gui_height(policy->gui)
        };
        for(uint32_t i = 0u; i < policy->overlay_count && lc < 17u; i++) {
            uint32_t onode = policy->storage.overlays[i].node;
            const vk_gui_node_t *gn = vk_gui_node_get(policy->gui, onode);
            if(gn == NULL) continue;
            layers[lc++] = (vk_gui_layer_t){
                .view = { onode, gn->subtree, full_vp },
                .modal = policy->storage.overlays[i].modal,
            };
        }
        (void)vk_gui_hit_layers_visit(policy->gui, layers, lc, x, y, NULL, vk_component_select_hit, &hit);
        return hit.node;
    }
    vk_gui_visit_hits(policy->gui, &view, x, y, vk_component_select_hit, &hit);
    return hit.node;
}

static uint32_t vk_component_scroll_container_at(const vk_component_policy_t *policy, int32_t x, int32_t y)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL ||
       policy->storage.scroll == NULL) return VK_GUI_NONE32;
    vk_gui_view_t view = vk_component_policy_page_view(policy);
    uint32_t best = VK_GUI_NONE32;
    for(uint32_t k = 0; k < policy->storage.scroll_capacity; k++) {
        const vk_component_scroll_t *scroll = &policy->storage.scroll[k];
        if(!scroll->used || !vk_component_contains_node(view.first, view.count, scroll->first)) continue;
        vk_gui_node_geometry_t geometry;
        if(!vk_gui_node_get_geometry_in(policy->gui, scroll->first, &view.viewport, &geometry) ||
           !geometry.visible || !vk_gui_rect_contains(&geometry.bounds, x, y) ||
           !vk_gui_rect_contains(&geometry.clip, x, y)) continue;
        if(best == VK_GUI_NONE32 || scroll->first > best) best = scroll->first;
    }
    return best;
}

bool vk_component_policy_pointer_scroll_xy_at(vk_component_policy_t *policy,
                                              int32_t x, int32_t y, int32_t dx, int32_t dy)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return false;
    uint32_t node = vk_component_scroll_container_at(policy, x, y);
    if(node == VK_GUI_NONE32) return false;
    /* Map vertical wheel onto horizontal-only containers automatically for ergonomic mouse scroll */
    if(dx == 0 && dy != 0 && policy->storage.scroll != NULL) {
        for(uint32_t k = 0; k < policy->storage.scroll_capacity; k++) {
            const vk_component_scroll_t *sc = &policy->storage.scroll[k];
            if(sc->used && sc->first == node) {
                if(sc->axes == VK_COMPONENT_SCROLL_AXIS_X) {
                    dx = dy;
                    dy = 0;
                }
                break;
            }
        }
    }
    return vk_component_policy_scroll_node_xy(policy, node, dx, dy);
}

bool vk_component_policy_pointer_scroll_at(vk_component_policy_t *policy, int32_t x, int32_t y, int32_t dy)
{
    return vk_component_policy_pointer_scroll_xy_at(policy, x, y, 0, dy);
}

static uint32_t vk_component_bubble_uid(const vk_gui_ctx_t *ctx, uint32_t n)
{
    while(n != VK_GUI_NONE32) {
        const vk_gui_node_t *gn = vk_gui_node_get(ctx, n);
        if(gn != NULL && gn->user_id != 0 && (gn->flags & VK_GUI_NODE_FLAG_SCROLL_THUMB) == 0u)
            return gn->user_id;
        n = vk_gui_node_parent(ctx, n);
    }
    return VK_GUI_NONE32;
}

uint32_t vk_component_policy_pointer_hit_user_id(const vk_component_policy_t *policy, int32_t x, int32_t y)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return VK_GUI_NONE32;
    return vk_component_bubble_uid(policy->gui, vk_component_hit_test(policy, x, y));
}

static void vk_component_set_hover(vk_component_policy_t *policy, uint32_t node)
{
    if(policy->hovered == node) return;
    vk_gui_ctx_t *ctx = policy->gui;

    for(uint32_t current = policy->hovered; current != VK_GUI_NONE32;
        current = vk_gui_node_parent(ctx, current)) {
        (void)vk_component_policy_state_update(policy, current, VK_COMPONENT_STF_NONE,
                                               VK_COMPONENT_STF_HOVERED, false);
    }

    policy->hovered = node;

    for(uint32_t current = node; current != VK_GUI_NONE32;
        current = vk_gui_node_parent(ctx, current)) {
        if((vk_component_node_state(policy, current) & VK_COMPONENT_STF_DISABLED) != 0u) continue;
        (void)vk_component_policy_state_update(policy, current, VK_COMPONENT_STF_HOVERED,
                                               VK_COMPONENT_STF_NONE, false);
    }
}

void vk_component_policy_pointer_set_mode(vk_component_policy_t *policy, vk_component_input_t mode)
{
    policy = vk_component_prepare_pointer(policy);
    if(policy == NULL) return;
    policy->input_mode = (uint8_t)mode;

    if(mode == VK_COMPONENT_INPUT_TOUCH) vk_component_set_hover(policy, VK_GUI_NONE32);
}

bool vk_component_policy_pointer_move(vk_component_policy_t *policy, int32_t x, int32_t y)
{
    policy = vk_component_prepare_pointer(policy);
    if(policy == NULL) return false;
    policy->pointer_x = x;
    policy->pointer_y = y;
    if(policy->input_down) {
        if(!policy->dragging) {
            vk_component_emit_pointer(policy, VK_COMPONENT_POINTER_MOVE, policy->pressed);
            if(policy->pointer_capture != VK_GUI_NONE32) return false;
            int32_t dx = x - policy->down_x;
            int32_t dy = y - policy->down_y;
            if(dx < 0) dx = -dx;
            if(dy < 0) dy = -dy;
            if(dx <= VK_GUI_TOUCH_SLOP && dy <= VK_GUI_TOUCH_SLOP) {
                policy->drag_x = x;
                policy->drag_y = y;
                return false;
            }
            policy->dragging = true;

            if(policy->pressed != VK_GUI_NONE32) {
                (void)vk_component_policy_state_update(policy, policy->pressed, VK_COMPONENT_STF_NONE,
                                                       VK_COMPONENT_STF_PRESSED, false);
            }
            vk_component_emit_pointer(policy, VK_COMPONENT_POINTER_CANCEL, policy->pressed);
        }

        int32_t sdx = policy->drag_x - x;
        int32_t sdy = policy->drag_y - y;
        policy->drag_x = x;
        policy->drag_y = y;

        if((sdx != 0 || sdy != 0) && policy->drag_container != VK_GUI_NONE32)
            vk_component_policy_scroll_drag_xy(policy, policy->drag_container, sdx, sdy);
        return true;
    }

    if(policy->input_mode == VK_COMPONENT_INPUT_MOUSE)
        vk_component_set_hover(policy, vk_component_hit_test(policy, x, y));
    return false;
}

void vk_component_policy_pointer_down(vk_component_policy_t *policy, int32_t x, int32_t y)
{
    policy = vk_component_prepare_pointer(policy);
    if(policy == NULL) return;
    if(policy->input_down) vk_component_policy_pointer_cancel(policy);
    uint32_t hit = vk_component_hit_test(policy, x, y);

    if(policy->overlay_count > 0u && policy->storage.overlays != NULL &&
       policy->storage.overlays[policy->overlay_count - 1u].modal &&
       hit == VK_GUI_NONE32) {
        (void)vk_component_policy_overlay_close_top(policy);
        policy->pointer_x = x;
        policy->pointer_y = y;
        return;
    }

    policy->pointer_x = x;
    policy->pointer_y = y;
    policy->down_x = x;
    policy->down_y = y;
    policy->drag_x = x;
    policy->drag_y = y;
    policy->dragging = false;
    policy->input_down = true;
    policy->click_suppressed = false;
    policy->long_press_fired = false;
    policy->press_hold_ms = 0u;
    policy->last_swipe_uid = VK_GUI_NONE32;
    policy->last_swipe_dir = (uint8_t)VK_COMPONENT_SWIPE_NONE;

    policy->drag_container = vk_component_scroll_container_at(policy, x, y);
    if(policy->drag_container != VK_GUI_NONE32 &&
       vk_component_policy_scroll_stop(policy, policy->drag_container)) {

        policy->click_suppressed = true;
    }

    if(policy->input_mode == VK_COMPONENT_INPUT_TOUCH) policy->hovered = hit;
    else vk_component_set_hover(policy, hit);

    policy->pressed = hit;
    if(hit != VK_GUI_NONE32 &&
       (vk_component_node_state(policy, hit) & VK_COMPONENT_STF_DISABLED) == 0u) {
        (void)vk_component_policy_state_update(policy, hit, VK_COMPONENT_STF_PRESSED,
                                               VK_COMPONENT_STF_NONE, false);
    }
    vk_component_emit_pointer(policy, VK_COMPONENT_POINTER_DOWN, hit);
}

uint32_t vk_component_policy_pointer_up(vk_component_policy_t *policy, int32_t x, int32_t y)
{
    policy = vk_component_prepare_pointer(policy);
    if(policy == NULL) return VK_GUI_NONE32;
    vk_gui_ctx_t *ctx = policy->gui;
    uint32_t prev = policy->pressed;
    bool was_drag = policy->dragging;
    bool suppressed = policy->click_suppressed;
    uint32_t captured = policy->pointer_capture;
    uint32_t drag_scroll = policy->drag_container;

    policy->pointer_x = x;
    policy->pointer_y = y;
    policy->pressed = VK_GUI_NONE32;
    policy->pointer_capture = VK_GUI_NONE32;
    policy->dragging = false;
    policy->input_down = false;
    policy->click_suppressed = false;
    policy->long_press_fired = false;
    policy->press_hold_ms = 0u;
    policy->last_swipe_uid = VK_GUI_NONE32;
    policy->last_swipe_dir = (uint8_t)VK_COMPONENT_SWIPE_NONE;
    policy->drag_container = VK_GUI_NONE32;
    if(drag_scroll != VK_GUI_NONE32) {
        vk_component_policy_scroll_release(policy, drag_scroll, was_drag);
    }

    if(was_drag && drag_scroll == VK_GUI_NONE32 && captured == VK_GUI_NONE32 && !suppressed) {
        int32_t sdx = x - policy->down_x;
        int32_t sdy = y - policy->down_y;
        int32_t adx = sdx < 0 ? -sdx : sdx;
        int32_t ady = sdy < 0 ? -sdy : sdy;
        if(adx >= VK_GUI_SWIPE_THRESHOLD || ady >= VK_GUI_SWIPE_THRESHOLD) {
            uint8_t dir = (adx >= ady)
                ? (uint8_t)(sdx < 0 ? VK_COMPONENT_SWIPE_LEFT : VK_COMPONENT_SWIPE_RIGHT)
                : (uint8_t)(sdy < 0 ? VK_COMPONENT_SWIPE_UP : VK_COMPONENT_SWIPE_DOWN);
            policy->last_swipe_dir = dir;
            policy->last_swipe_uid = prev != VK_GUI_NONE32
                ? vk_component_bubble_uid(ctx, prev)
                : VK_GUI_NONE32;
        }
    }

    if(captured != VK_GUI_NONE32) {
        vk_component_set_hover(policy, VK_GUI_NONE32);
        if(prev != VK_GUI_NONE32) {
            (void)vk_component_policy_state_update(policy, prev, VK_COMPONENT_STF_NONE,
                                                   VK_COMPONENT_STF_PRESSED, false);
        }
        vk_component_emit_pointer(policy, VK_COMPONENT_POINTER_UP, captured);
        return VK_GUI_NONE32;
    }

    uint32_t hit = vk_component_hit_test(policy, x, y);
    if(prev != VK_GUI_NONE32) {
        (void)vk_component_policy_state_update(policy, prev, VK_COMPONENT_STF_NONE,
                                               VK_COMPONENT_STF_PRESSED, false);
    }

    if(policy->input_mode == VK_COMPONENT_INPUT_TOUCH) {

        vk_component_set_hover(policy, VK_GUI_NONE32);
    }
    else if(policy->hovered != hit) {
        vk_component_set_hover(policy, hit);
    }
    else {

        for(uint32_t current = hit; current != VK_GUI_NONE32;
            current = vk_gui_node_parent(ctx, current)) {
            if((vk_component_node_state(policy, current) & VK_COMPONENT_STF_DISABLED) != 0u) continue;
            (void)vk_component_policy_state_update(policy, current, VK_COMPONENT_STF_HOVERED,
                                                   VK_COMPONENT_STF_NONE, false);
        }
    }

    if(was_drag || suppressed) return VK_GUI_NONE32;
    uint32_t click = prev != VK_GUI_NONE32 && prev == hit ? vk_component_bubble_uid(ctx, prev) : VK_GUI_NONE32;
    policy->last_dblclick_uid = VK_GUI_NONE32;
    if(click != VK_GUI_NONE32 && click != 0u) {
        int32_t cdx = x - policy->last_click_x;
        int32_t cdy = y - policy->last_click_y;
        if(cdx < 0) cdx = -cdx;
        if(cdy < 0) cdy = -cdy;
        if(policy->last_click_uid == click &&
           policy->last_click_age_ms <= VK_GUI_DBLCLICK_MS &&
           cdx <= VK_GUI_DBLCLICK_SLOP && cdy <= VK_GUI_DBLCLICK_SLOP) {
            policy->last_dblclick_uid = click;
            policy->last_click_uid = VK_GUI_NONE32;
            policy->last_click_age_ms = UINT32_MAX;
        } else {
            policy->last_click_uid = click;
            policy->last_click_age_ms = 0u;
            policy->last_click_x = x;
            policy->last_click_y = y;
        }
    }
    vk_component_emit_pointer(policy, VK_COMPONENT_POINTER_UP, prev);
    return click;
}

void vk_component_policy_pointer_cancel(vk_component_policy_t *policy)
{
    policy = vk_component_prepare_pointer(policy);
    if(policy == NULL) return;
    uint32_t target = policy->input_down && !policy->dragging ? policy->pressed : VK_GUI_NONE32;
    uint32_t drag_scroll = policy->dragging ? policy->drag_container : VK_GUI_NONE32;
    vk_component_set_hover(policy, VK_GUI_NONE32);
    if(policy->pressed != VK_GUI_NONE32) {
        (void)vk_component_policy_state_update(policy, policy->pressed, VK_COMPONENT_STF_NONE,
                                               VK_COMPONENT_STF_PRESSED, false);
    }
    vk_component_reset_targets(policy);
    if(drag_scroll != VK_GUI_NONE32) {
        vk_component_policy_scroll_release(policy, drag_scroll, false);
    }
    vk_component_emit_pointer(policy, VK_COMPONENT_POINTER_CANCEL, target);
}

uint32_t vk_component_policy_pointer_tick(vk_component_policy_t *policy, uint32_t dt_ms)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return VK_GUI_NONE32;
    if(policy->last_click_uid != VK_GUI_NONE32) {
        if(dt_ms > UINT32_MAX - policy->last_click_age_ms) policy->last_click_age_ms = UINT32_MAX;
        else policy->last_click_age_ms += dt_ms;
    }
    if(!policy->input_down || policy->dragging || policy->click_suppressed ||
       policy->long_press_fired || policy->pressed == VK_GUI_NONE32 ||
       policy->pointer_capture != VK_GUI_NONE32) {
        return VK_GUI_NONE32;
    }
    if(dt_ms > UINT32_MAX - policy->press_hold_ms) policy->press_hold_ms = UINT32_MAX;
    else policy->press_hold_ms += dt_ms;
    if(policy->press_hold_ms >= VK_GUI_LONG_PRESS_MS) {
        policy->long_press_fired = true;
        policy->click_suppressed = true;
        return vk_component_bubble_uid(policy->gui, policy->pressed);
    }
    return VK_GUI_NONE32;
}

bool vk_component_policy_pointer_take_swipe(vk_component_policy_t *policy,
                                            uint32_t *out_uid, uint8_t *out_dir)
{
    if(policy == NULL || policy->last_swipe_dir == (uint8_t)VK_COMPONENT_SWIPE_NONE) return false;
    if(out_uid != NULL) *out_uid = policy->last_swipe_uid;
    if(out_dir != NULL) *out_dir = policy->last_swipe_dir;
    policy->last_swipe_uid = VK_GUI_NONE32;
    policy->last_swipe_dir = (uint8_t)VK_COMPONENT_SWIPE_NONE;
    return true;
}

bool vk_component_policy_pointer_take_dblclick(vk_component_policy_t *policy,
                                               uint32_t *out_uid)
{
    if(policy == NULL || policy->last_dblclick_uid == VK_GUI_NONE32) return false;
    if(out_uid != NULL) *out_uid = policy->last_dblclick_uid;
    policy->last_dblclick_uid = VK_GUI_NONE32;
    return true;
}

void vk_component_policy_pointer_leave(vk_component_policy_t *policy)
{
    vk_component_policy_pointer_cancel(policy);
}
