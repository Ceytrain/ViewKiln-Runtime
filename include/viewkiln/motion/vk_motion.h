#ifndef VK_COMPONENT_MOTION_H
#define VK_COMPONENT_MOTION_H

#include "viewkiln/render/vk_paint.h"

enum {
    VK_COMPONENT_MOTION_TRIGGER_ALWAYS   = 0,
    VK_COMPONENT_MOTION_TRIGGER_HOVERED  = 1,
    VK_COMPONENT_MOTION_TRIGGER_PRESSED  = 2,
    VK_COMPONENT_MOTION_TRIGGER_CHECKED  = 3,
    VK_COMPONENT_MOTION_TRIGGER_DISABLED = 4,
    VK_COMPONENT_MOTION_TRIGGER_FOCUS    = 5,
};

typedef struct {
    uint32_t node_index, track_index, trigger;
} vk_component_motion_binding_t;

/* Views borrow compiler output. No allocation or CSS parsing is needed on the target. */
typedef struct {
    const uint8_t *frames, *curve;
    uint32_t duration_ms, delay_ms, iterations, frame_count;
    vk_component_property_t property;
    bool transition;
    bool layout; /* One timeline owns a verified set of geometry outputs. */
    bool inputs; /* Repeating keyframes read slots from the mounted state table. */
} vk_component_motion_plan_t;

bool vk_component_motion_inputs_fit(const vk_component_motion_plan_t *plan, uint32_t count);

typedef struct {
    const vk_component_motion_plan_t *plan;
    union {
        struct { uint64_t elapsed_ms; int32_t from, to; } basic;
        /* Scalar transitions have at most one iteration. Q14 endpoints and
         * Q27 shortening share storage with the repeating clock. */
        struct { uint32_t elapsed, factor; int32_t from, adjusted; } scalar;
    } u;
    uint32_t last_ms;
    bool active, precise, reverse;
} vk_component_motion_t;

/** Number of tracks in a valid VKA2 buffer (0 on invalid input). */
uint32_t vk_component_motion_count(const uint8_t *data, uint32_t size);

/** Decode track by index from a VKA2 buffer. */
bool vk_component_motion_get(const uint8_t *data, uint32_t size, uint32_t index,
                             vk_component_motion_plan_t *plan);

/** Number of node-state bindings in a valid VKA2 buffer (0 on none or invalid input). */
/* Count distinct animation targets in a validated table, using caller scratch. */
bool vk_component_motion_channels(const uint8_t *data, uint32_t size, uint64_t properties,
                                  uint32_t *bits, size_t words, uint32_t *out);
uint32_t vk_component_motion_binding_count(const uint8_t *data, uint32_t size);

/** Read binding by index from a valid VKA2 buffer. */
bool vk_component_motion_binding_get(const uint8_t *data, uint32_t size, uint32_t index,
                                     vk_component_motion_binding_t *out);

/** Locate a compiled declaration by its CSS class, without the leading dot (VKA2). */
bool vk_component_motion_find(const uint8_t *data, uint32_t size, const char *name,
                              vk_component_motion_plan_t *plan);

/** For transitions, current is the live value. reversed selects the base CSS value. */
void vk_component_motion_start(vk_component_motion_t *motion, const vk_component_motion_plan_t *plan,
                               int32_t current, bool reversed, uint32_t now_ms);

/** Sample a started motion. Before an animation's delay, returns false so base styling applies. */
bool vk_component_motion_sample(vk_component_motion_t *motion, uint32_t now_ms, int32_t *value);

/** Sample and write through the existing component property API. */
bool vk_component_motion_apply(vk_component_motion_t *motion, uint32_t now_ms, vk_gui_ctx_t *ctx,
                               vk_gui_node_ref_t target, vk_component_paint_t *paint);

#endif
