#ifndef VK_GUI_SCENE_INTERNAL_H
#define VK_GUI_SCENE_INTERNAL_H

#include "viewkiln/core/vk_core.h"

bool vk_gui_scene_view_valid(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view);
bool vk_gui_scene_node_in_view(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view, uint32_t node);
const vk_gui_dyn_t *vk_gui_scene_text(const vk_gui_ctx_t *ctx, uint32_t slot);
/** Node bounds with all override offsets and text ink extents applied (screen coordinates). */
bool vk_gui_scene_node_bounds(const vk_gui_ctx_t *ctx, uint32_t node, vk_gui_rect_t *out);
/** Node layout box with override offsets only (excluding text glyph overhang). */
bool vk_gui_scene_node_box(const vk_gui_ctx_t *ctx, uint32_t node, vk_gui_rect_t *out);
/** Expand a node's screen-space bounds to include any overhanging static or dynamic glyphs. */
void vk_gui_scene_expand_text_bounds(const vk_gui_ctx_t *ctx, uint32_t node, vk_gui_rect_t *bounds);
/** Expand a node's layout box by a pre-measured dynamic glyph extent snapshot. */
void vk_gui_scene_expand_dyn_extents(const vk_gui_ctx_t *ctx, uint32_t node,
                                     int32_t width, int32_t line_height,
                                     int32_t min_x, int32_t min_y,
                                     int32_t max_x, int32_t max_y,
                                     vk_gui_rect_t *bounds);
/** Subtree bounding box including both static and attached dynamic descendants. */
bool vk_gui_scene_subtree_bounds(const vk_gui_ctx_t *ctx, uint32_t node, vk_gui_rect_t *out);
bool vk_gui_scene_children_geometry(const vk_gui_ctx_t *ctx, uint32_t node,
                                    vk_gui_children_geometry_t *out);
void vk_gui_scene_clear_node_override(vk_gui_ctx_t *ctx, uint32_t node);
/** Account for a visibility edit on a distinct node. Return true if its hidden bit changes. */
bool vk_gui_scene_plan_hidden(const vk_gui_ctx_t *ctx, uint32_t node, bool hidden, uint32_t *count);

#endif
