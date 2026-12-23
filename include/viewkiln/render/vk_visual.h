#ifndef VK_COMPONENT_VISUAL_H
#define VK_COMPONENT_VISUAL_H

#include "viewkiln/asset/vk_policy_blob.h"
#include "viewkiln/core/vk_core.h"

/** Resolve an optional precompiled visual variant without allocating node state. */
uint32_t vk_component_visual_for_state(const vk_gui_ctx_t *ctx, uint32_t node, uint32_t state);
/* Select the highest-priority active visual. */
uint32_t vk_component_visual_for_state_mask(const vk_gui_ctx_t *ctx, uint32_t node, uint8_t state_mask);

#endif
