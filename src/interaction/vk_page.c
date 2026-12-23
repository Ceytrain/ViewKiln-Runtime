#include <stddef.h>
#include "vk_page_internal.h"
#include "vk_state_internal.h"
#include "viewkiln/asset/vk_policy_blob.h"
#include "viewkiln/render/vk_visual.h"

static uint32_t vk_component_page_count(const vk_gui_ctx_t *ctx)
{
    return ctx == NULL || ctx->h == NULL
               ? 0
               : ctx->h->sec[VK_COMPONENT_SEC_SCREENS].size / sizeof(vk_component_screen_t);
}

uint32_t vk_component_policy_screen_current(const vk_component_policy_t *policy)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return VK_GUI_NONE32;
    uint32_t count = vk_component_page_count(policy->gui);
    return count > 0 && policy->screen >= count ? 0 : policy->screen;
}

vk_gui_view_t vk_component_policy_page_view(const vk_component_policy_t *policy)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return (vk_gui_view_t){0};
    const vk_gui_ctx_t *ctx = policy->gui;
    vk_gui_view_t view = {
        0, ctx->h->node_count, {0, 0, (int32_t)vk_gui_width(ctx), (int32_t)vk_gui_height(ctx)}
    };
    uint32_t current = vk_component_policy_screen_current(policy);
    if(vk_component_page_count(ctx) > 0 && current != VK_GUI_NONE32) {
        const vk_component_screen_t *screens =
            (const vk_component_screen_t *)vk_gui_blob_section(ctx->h, VK_COMPONENT_SEC_SCREENS);
        const vk_component_screen_t *screen = &screens[current];
        view.first = screen->first;
        view.count = screen->count;
    }
    return view;
}

bool vk_component_policy_get_geometry(const vk_component_policy_t *policy, uint32_t node,
                                      vk_gui_node_geometry_t *out)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return false;
    vk_gui_view_t view = vk_component_policy_page_view(policy);
    return vk_gui_node_get_geometry_in(policy->gui, node, &view.viewport, out);
}

static uint32_t vk_component_state_visual(const vk_gui_ctx_t *ctx, uint32_t node, void *user)
{
    const vk_component_policy_t *policy = user;
    uint8_t state = node < policy->storage.state_capacity ? policy->storage.state[node]
                                                          : VK_COMPONENT_STF_NONE;
    return vk_component_visual_for_state_mask(ctx, node, state);
}

static uint32_t vk_component_text_alignment(const vk_gui_ctx_t *ctx, uint32_t node,
                                            uint32_t alignment, void *user)
{
    (void)user;
    if(alignment == VK_GUI_TEXT_ALIGN_LEFT && ctx->nodes[node].type == VK_GUI_NODE_BUTTON)
        return VK_GUI_TEXT_ALIGN_CENTER;
    return alignment;
}

static vk_gui_rect_t vk_component_rect_intersect(vk_gui_rect_t a, const vk_gui_rect_t *b)
{
    if(b == NULL) return a;
    int32_t x0 = a.x > b->x ? a.x : b->x;
    int32_t y0 = a.y > b->y ? a.y : b->y;
    int32_t ax1 = a.x + a.w, bx1 = b->x + b->w;
    int32_t ay1 = a.y + a.h, by1 = b->y + b->h;
    int32_t x1 = ax1 < bx1 ? ax1 : bx1;
    int32_t y1 = ay1 < by1 ? ay1 : by1;
    if(x1 <= x0 || y1 <= y0) return (vk_gui_rect_t){0, 0, 0, 0};
    return (vk_gui_rect_t){x0, y0, x1 - x0, y1 - y0};
}

void vk_component_policy_render_region(vk_component_policy_t *policy, const vk_draw_target_t *target,
                                       const vk_gui_rect_t *clip,
                                       vk_gui_paint_fn paint, vk_gui_patch_fn patch,
                                       vk_gui_subtree_fn subtree, void *user)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL ||
       target == NULL || target->ops == NULL) return;
    policy->screen = vk_component_policy_screen_current(policy);
    vk_gui_view_t view = vk_component_policy_page_view(policy);
    if(clip != NULL) {
        view.viewport = vk_component_rect_intersect(view.viewport, clip);
        if(view.viewport.w <= 0 || view.viewport.h <= 0) return;
    }
    const vk_gui_render_options_t options = {
        .select_visual = vk_component_state_visual,
        .select_text_align = vk_component_text_alignment,
        .visual_user = policy,
        .paint = paint, .paint_user = user,
        .patch = patch, .patch_user = user,
        .render_subtree = subtree, .subtree_user = user,
        .target = target,
    };
    if(policy->overlay_count > 0u && policy->storage.overlays != NULL) {
        vk_gui_layer_t layers[17];
        uint32_t lc = 0u;
        layers[lc++] = (vk_gui_layer_t){ .view = view, .modal = false };
        vk_gui_rect_t full_vp = {
            0, 0, (int32_t)vk_gui_width(policy->gui), (int32_t)vk_gui_height(policy->gui)
        };
        if(clip != NULL) full_vp = vk_component_rect_intersect(full_vp, clip);
        for(uint32_t i = 0u; i < policy->overlay_count && lc < 17u; i++) {
            uint32_t onode = policy->storage.overlays[i].node;
            const vk_gui_node_t *gn = vk_gui_node_get(policy->gui, onode);
            if(gn == NULL) continue;
            layers[lc++] = (vk_gui_layer_t){
                .view = { onode, gn->subtree, full_vp },
                .modal = policy->storage.overlays[i].modal,
            };
        }
        (void)vk_gui_render_layers_with_options(policy->gui, layers, lc, &options);
        return;
    }
    vk_gui_render_view_with_options(policy->gui, &view, &options);
}

void vk_component_policy_render_full(vk_component_policy_t *policy, const vk_draw_target_t *target,
                                     vk_gui_paint_fn paint, vk_gui_patch_fn patch,
                                     vk_gui_subtree_fn subtree, void *user)
{
    vk_component_policy_render_region(policy, target, NULL, paint, patch, subtree, user);
}

void vk_component_policy_render_ex(vk_component_policy_t *policy, const vk_draw_target_t *target,
                                   vk_gui_paint_fn paint, vk_gui_patch_fn patch, void *user)
{
    vk_component_policy_render_full(policy, target, paint, patch, NULL, user);
}

void vk_component_policy_render_to(vk_component_policy_t *policy, const vk_draw_target_t *target)
{
    vk_component_policy_render_ex(policy, target, NULL, NULL, NULL);
}

void vk_component_policy_screen_show(vk_component_policy_t *policy, uint32_t idx)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return;
    vk_gui_ctx_t *ctx = policy->gui;
    uint32_t count = vk_component_page_count(ctx);
    if(count > 0 && idx >= count) return;
    uint32_t current = vk_component_policy_screen_current(policy);
    if(current == idx) {
        policy->screen = current;
        return;
    }

    vk_gui_view_t view = vk_component_policy_page_view(policy);
    vk_gui_hook_nodes_leaving(ctx, view.first, view.count);

    policy->screen = idx;
    ctx->dirty = true;
    vk_gui_repaint_all(ctx);
}
