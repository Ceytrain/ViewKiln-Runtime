#include <stddef.h>
#include "viewkiln/asset/vk_policy_blob.h"
#include "viewkiln/interaction/vk_effects.h"
#include "vk_state_internal.h"

static bool vk_component_policy_effect_validate(void *self, uint8_t effect_id, uint8_t flags,
                                                uint8_t target_slot, uint32_t param)
{
    const vk_component_policy_effects_t *adapter = self;
    if(adapter == NULL) return false;
    switch(effect_id) {
        case VK_COMPONENT_EFFECT_SET_STATE: {
            if(adapter->policy == NULL || (flags & VK_BEHAVIOR_EFFECT_NODE_TARGET) == 0)
                return false;
            uint32_t state_id = param & 0xffu;
            uint32_t recursive = (param >> 8) & 0xffu;
            return (param >> 16) == 0 && state_id <= VK_COMPONENT_EFFECT_STATE_FOCUS && recursive <= 1u;
        }
        case VK_COMPONENT_EFFECT_SET_VALUE:
            (void)target_slot;
            return adapter->policy != NULL && param == 0 &&
                   (flags == 0 || (flags == VK_BEHAVIOR_EFFECT_NODE_TARGET && adapter->numeric != NULL));
        case VK_COMPONENT_EFFECT_EMIT:
            return flags == 0 && target_slot == 0;
        case VK_COMPONENT_EFFECT_NAVIGATE:
            return adapter->policy != NULL && flags == 0 && target_slot == 0 &&
                   param <= VK_COMPONENT_NAV_REPLACE_UID;
        case VK_COMPONENT_EFFECT_OVERLAY:
            if(adapter->policy == NULL) return false;
            if(param == VK_COMPONENT_OVERLAY_CLOSE_TOP) return flags == 0 && target_slot == 0;
            return (flags & VK_BEHAVIOR_EFFECT_NODE_TARGET) != 0 &&
                   param <= VK_COMPONENT_OVERLAY_OPEN_ANCHOR_MODAL;
        case VK_COMPONENT_EFFECT_TIMER:
            return adapter->policy != NULL && flags == 0 &&
                   target_slot <= VK_COMPONENT_TIMER_CANCEL && param != 0u;
        case VK_COMPONENT_EFFECT_TEXT_INPUT:
            return adapter->policy != NULL &&
                   (flags & VK_BEHAVIOR_EFFECT_NODE_TARGET) != 0 &&
                   param <= VK_COMPONENT_TEXT_INPUT_SUBMIT;
        case VK_COMPONENT_EFFECT_SELECT_CHILD:
            return adapter->policy != NULL &&
                   (flags & VK_BEHAVIOR_EFFECT_NODE_TARGET) != 0 &&
                   param <= VK_COMPONENT_SELECT_CHECKED;
        default:
            return false;
    }
}

static bool vk_component_policy_effect_invoke(void *self, vk_gui_ctx_t *ctx, uint8_t effect_id,
                                              uint8_t flags, vk_gui_node_ref_t target_node,
                                              uint8_t target_slot, uint32_t param, int32_t value)
{
    vk_component_policy_effects_t *adapter = self;
    if(adapter == NULL) return false;
    switch(effect_id) {
        case VK_COMPONENT_EFFECT_SET_STATE: {
            if(adapter->policy == NULL || adapter->policy->gui != ctx ||
               (flags & VK_BEHAVIOR_EFFECT_NODE_TARGET) == 0)
                return false;
            uint32_t node = vk_gui_node_resolve(ctx, target_node);
            if(node == VK_GUI_NONE32 || node >= adapter->policy->storage.state_capacity)
                return false;
            uint32_t state_id = param & 0xffu;
            bool recursive = ((param >> 8) & 0xffu) != 0;
            uint8_t bit = VK_COMPONENT_STF_NONE;
            if(state_id == VK_COMPONENT_EFFECT_STATE_CHECKED) bit = VK_COMPONENT_STF_CHECKED;
            else if(state_id == VK_COMPONENT_EFFECT_STATE_DISABLED) bit = VK_COMPONENT_STF_DISABLED;
            else if(state_id == VK_COMPONENT_EFFECT_STATE_FOCUS) bit = VK_COMPONENT_STF_FOCUS;
            else return false;
            uint8_t set_mask = value != 0 ? bit : VK_COMPONENT_STF_NONE;
            uint8_t clear_mask = value != 0
                ? (bit == VK_COMPONENT_STF_DISABLED
                       ? (uint8_t)(VK_COMPONENT_STF_HOVERED | VK_COMPONENT_STF_PRESSED)
                       : VK_COMPONENT_STF_NONE)
                : bit;
            (void)vk_component_policy_state_update(adapter->policy, node, set_mask, clear_mask, recursive);
            return true;
        }
        case VK_COMPONENT_EFFECT_SET_VALUE: {
            if(flags == VK_BEHAVIOR_EFFECT_NODE_TARGET && param == 0 && adapter->policy &&
               adapter->policy->gui == ctx && adapter->numeric) {
                uint32_t node = vk_gui_node_resolve(ctx, target_node);
                return node != VK_GUI_NONE32 &&
                    (vk_component_text_edit_write(adapter->text_edits, node, value) ||
                     vk_component_range_write_node(adapter->numeric, node, value));
            }
            if(adapter->policy == NULL || adapter->policy->gui != ctx || flags != 0 || param != 0)
                return false;
            vk_gui_clear_error(ctx);
            bool applied = vk_component_policy_set_value(adapter->policy, target_slot, value);
            return applied || vk_gui_last_error(ctx) == VK_GUI_OK;
        }
        case VK_COMPONENT_EFFECT_EMIT:
            if(flags != 0 || target_slot != 0) return false;
            if(adapter->on_signal != NULL) adapter->on_signal(adapter->signal_user, param, value);
            return true;
        case VK_COMPONENT_EFFECT_NAVIGATE:
            if(adapter->policy == NULL || adapter->policy->gui != ctx ||
               flags != 0 || target_slot != 0)
                return false;
            switch(param) {
                case VK_COMPONENT_NAV_PUSH:
                    (void)vk_component_policy_screen_push(adapter->policy, (uint32_t)value);
                    return true;
                case VK_COMPONENT_NAV_REPLACE:
                    (void)vk_component_policy_screen_replace(adapter->policy, (uint32_t)value);
                    return true;
                case VK_COMPONENT_NAV_BACK:
                    (void)vk_component_policy_screen_pop(adapter->policy);
                    return true;
                case VK_COMPONENT_NAV_PUSH_UID:
                    (void)vk_component_policy_screen_push_uid(adapter->policy, (uint32_t)value);
                    return true;
                case VK_COMPONENT_NAV_REPLACE_UID:
                    (void)vk_component_policy_screen_replace_uid(adapter->policy, (uint32_t)value);
                    return true;
                default:
                    return false;
            }
        case VK_COMPONENT_EFFECT_OVERLAY: {
            if(adapter->policy == NULL || adapter->policy->gui != ctx) return false;
            if(param == VK_COMPONENT_OVERLAY_CLOSE_TOP) {
                if(flags != 0 || target_slot != 0) return false;
                (void)vk_component_policy_overlay_close_top(adapter->policy);
                return true;
            }
            if((flags & VK_BEHAVIOR_EFFECT_NODE_TARGET) == 0) return false;
            uint32_t node = vk_gui_node_resolve(ctx, target_node);
            if(node == VK_GUI_NONE32) return false;
            if(param == VK_COMPONENT_OVERLAY_OPEN) {
                (void)vk_component_policy_overlay_open(adapter->policy, node, value != 0);
                return true;
            }
            if(param == VK_COMPONENT_OVERLAY_OPEN_ANCHOR ||
               param == VK_COMPONENT_OVERLAY_OPEN_ANCHOR_MODAL) {
                uint32_t anchor = vk_gui_node_by_uid(ctx, (uint32_t)value);
                (void)vk_component_policy_overlay_open_anchored(
                    adapter->policy, node, anchor,
                    param == VK_COMPONENT_OVERLAY_OPEN_ANCHOR_MODAL);
                return true;
            }
            if(param == VK_COMPONENT_OVERLAY_CLOSE) {
                (void)vk_component_policy_overlay_close(adapter->policy, node);
                return true;
            }
            return false;
        }
        case VK_COMPONENT_EFFECT_TIMER: {
            if(adapter->policy == NULL || adapter->policy->gui != ctx || flags != 0 || param == 0u)
                return false;
            if(target_slot == VK_COMPONENT_TIMER_CANCEL) {
                (void)vk_component_policy_timer_cancel(adapter->policy, param);
                return true;
            }
            if(target_slot == VK_COMPONENT_TIMER_ONCE || target_slot == VK_COMPONENT_TIMER_REPEAT) {
                uint32_t delay = value > 0 ? (uint32_t)value : 0u;
                return vk_component_policy_timer_set(adapter->policy, param, delay,
                                                    target_slot == VK_COMPONENT_TIMER_REPEAT);
            }
            return false;
        }
        case VK_COMPONENT_EFFECT_TEXT_INPUT: {
            if(adapter->policy == NULL || adapter->policy->gui != ctx ||
               (flags & VK_BEHAVIOR_EFFECT_NODE_TARGET) == 0)
                return false;
            uint32_t node = vk_gui_node_resolve(ctx, target_node);
            if(node == VK_GUI_NONE32 || node >= ctx->h->node_count) return false;
            if(param == VK_COMPONENT_TEXT_INPUT_SUBMIT) {
                (void)vk_component_policy_set_focus(adapter->policy, node, false);
                return true;
            }
            (void)vk_component_policy_set_focus(adapter->policy, node, true);
            if(adapter->text_edits == NULL) return true;
            if(param == VK_COMPONENT_TEXT_INPUT_CLEAR) {
                (void)vk_component_text_edit_set(adapter->text_edits, ctx->nodes[node].user_id, "");
                return true;
            }
            if(param == VK_COMPONENT_TEXT_INPUT_CHAR) {
                vk_backend_event_t ev = {0};
                if(value == 8) {
                    ev.type = VK_BACKEND_EV_KEY_DOWN;
                    ev.key = VK_KEY_BACKSPACE;
                } else {
                    ev.type = VK_BACKEND_EV_TEXT_INPUT;
                    ev.codepoint = value > 0 ? (uint32_t)value : 0u;
                }
                (void)vk_component_text_edit_handle_event(adapter->text_edits, &ev);
                return true;
            }
            return false;
        }
        case VK_COMPONENT_EFFECT_SELECT_CHILD: {
            if(adapter->policy == NULL || adapter->policy->gui != ctx ||
               (flags & VK_BEHAVIOR_EFFECT_NODE_TARGET) == 0)
                return false;
            uint32_t container = vk_gui_node_resolve(ctx, target_node);
            if(container == VK_GUI_NONE32 || container >= ctx->h->node_count) return false;
            return vk_component_policy_select_child(adapter->policy, container, value, (uint8_t)param);
        }
        default:
            return false;
    }
}

static const vk_behavior_effect_ops_t vk_component_policy_effect_ops = {
    .validate = vk_component_policy_effect_validate,
    .invoke = vk_component_policy_effect_invoke,
};

vk_behavior_effect_host_t vk_component_policy_effect_host(vk_component_policy_effects_t *adapter)
{
    return (vk_behavior_effect_host_t){
        .ops = adapter != NULL ? &vk_component_policy_effect_ops : NULL,
        .self = adapter,
    };
}
