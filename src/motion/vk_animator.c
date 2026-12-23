#include <string.h>
#include "vk_animator_internal.h"

void vk_component_animator_reset(vk_component_animator_t *anim)
{
    if(anim == NULL) return;
    if(anim->tracks != NULL && anim->track_capacity != 0)
        memset(anim->tracks, 0, anim->track_capacity * sizeof(*anim->tracks));
    if(anim->bindings != NULL && anim->binding_capacity != 0)
        memset(anim->bindings, 0, anim->binding_capacity * sizeof(*anim->bindings));
    anim->mounted_revision = 0;
}

void vk_component_animator_init(vk_component_animator_t *anim,
                                vk_component_track_t *tracks, uint32_t track_capacity,
                                vk_component_binding_state_t *bindings, uint32_t binding_capacity)
{
    if(anim == NULL) return;
    anim->tracks = tracks;
    anim->track_capacity = tracks != NULL ? track_capacity : 0;
    anim->bindings = bindings;
    anim->binding_capacity = bindings != NULL ? binding_capacity : 0;
    anim->inputs = NULL;
    anim->input_count = 0;
    vk_component_animator_reset(anim);
}

bool vk_component_animator_sample_one(const vk_component_animator_t *anim, vk_component_track_t *track, vk_gui_ctx_t *ctx,
                                      vk_component_paint_t *paint, uint32_t now_ms)
{
    if(!track->active || track->paused) return true;
    bool ok;
    if(track->is_motion) {
        if(track->motion_apply == NULL) {
            track->active = track->bound = false;
            return false;
        }
        track->u.motion.plan = &track->plan;
        ok = track->motion_apply(&track->u.motion, now_ms, ctx, track->target, paint, anim->inputs);
        if(!track->u.motion.active || !ok) track->active = false;
        if(!ok) track->bound = false;
    }
    else {
        ok = vk_component_animation_sample(ctx, paint, &track->u.linear, now_ms);
        if(!track->u.linear.active || !ok) track->active = false;
    }
    return ok;
}

vk_component_track_t *vk_component_animator_acquire(vk_component_animator_t *anim,
                                                    vk_gui_ctx_t *ctx,
                                                    vk_component_paint_t *paint,
                                                    vk_gui_node_ref_t target,
                                                    vk_component_property_t property,
                                                    uint32_t now_ms)
{
    if(anim == NULL || anim->tracks == NULL || anim->track_capacity == 0 || ctx == NULL)
        return NULL;
    uint32_t node = vk_gui_node_resolve(ctx, target);
    if(node == VK_GUI_NONE32) return NULL;

    vk_component_track_t *free_slot = NULL;
    for(uint32_t i = 0; i < anim->track_capacity; i++) {
        vk_component_track_t *slot = &anim->tracks[i];
        if(slot->active || slot->bound) {
            uint32_t resolved = vk_gui_node_resolve(ctx, slot->target);
            if(resolved == VK_GUI_NONE32) {
                slot->active = slot->bound = slot->paused = false;
                if(free_slot == NULL) free_slot = slot;
                continue;
            }
            if(resolved == node && slot->property == property) {

                (void)vk_component_animator_sample_one(anim, slot, ctx, paint, now_ms);
                slot->active = slot->bound = slot->paused = false;
                return slot;
            }
        }
        else if(free_slot == NULL) {
            free_slot = slot;
        }
    }
    return free_slot;
}

bool vk_component_animator_set_property(vk_component_animator_t *anim, vk_gui_ctx_t *ctx,
                                        vk_component_paint_t *paint, vk_gui_node_ref_t target,
                                        vk_component_property_t property, int32_t value)
{
    if(!vk_component_property_set(ctx, target, paint, property, value)) return false;
    if(anim == NULL || anim->tracks == NULL) return true;
    uint32_t node = vk_gui_node_resolve(ctx, target);
    if(node == VK_GUI_NONE32) return true;
    for(uint32_t i = 0; i < anim->track_capacity; i++) {
        vk_component_track_t *slot = &anim->tracks[i];
        if(!slot->active && !slot->bound) continue;
        uint32_t resolved = vk_gui_node_resolve(ctx, slot->target);
        if(resolved == VK_GUI_NONE32 || (resolved == node && slot->property == property))
            slot->active = slot->bound = slot->paused = false;
    }
    return true;
}

bool vk_component_animator_start_linear(vk_component_animator_t *anim, vk_gui_ctx_t *ctx,
                                        vk_component_paint_t *paint, vk_gui_node_ref_t target,
                                        vk_component_property_t property, int32_t value,
                                        uint32_t duration_ms, uint32_t now_ms)
{
    if(anim == NULL || anim->tracks == NULL || anim->track_capacity == 0 ||
       duration_ms > VK_COMPONENT_MAX_DURATION_MS || !vk_component_property_valid(property, value) ||
       (vk_component_property_uses_paint(property) && (paint == NULL || paint->entries == NULL)))
        return false;

    vk_component_track_t *slot = vk_component_animator_acquire(anim, ctx, paint, target,
                                                               property, now_ms);
    if(slot == NULL) return false;
    slot->u.linear = (vk_component_animation_t){0};
    if(!vk_component_animation_start(ctx, paint, &slot->u.linear, target, property,
                                     value, duration_ms, now_ms)) {
        slot->active = false;
        return false;
    }
    slot->target = target;
    slot->property = property;
    slot->is_motion = false;
    slot->motion_apply = NULL;
    slot->active = slot->u.linear.active;
    return true;
}

bool vk_component_animator_tick(vk_component_animator_t *anim, vk_gui_ctx_t *ctx,
                                vk_component_paint_t *paint, uint32_t now_ms)
{
    if(anim == NULL || ctx == NULL) return false;
    if(anim->tracks == NULL || anim->track_capacity == 0) return true;
    bool ok = true;
    for(uint32_t i = 0; i < anim->track_capacity; i++) {
        if(!anim->tracks[i].active) continue;
        if(!vk_component_animator_sample_one(anim, &anim->tracks[i], ctx, paint, now_ms))
            ok = false;
    }
    return ok;
}

bool vk_component_animator_active(const vk_component_animator_t *anim)
{
    if(anim == NULL || anim->tracks == NULL) return false;
    for(uint32_t i = 0; i < anim->track_capacity; i++) {
        if(anim->tracks[i].active && !anim->tracks[i].paused) return true;
    }
    return false;
}
