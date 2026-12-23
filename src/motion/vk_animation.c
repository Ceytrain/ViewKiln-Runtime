#include "viewkiln/motion/vk_animation.h"

static int32_t vk_component_mix_color(int32_t from, int32_t to, uint32_t elapsed, uint32_t duration)
{
    uint32_t a = (uint32_t)from, b = (uint32_t)to, out = 0;
    uint32_t remain = duration - elapsed;
    uint64_t half = (uint64_t)duration / 2u;
    for(unsigned shift = 0; shift < 32u; shift += 8u) {
        uint64_t ca = (a >> shift) & 0xffu;
        uint64_t cb = (b >> shift) & 0xffu;
        uint32_t ch = (uint32_t)((ca * remain + cb * elapsed + half) / duration);
        out |= ch << shift;
    }
    return out <= INT32_MAX ? (int32_t)out
                            : INT32_MIN + (int32_t)(out - ((uint32_t)INT32_MAX + 1u));
}

bool vk_component_animation_sample(vk_gui_ctx_t *ctx, vk_component_paint_t *paint,
                                  vk_component_animation_t *track, uint32_t now_ms)
{
    if(!track->active) return true;
    uint32_t elapsed = now_ms - track->started_ms;
    int32_t value = track->to;
    if(elapsed < track->duration_ms) {
        if(vk_component_property_is_color(track->property)) {
            value = vk_component_mix_color(track->from, track->to, elapsed, track->duration_ms);
        }
        else {
            int64_t delta = (int64_t)track->to - track->from;
            int64_t scaled = delta * elapsed;
            int64_t half = scaled < 0 ? -(int64_t)track->duration_ms / 2 : (int64_t)track->duration_ms / 2;
            value = (int32_t)(track->from + (scaled + half) / track->duration_ms);
        }
    }
    bool applied = vk_component_property_set(ctx, track->target, paint, track->property, value);
    if(elapsed >= track->duration_ms || !applied) track->active = false;
    return applied;
}

bool vk_component_animation_start(vk_gui_ctx_t *ctx, vk_component_paint_t *paint,
                                 vk_component_animation_t *track, vk_gui_node_ref_t target,
                                 vk_component_property_t property, int32_t value,
                                 uint32_t duration_ms, uint32_t now_ms)
{
    uint32_t node = vk_gui_node_resolve(ctx, target);
    if(node == VK_GUI_NONE32 || duration_ms > VK_COMPONENT_MAX_DURATION_MS || !vk_component_property_valid(property, value) ||
       (vk_component_property_uses_paint(property) && (paint == NULL || paint->entries == NULL))) return false;

    if(track->active && track->property == property && vk_gui_node_resolve(ctx, track->target) == node &&
       !vk_component_animation_sample(ctx, paint, track, now_ms)) return false;
    int32_t current;
    if(!vk_component_property_get(ctx, target, paint, property, &current)) return false;
    if(duration_ms == 0 || value == current) {
        if(!vk_component_property_set(ctx, target, paint, property, value)) return false;
        track->active = false;
        return true;
    }

    *track = (vk_component_animation_t){
        .target = target, .started_ms = now_ms, .duration_ms = duration_ms,
        .from = current, .to = value, .property = property, .active = true
    };
    return true;
}

bool vk_component_animation_set_x(vk_gui_ctx_t *ctx, vk_gui_node_ref_t target, int16_t x)
{
    return vk_component_property_set(ctx, target, NULL, VK_COMPONENT_OFFSET_X, x);
}

bool vk_component_animation_start_x(vk_gui_ctx_t *ctx, vk_component_animation_t *track,
                                   vk_gui_node_ref_t target, int16_t x,
                                   uint32_t duration_ms, uint32_t now_ms)
{
    return vk_component_animation_start(ctx, NULL, track, target, VK_COMPONENT_OFFSET_X,
                                        x, duration_ms, now_ms);
}

bool vk_component_animation_tick(vk_gui_ctx_t *ctx, vk_component_animation_t *track,
                                uint32_t now_ms)
{
    return vk_component_animation_sample(ctx, NULL, track, now_ms);
}
