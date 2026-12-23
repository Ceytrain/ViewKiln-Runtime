#ifndef VK_COMPONENT_STATE_INTERNAL_H
#define VK_COMPONENT_STATE_INTERNAL_H

#include "viewkiln/interaction/vk_state.h"

void vk_component_policy_state_set(vk_component_policy_t *policy, uint32_t node, uint8_t state);
bool vk_component_policy_set_state(vk_component_policy_t *policy, uint32_t node,
                                   uint8_t state, bool recursive);
bool vk_component_policy_state_update(vk_component_policy_t *policy, uint32_t node,
                                      uint8_t set_mask, uint8_t clear_mask, bool recursive);
bool vk_component_policy_scroll_drag_xy(vk_component_policy_t *policy, uint32_t node,
                                        int32_t dx, int32_t dy);
void vk_component_policy_scroll_release(vk_component_policy_t *policy, uint32_t node, bool allow_fling);
bool vk_component_policy_scroll_stop(vk_component_policy_t *policy, uint32_t node);

#endif
