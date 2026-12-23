#ifndef VK_COMPONENT_EFFECTS_H
#define VK_COMPONENT_EFFECTS_H

#include "viewkiln/vm/vk_behavior.h"
#include "viewkiln/interaction/vk_state.h"
#include "viewkiln/interaction/vk_text_edit.h"
#include "viewkiln/interaction/vk_range.h"

enum {
    VK_COMPONENT_EFFECT_SET_STATE = 1,
    VK_COMPONENT_EFFECT_SET_VALUE = 2,
    VK_COMPONENT_EFFECT_EMIT = 3,
    VK_COMPONENT_EFFECT_NAVIGATE = 4,
    VK_COMPONENT_EFFECT_OVERLAY = 5,
    VK_COMPONENT_EFFECT_TIMER = 6,
    VK_COMPONENT_EFFECT_TEXT_INPUT = 7,
    VK_COMPONENT_EFFECT_SELECT_CHILD = 8,
};

enum {
    VK_COMPONENT_SELECT_VISIBLE = 0,
    VK_COMPONENT_SELECT_CHECKED = 1,
};

enum {
    VK_COMPONENT_TEXT_INPUT_CHAR   = 0,
    VK_COMPONENT_TEXT_INPUT_CLEAR  = 1,
    VK_COMPONENT_TEXT_INPUT_SUBMIT = 2,
};

enum {
    VK_COMPONENT_TIMER_ONCE   = 0,
    VK_COMPONENT_TIMER_REPEAT = 1,
    VK_COMPONENT_TIMER_CANCEL = 2,
};

enum {
    VK_COMPONENT_OVERLAY_OPEN              = 0,
    VK_COMPONENT_OVERLAY_CLOSE             = 1,
    VK_COMPONENT_OVERLAY_CLOSE_TOP         = 2,
    VK_COMPONENT_OVERLAY_OPEN_ANCHOR       = 3,
    VK_COMPONENT_OVERLAY_OPEN_ANCHOR_MODAL = 4,
};

enum {
    VK_COMPONENT_NAV_PUSH        = 0,
    VK_COMPONENT_NAV_REPLACE     = 1,
    VK_COMPONENT_NAV_BACK        = 2,
    VK_COMPONENT_NAV_PUSH_UID    = 3,
    VK_COMPONENT_NAV_REPLACE_UID = 4,
};

enum {
    VK_COMPONENT_EFFECT_STATE_CHECKED = 0,
    VK_COMPONENT_EFFECT_STATE_DISABLED = 1,
    VK_COMPONENT_EFFECT_STATE_FOCUS = 2,
};

typedef void (*vk_component_signal_fn)(void *user, uint32_t signal_id, int32_t value);

typedef struct {
    vk_component_policy_t *policy;
    vk_component_text_edit_set_t *text_edits;
    vk_component_signal_fn on_signal;
    void *signal_user;
    /* Silent model -> input propagation. No synthetic change or host signal. */
    vk_component_range_set_t *numeric;
} vk_component_policy_effects_t;

/** Return a behavior effect host backed by a static const vtable in Flash. */
vk_behavior_effect_host_t vk_component_policy_effect_host(vk_component_policy_effects_t *adapter);

#endif
