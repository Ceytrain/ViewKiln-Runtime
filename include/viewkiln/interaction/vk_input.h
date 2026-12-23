#ifndef VK_INPUT_H
#define VK_INPUT_H
#include "viewkiln/interaction/vk_range.h"
#include "viewkiln/interaction/vk_text_edit.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t activation; /* VK_GUI_NONE32 when no activation should be dispatched. */
    bool handled;
    bool captured; /* Pointer consumed by continuous input, no click/gesture fallback. */
} vk_input_result_t;

/* Shared by the app, native and browser hosts. Does not execute VM handlers
 * for click/gesture results. Numeric input uses the existing change callback. */
vk_input_result_t vk_input_route(vk_component_policy_t *policy, vk_component_range_set_t *numeric,
                                 vk_component_text_edit_set_t *edits, const vk_backend_event_t *event);
#ifdef __cplusplus
}
#endif
#endif
