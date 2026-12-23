#include "viewkiln/render/vk_visual.h"

uint32_t vk_component_visual_for_state(const vk_gui_ctx_t *ctx, uint32_t node, uint32_t state)
{
    const vk_gui_node_t *entry = vk_gui_node_get(ctx, node);
    if(entry == NULL) return VK_GUI_NONE32;
    if(state > VK_COMPONENT_ST_NORMAL && state < VK_COMPONENT_STATE_COUNT) {
        uint32_t count = ctx->h->sec[VK_COMPONENT_SEC_STATES].size / sizeof(vk_component_state_rec_t);
        if(entry->state_off < count) {
            const vk_component_state_rec_t *variants =
                (const vk_component_state_rec_t *)vk_gui_blob_section(ctx->h, VK_COMPONENT_SEC_STATES);
            uint32_t visual = variants[entry->state_off].v[state - 1];
            if(visual < ctx->h->visual_count) return visual;
        }
    }
    return entry->visual;
}

uint32_t vk_component_visual_for_state_mask(const vk_gui_ctx_t *ctx, uint32_t node, uint8_t state_mask)
{
    const vk_gui_node_t *entry = vk_gui_node_get(ctx, node);
    if(entry == NULL) return VK_GUI_NONE32;
    if(state_mask != VK_COMPONENT_STF_NONE) {
        uint32_t count = ctx->h->sec[VK_COMPONENT_SEC_STATES].size / sizeof(vk_component_state_rec_t);
        if(entry->state_off < count) {
            static const uint8_t k_priority[] = {
                VK_COMPONENT_ST_DISABLED,
                VK_COMPONENT_ST_CHECKED,
                VK_COMPONENT_ST_PRESSED,
                VK_COMPONENT_ST_HOVERED,
                VK_COMPONENT_ST_FOCUS,
            };
            const vk_component_state_rec_t *variants =
                (const vk_component_state_rec_t *)vk_gui_blob_section(ctx->h, VK_COMPONENT_SEC_STATES);
            for(uint32_t i = 0; i < sizeof(k_priority) / sizeof(k_priority[0]); i++) {
                uint8_t st = k_priority[i];
                if((state_mask & vk_component_state_flag(st)) == 0u) continue;
                uint32_t visual = variants[entry->state_off].v[st - 1u];
                if(visual < ctx->h->visual_count) return visual;
            }
        }
    }
    return entry->visual;
}
