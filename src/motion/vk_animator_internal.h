#ifndef VK_COMPONENT_ANIMATOR_INTERNAL_H
#define VK_COMPONENT_ANIMATOR_INTERNAL_H

#include "viewkiln/motion/vk_animator.h"

vk_component_track_t *vk_component_animator_acquire(vk_component_animator_t *anim,
                                                    vk_gui_ctx_t *ctx,
                                                    vk_component_paint_t *paint,
                                                    vk_gui_node_ref_t target,
                                                    vk_component_property_t property,
                                                    uint32_t now_ms);
bool vk_component_animator_sample_one(const vk_component_animator_t *anim, vk_component_track_t *track, vk_gui_ctx_t *ctx,
                                      vk_component_paint_t *paint, uint32_t now_ms);

#endif
