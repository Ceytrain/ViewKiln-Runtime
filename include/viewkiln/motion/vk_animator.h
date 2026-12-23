#ifndef VK_COMPONENT_ANIMATOR_H
#define VK_COMPONENT_ANIMATOR_H

#include "viewkiln/motion/vk_animation.h"
#include "viewkiln/motion/vk_motion.h"

typedef uint8_t (*vk_component_state_query_fn)(const void *user, uint32_t node);

typedef bool (*vk_component_motion_apply_fn)(vk_component_motion_t *motion, uint32_t now_ms,
                                             vk_gui_ctx_t *ctx, vk_gui_node_ref_t target,
                                             vk_component_paint_t *paint, const int32_t *inputs);

typedef struct {
    vk_gui_node_ref_t target;
    vk_component_property_t property;
    bool active, is_motion;
    bool paused, bound; /* CSS retains the underlying value even after forwards fill. */
    vk_component_motion_plan_t plan;
    vk_component_motion_apply_fn motion_apply;
    union {
        vk_component_animation_t linear;
        vk_component_motion_t motion;
    } u;
} vk_component_track_t;

typedef struct {
    uint8_t initialized;
    uint8_t active_state;   /* 0 absent, 1 playing, 2 paused */
} vk_component_binding_state_t;

typedef struct {
    vk_component_track_t *tracks;
    uint32_t track_capacity;
    vk_component_binding_state_t *bindings;
    uint32_t binding_capacity;
    uint32_t mounted_revision;
    const int32_t *inputs;
    uint32_t input_count;
} vk_component_animator_t;

/** Initialize animator with caller-owned track and binding slices (zero malloc). */
void vk_component_animator_init(vk_component_animator_t *anim,
                                vk_component_track_t *tracks, uint32_t track_capacity,
                                vk_component_binding_state_t *bindings, uint32_t binding_capacity);

/** Idempotently clear all active tracks and binding states. */
void vk_component_animator_reset(vk_component_animator_t *anim);

/** Immediately set a property and cancel any active track on the same (node, property). */
bool vk_component_animator_set_property(vk_component_animator_t *anim, vk_gui_ctx_t *ctx,
                                        vk_component_paint_t *paint, vk_gui_node_ref_t target,
                                        vk_component_property_t property, int32_t value);

/** Start or smoothly retarget a linear track for (target, property) from its live value. */
bool vk_component_animator_start_linear(vk_component_animator_t *anim, vk_gui_ctx_t *ctx,
                                        vk_component_paint_t *paint, vk_gui_node_ref_t target,
                                        vk_component_property_t property, int32_t value,
                                        uint32_t duration_ms, uint32_t now_ms);

/** Start or smoothly retarget a VKA2 motion track for (target, plan->property). */
bool vk_component_animator_start_motion(vk_component_animator_t *anim, vk_gui_ctx_t *ctx,
                                        vk_component_paint_t *paint, vk_gui_node_ref_t target,
                                        const vk_component_motion_plan_t *plan,
                                        bool reversed, uint32_t now_ms);

/** Advance and apply all active tracks at monotonic timestamp now_ms. */
bool vk_component_animator_tick(vk_component_animator_t *anim, vk_gui_ctx_t *ctx,
                                vk_component_paint_t *paint, uint32_t now_ms);

/** Return true if any animation track is currently running (false allows MCU sleep). */
bool vk_component_animator_active(const vk_component_animator_t *anim);

/** Synchronize VKA2 declarative bindings using an explicit node-state query callback. */
bool vk_component_animator_sync_state(vk_component_animator_t *anim, vk_gui_ctx_t *ctx,
                                      vk_component_state_query_fn query, const void *user,
                                      const uint8_t *vka, uint32_t vka_size,
                                      vk_component_paint_t *paint, uint32_t now_ms);

/** Synchronize VKA2 declarative bindings against a node-state array. */
bool vk_component_animator_sync_states(vk_component_animator_t *anim, vk_gui_ctx_t *ctx,
                                       const uint8_t *states, uint32_t state_count,
                                       const uint8_t *vka, uint32_t vka_size,
                                       vk_component_paint_t *paint, uint32_t now_ms);

#endif
