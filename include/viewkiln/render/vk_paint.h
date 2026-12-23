#ifndef VK_COMPONENT_PAINT_H
#define VK_COMPONENT_PAINT_H

#include "viewkiln/backend/vk_backend_effects.h"
#include "viewkiln/core/vk_core.h"

#include "viewkiln/render/vk_property.h"

typedef struct {
    vk_gui_node_ref_t target;
    vk_backend_corners_t corners;
    uint8_t corner_mask;
    uint8_t color_mask;                  /* bit0 bg, bit1 border, bit2 text, bit3 bg2, bit4 grad_ang, bit5 border2, bit6 border_ang */
    int16_t shadow_x, shadow_y, shadow_spread;
    uint16_t shadow_softness, blur_radius;
    int16_t scale_x, scale_y;            /* 1000 is unit scale */
    int32_t rotate_x, rotate_y;          /* signed decidegrees */
    int32_t rotate;                      /* Tenths of a degree */
    int16_t arc_start, arc_sweep;        /* Tenths of a degree */
    uint16_t arc_width;                  /* Pixels, zero for a filled sector */
    uint8_t shadow_opacity;
    uint8_t opacity;                     /* 255 is opaque */
    uint32_t shadow_rgba;
    uint32_t bg_color, border_color, text_color;
    uint32_t bg_color_2, border_color_2;
    int32_t  grad_angle, border_grad_angle;
    uint32_t cached_node;                /* O(1) resolved static node index */
} vk_component_paint_entry_t;

/* Bound recursive offscreen draws independently of scene depth. */
#ifndef VK_LAYER_MAX_DEPTH
#define VK_LAYER_MAX_DEPTH 3
#endif
#if VK_LAYER_MAX_DEPTH < 1 || VK_LAYER_MAX_DEPTH > 255
#error "VK_LAYER_MAX_DEPTH must fit a nonzero uint8_t"
#endif

#define VK_PAINT_BITSET_WORDS 16u        /* 1024 static nodes (128 B bitset) */

typedef struct {
    vk_component_paint_entry_t *entries;
    uint32_t capacity;
    uint32_t active_count;               /* high-water mark of active entries */
    uint64_t has_paint_bits[VK_PAINT_BITSET_WORDS];
    uint64_t has_patch_bits[VK_PAINT_BITSET_WORDS];
    bool     index_valid;
    const vk_gui_ctx_t *index_ctx;
    const vk_backend_effects_t *effects;
    bool blur_unavailable;
    bool layer_unavailable;
    uint8_t compositing; /* active layer depth, zero outside compositing */
    uint32_t compositing_root;
    const vk_draw_target_t *target;
} vk_component_paint_t;

/** Entries are caller-owned and must be zero-initialized. Invalid session references
 * can be reused after reload. Geometry writes only use GUI override storage. */
bool vk_component_property_get(const vk_gui_ctx_t *ctx, vk_gui_node_ref_t target,
                               const vk_component_paint_t *paint,
                               vk_component_property_t property, int32_t *value);
bool vk_component_property_set(vk_gui_ctx_t *ctx, vk_gui_node_ref_t target,
                               vk_component_paint_t *paint,
                               vk_component_property_t property, int32_t value);
bool vk_component_set_shadow_color(vk_gui_ctx_t *ctx, vk_gui_node_ref_t target,
                               vk_component_paint_t *paint, uint32_t rgba);

/** Invalidate shadows and transforms around a geometry edit, with vk_component_paint_t as user. */
void vk_component_repaint_subtree_effects(vk_gui_ctx_t *ctx, uint32_t root, const void *user);

/** Supply as the GUI render paint callback, with vk_component_paint_t as user.
 * Reset blur_unavailable at the start of a frame if the host needs diagnostics. */
uint8_t vk_component_paint_node(const vk_gui_ctx_t *ctx, uint32_t node,
                                const vk_gui_node_geometry_t *geometry,
                                const vk_gui_visual_t *visual, void *user);

/* Paint callback */
bool vk_component_paint_patch(const vk_gui_ctx_t *ctx, uint32_t node,
                              vk_gui_node_patch_t *patch, void *user);

/* Subtree paint callback */
bool vk_component_paint_subtree(const vk_gui_ctx_t *ctx, uint32_t node,
                                const vk_gui_node_geometry_t *geometry,
                                const vk_gui_render_options_t *options, void *user);

/** Inverse-map a screen-space hit coordinate through transformed ancestors for vk_gui_visit_hits_with_options(). */
bool vk_component_paint_map_hit_point(const vk_gui_ctx_t *ctx, uint32_t node,
                                      int32_t screen_x, int32_t screen_y,
                                      int32_t *local_x, int32_t *local_y, void *user);

#endif
