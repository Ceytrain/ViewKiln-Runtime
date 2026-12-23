#ifndef VK_RENDER_GEOM3D_INTERNAL_H
#define VK_RENDER_GEOM3D_INTERNAL_H
#include "../asset/vk_geom3d_internal.h"
#include "viewkiln/core/vk_core.h"

typedef struct {
    int32_t sx, cx, sy, cy, extent;
    uint32_t owner, end;
    const vk_gui_anchor_3d_t *first, *next, *limit;
    const vk_gui_anchor_pose_t *from, *to;
    uint16_t fraction, u_offset, view_index;
    uint8_t blur;
} vk_projector_t;

void vk_geom_projector(vk_projector_t *out, const vk_geom_view_t *v, uint32_t node,
                       uint32_t subtree, const vk_gui_rect_t *box, const vk_gui_node_patch_t *patch);
uint8_t vk_geom_anchor(vk_projector_t *p, uint32_t node, vk_gui_rect_t *bounds);
void vk_geom_draw(const vk_draw_target_t *target, const vk_geom_view_t *v, const vk_projector_t *p,
                  const vk_gui_rect_t *box, const vk_gui_rect_t *clip, uint8_t opacity);
#endif
