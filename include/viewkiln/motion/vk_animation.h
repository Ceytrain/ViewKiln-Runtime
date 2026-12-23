#ifndef VK_COMPONENT_ANIMATION_H
#define VK_COMPONENT_ANIMATION_H

#include "viewkiln/render/vk_paint.h"

typedef struct {
    vk_gui_node_ref_t target;
    uint32_t started_ms, duration_ms;
    int32_t from, to;
    vk_component_property_t property;
    bool active;
} vk_component_animation_t;

/** Assign a horizontal offset in pixels relative to the baked position. */
bool vk_component_animation_set_x(vk_gui_ctx_t *ctx, vk_gui_node_ref_t target, int16_t x);

/** A zero duration assigns the endpoint. A running track is sampled before retargeting.
 * Supply unsigned monotonic milliseconds, including across a 32-bit wrap. */
bool vk_component_animation_start_x(vk_gui_ctx_t *ctx, vk_component_animation_t *track,
                                   vk_gui_node_ref_t target, int16_t x,
                                   uint32_t duration_ms, uint32_t now_ms);

bool vk_component_animation_start(vk_gui_ctx_t *ctx, vk_component_paint_t *paint,
                                 vk_component_animation_t *track, vk_gui_node_ref_t target,
                                 vk_component_property_t property, int32_t value,
                                 uint32_t duration_ms, uint32_t now_ms);
bool vk_component_animation_sample(vk_gui_ctx_t *ctx, vk_component_paint_t *paint,
                                  vk_component_animation_t *track, uint32_t now_ms);

/** Update an active horizontal track. A stale target cancels the track and returns false. */
bool vk_component_animation_tick(vk_gui_ctx_t *ctx, vk_component_animation_t *track,
                                uint32_t now_ms);

#endif
