#ifndef VK_HOST_VKP_H
#define VK_HOST_VKP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "viewkiln/asset/vk_bundle.h"
#include "viewkiln/backend/vk_backend_draw.h"
#include "viewkiln/backend/vk_backend_effects.h"
#include "viewkiln/backend/vk_backend_events.h"
#include "viewkiln/core/vk_core.h"
#include "viewkiln/interaction/vk_effects.h"
#include "viewkiln/interaction/vk_range.h"
#include "viewkiln/interaction/vk_text_edit.h"
#include "viewkiln/interaction/vk_state.h"
#include "viewkiln/motion/vk_animator.h"
#include "viewkiln/render/vk_paint.h"
#include "viewkiln/vm/vk_behavior.h"
#include "viewkiln/workspace/vk_workspace.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct vk_host_vkp {
    bool loaded;
    bool is_bundle;
    bool has_vkb;
    bool has_vka;
    bool has_vkc;

    uint8_t *blob_copy;
    uint32_t blob_size;

    vk_component_bundle_entry_t uib;
    vk_component_bundle_entry_t vkb;
    vk_component_bundle_entry_t vka;
    vk_component_bundle_entry_t vkc;

    void *arena;
    size_t arena_size;
    vk_component_workspace_plan_t plan;

    vk_gui_ctx_t ctx;
    vk_component_policy_t policy;
    vk_component_behavior_t behavior;
    vk_component_animator_t animator;
    vk_component_paint_t paint;
    vk_component_policy_effects_t effect_adapter;
    vk_component_range_set_t ranges;
    vk_component_text_edit_set_t text_edits;
    vk_backend_effects_t effects;
    vk_backend_blur_surface_t blur_surface;
    vk_backend_layer_surface_t layer_surface;

    uint16_t *blur_scratch;
    size_t blur_scratch_pixels;
    uint16_t *layer_pixels;
    uint8_t *layer_alpha;
    size_t layer_cap;

    uint16_t viewport_w, viewport_h; /* optional request, retained on reload */
    int32_t width;
    int32_t height;
    uint32_t now_ms;
    uint32_t signal_count;
    uint32_t last_signal_id;
    int32_t last_signal_value;
    vk_component_input_t input_mode;
} vk_host_vkp_t;

void vk_host_vkp_init(vk_host_vkp_t *host);
void vk_host_vkp_deinit(vk_host_vkp_t *host);

bool vk_host_vkp_load(vk_host_vkp_t *host, const uint8_t *blob, uint32_t size);
bool vk_host_vkp_reload(vk_host_vkp_t *host, const uint8_t *blob, uint32_t size);
bool vk_host_vkp_load_file(vk_host_vkp_t *host, const char *path);

void vk_host_vkp_set_input_mode(vk_host_vkp_t *host, vk_component_input_t mode);
bool vk_host_vkp_tick(vk_host_vkp_t *host, uint32_t dt_ms);
void vk_host_vkp_sync_anim(vk_host_vkp_t *host);

uint32_t vk_host_vkp_pointer_down(vk_host_vkp_t *host, int32_t x, int32_t y);
uint32_t vk_host_vkp_pointer_up(vk_host_vkp_t *host, int32_t x, int32_t y);
bool vk_host_vkp_pointer_move(vk_host_vkp_t *host, int32_t x, int32_t y);
bool vk_host_vkp_pointer_scroll(vk_host_vkp_t *host, int32_t x, int32_t y, int32_t dy);
void vk_host_vkp_pointer_leave(vk_host_vkp_t *host);
uint32_t vk_host_vkp_handle_event(vk_host_vkp_t *host, const vk_backend_event_t *ev, bool *out_quit);
bool vk_host_vkp_replay_events(vk_host_vkp_t *host, const char *events);

bool vk_host_vkp_render_to(vk_host_vkp_t *host, const vk_draw_target_t *target,
                           uint16_t *backdrop_fb, int32_t backdrop_w, int32_t backdrop_h);

bool vk_host_vkp_repaint_intersects(const vk_host_vkp_t *host, int32_t x, int32_t y, int32_t w, int32_t h);
void vk_host_vkp_repaint_clear(vk_host_vkp_t *host);
void vk_host_vkp_repaint_all(vk_host_vkp_t *host);

int32_t vk_host_vkp_width(const vk_host_vkp_t *host);
int32_t vk_host_vkp_height(const vk_host_vkp_t *host);
size_t vk_host_vkp_ram_bytes(const vk_host_vkp_t *host);
uint32_t vk_host_vkp_flash_bytes(const vk_host_vkp_t *host);
bool vk_host_vkp_anim_active(const vk_host_vkp_t *host);

#ifdef __cplusplus
}
#endif

#endif /* VK_HOST_VKP_H */
