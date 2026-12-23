#include "viewkiln/asset/vk_policy_blob.h"
#include "viewkiln/interaction/vk_input.h"

vk_input_result_t vk_input_route(vk_component_policy_t *policy, vk_component_range_set_t *numeric,
                                 vk_component_text_edit_set_t *edits, const vk_backend_event_t *e)
{
    vk_input_result_t r = {.activation = VK_GUI_NONE32};
    if(!policy || !e) return r;
    bool active = vk_component_range_active(numeric);
    switch(e->type) {
        case VK_BACKEND_EV_DOWN:
            if(active || policy->input_down) break;
            r.captured = vk_component_range_pointer_down(numeric, e->x, e->y);
            if(!r.captured && !(edits && vk_component_text_edit_pointer_down(edits, e->x, e->y)))
                vk_component_policy_pointer_down(policy, e->x, e->y);
            r.handled = true;
            break;
        case VK_BACKEND_EV_MOVE:
            r.captured = active;
            if(active) {
                (void)vk_component_range_pointer_move(numeric, e->x, e->y);
                r.handled = true;
            } else r.handled = vk_component_policy_pointer_move(policy, e->x, e->y);
            break;
        case VK_BACKEND_EV_UP:
            r.captured = vk_component_range_pointer_up(numeric, e->x, e->y);
            if(!r.captured) r.activation = vk_component_policy_pointer_up(policy, e->x, e->y);
            r.handled = true;
            break;
        case VK_BACKEND_EV_CANCEL:
            vk_component_range_cancel(numeric);
            vk_component_policy_pointer_cancel(policy);
            r.handled = true;
            break;
        case VK_BACKEND_EV_SCROLL:
            if(!active && !policy->input_down)
                r.handled = vk_component_policy_pointer_scroll_at(policy, e->x, e->y, e->dy);
            break;
        case VK_BACKEND_EV_KEY_DOWN:
        case VK_BACKEND_EV_KEY_UP:
        case VK_BACKEND_EV_ENCODER:
        case VK_BACKEND_EV_TEXT_INPUT:
            if(active || (e->type == VK_BACKEND_EV_ENCODER && !e->dy)) break;
            r.handled = (edits && vk_component_text_edit_handle_event(edits, e)) ||
                        vk_component_range_handle_key(numeric, e);
            if(!r.handled && e->type != VK_BACKEND_EV_TEXT_INPUT) {
                r.activation = vk_component_policy_handle_key(policy, e);
                r.handled = true;
            }
            break;
        default: break;
    }
    if(r.activation != VK_GUI_NONE32 && r.activation && policy->gui) {
        uint32_t node = vk_gui_node_by_uid(policy->gui, r.activation);
        const vk_gui_node_t *target = vk_gui_node_get(policy->gui, node);
        if(target && (target->flags & VK_GUI_NODE_FLAG_TOGGLE_CHECKED)) {
            bool checked = (vk_component_policy_state_get(policy, node) & VK_COMPONENT_STF_CHECKED) != 0;
            if(target->flags & VK_GUI_NODE_FLAG_FOCUSABLE) vk_component_policy_set_focus(policy,node,true);
            vk_component_policy_set_checked(policy, node, !checked);
        }
    }
    return r;
}
