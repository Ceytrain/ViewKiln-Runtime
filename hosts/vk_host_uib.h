/* PC and WASM direct-UIB preview. Only the host owns this allocation.
 * Packaged apps and embedded hosts continue to supply their own workspace. */
#ifndef VK_HOST_UIB_H
#define VK_HOST_UIB_H

#include <stdlib.h>
#include "viewkiln/workspace/vk_workspace.h"

static inline void vk_host_uib_close(vk_component_policy_t *policy, void **arena)
{
    if(!*arena) return;
    vk_gui_ctx_t *ctx = policy->gui;
    vk_component_policy_deinit(policy);
    if(ctx) vk_gui_session_unload(ctx);
    free(*arena);
    *arena = NULL;
}

static inline vk_gui_err_t vk_host_uib_open(vk_gui_ctx_t *ctx, vk_component_policy_t *policy,
                                            void **arena, const uint8_t *blob, uint32_t size)
{
    vk_component_workspace_plan_t plan;
    vk_component_workspace_slices_t slices;
    if(!ctx || !vk_component_workspace_measure(blob, size, NULL, 0, NULL, 0, NULL, &plan))
        return VK_GUI_E_FORMAT;
    void *memory = calloc(1, plan.total_bytes);
    if(!memory) return VK_GUI_E_TOOMANY;
    if(!vk_component_workspace_layout(memory, plan.total_bytes, &plan, &slices)) {
        free(memory);
        return VK_GUI_E_FORMAT;
    }
    vk_gui_err_t err = vk_component_policy_init(policy, ctx, &slices.policy, blob, size);
    if(err != VK_GUI_OK) {
        vk_gui_session_unload(ctx);
        free(memory);
        return err;
    }
    *arena = memory;
    return VK_GUI_OK;
}
#endif
