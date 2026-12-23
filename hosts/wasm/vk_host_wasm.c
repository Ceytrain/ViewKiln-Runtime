#include "viewkiln/interaction/vk_input.h"

#include "../vk_host_replay.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "viewkiln/backend/vk_backend_effects.h"
#include "viewkiln/backend/vk_backend_fb_target.h"
#include "viewkiln/backend/vk_backend_platform.h"
#include "viewkiln/backend/vk_backend_wasm.h"
#include "viewkiln/motion/vk_animator.h"
#include "viewkiln/asset/vk_policy_blob.h"
#include "viewkiln/asset/vk_bundle.h"
#include "viewkiln/interaction/vk_effects.h"
#include "viewkiln/motion/vk_motion.h"
#include "viewkiln/render/vk_paint.h"
#include "viewkiln/interaction/vk_pointer.h"
#include "viewkiln/interaction/vk_range.h"
#include "viewkiln/interaction/vk_text_edit.h"
#include "viewkiln/interaction/vk_state.h"
#include "../vk_host_uib.h"
#include "vk_host_wasm.h"
#include "../vk_setting.h"
#include "viewkiln/workspace/vk_device.h"

static vk_gui_ctx_t vk_host_ctx;
static vk_component_policy_t vk_host_policy;
static void *vk_host_uib_arena;
#define VK_HOST_DIRTY_CAP 32u
static vk_gui_rect_t vk_host_dirty_rects[VK_HOST_DIRTY_CAP];
static uint32_t vk_host_dirty_count = 0;
static int vk_host_dirty_full = 1;
static uint16_t *vk_host_uib_fb = NULL;
static uint8_t  *vk_host_uib_color_fb = NULL;
static uint8_t  *vk_host_uib_rgba = NULL;
static vk_fb_target_t vk_host_uib_fb_target;
static vk_color_fb_target_t vk_host_uib_color_target;
static vk_draw_target_t vk_host_uib_draw_target;
static vk_fb_format_t vk_host_uib_color_format = VK_FB_FMT_RGB565;
static int32_t  vk_host_w = 0, vk_host_h = 0;
static int      vk_host_inited = 0;
static const uint8_t *vk_host_blob = NULL;
static uint32_t vk_host_size = 0;
static int      vk_host_input_kind = 0;

static void vk_host_uib_teardown(void)
{
    vk_host_uib_close(&vk_host_policy, &vk_host_uib_arena);
    free(vk_host_uib_fb);
    free(vk_host_uib_color_fb);
    free(vk_host_uib_rgba);
    vk_host_uib_fb = NULL;
    vk_host_uib_color_fb = NULL;
    vk_host_uib_rgba = NULL;
    vk_host_uib_color_format = VK_FB_FMT_RGB565;
    memset(&vk_host_uib_fb_target, 0, sizeof(vk_host_uib_fb_target));
    memset(&vk_host_uib_color_target, 0, sizeof(vk_host_uib_color_target));
    memset(&vk_host_uib_draw_target, 0, sizeof(vk_host_uib_draw_target));
}

typedef struct {
    bool active;
    bool policy_inited;
    bool behavior_inited;
    bool has_vkb;
    bool has_vka;
    bool has_vkc;

    void *arena;
    size_t arena_size;
    vk_component_workspace_plan_t plan;
    uint16_t width,height;

    vk_component_policy_t policy;
    vk_component_bundle_entry_t uib;
    vk_component_bundle_entry_t vkb;
    vk_component_bundle_entry_t vka;
    vk_component_bundle_entry_t vkc;

    uint16_t *fb_pixels;
    uint8_t  *color_fb;
    uint8_t  *rgba_pixels;
    uint16_t *blur_scratch;
    uint16_t *layer_pixels;
    uint8_t  *layer_alpha;
    size_t    layer_cap;

    vk_fb_format_t color_format;
    vk_fb_target_t fb_target;
    vk_color_fb_target_t color_target;
    vk_draw_target_t draw_target;
    vk_backend_blur_surface_t blur_surface;
    vk_backend_layer_surface_t layer_surface;
    vk_backend_effects_t effects;

    vk_component_paint_t paint;
    vk_component_animator_t animator;
    vk_component_behavior_t behavior;
    vk_component_policy_effects_t effect_adapter;
    vk_component_range_set_t ranges;
    vk_component_text_edit_set_t text_edits;
    vk_component_chart_pool_t charts;

    uint32_t now_ms;
    uint32_t last_signal_id;
    int32_t  last_signal_value;
    uint32_t last_range_uid;
    int32_t  last_range_value;
    uint32_t range_change_seq;
} vk_host_vkp_t;

static vk_host_vkp_t vk_host_vkp;

static vk_host_wasm_app_t vk_host_app = { NULL, NULL, NULL };

void vk_host_wasm_set_app(const vk_host_wasm_app_t *app)
{
    if(app != NULL) vk_host_app = *app;
}

#define VK_HOST_SIGNAL_NAV_SCREEN 0x564B4E56u /* "VKNV": auto screen nav from data-to-screen */

/* Optional, caller-owned trace. Keep the existing zero-import module usable
 * by render-only hosts. Count every emission, including repeats and overflow. */
static uint32_t *trace_pairs;
static uint32_t trace_capacity, trace_count;

void vk_host_wasm_watch(uint32_t *pairs, uint32_t capacity)
{
    trace_pairs = pairs;
    trace_capacity = pairs ? capacity : 0;
    trace_count = 0;
}

uint32_t vk_host_wasm_take_signals(void)
{
    uint32_t n = trace_count;
    trace_count = 0;
    return n;
}

static void vk_host_on_signal(void *user, uint32_t signal_id, int32_t value)
{
    vk_host_vkp_t *v = (vk_host_vkp_t *)user;
    if(v == NULL) return;
    v->last_signal_id = signal_id;
    v->last_signal_value = value;
    if(trace_capacity) {
        uint32_t index = (trace_count++ % trace_capacity) * 2u;
        trace_pairs[index] = signal_id;
        trace_pairs[index + 1u] = (uint32_t)value;
    }
    if(signal_id == VK_HOST_SIGNAL_NAV_SCREEN && value >= 0 && v->policy_inited) {
        vk_component_policy_screen_show(&v->policy, (uint32_t)value);
    }
}

static void vk_host_on_range_change(void *user, uint32_t uid, int32_t value)
{
    vk_host_vkp_t *v = (vk_host_vkp_t *)user;
    if(v == NULL) return;
    v->last_range_uid = uid;
    v->last_range_value = value;
    v->range_change_seq++;
    if(v->has_vkb && v->behavior_inited && uid != 0u) {
        (void)vk_component_behavior_dispatch(&v->behavior, &vk_host_ctx,
                                             VK_EVENT_CHANGE(uid), value, v->now_ms);
    }
}

static void vk_host_on_text_change(void *user, uint32_t uid,
                                   const char *utf8, uint32_t len, bool submitted)
{
    (void)utf8;
    vk_host_vkp_t *v = (vk_host_vkp_t *)user;
    if(v == NULL) return;
    if(v->has_vkb && v->behavior_inited && uid != 0u) {
        uint32_t ev_id = submitted ? VK_EVENT_SUBMIT(uid) : VK_EVENT_CHANGE(uid);
        (void)vk_component_behavior_dispatch(&v->behavior, &vk_host_ctx,
                                             ev_id, (int32_t)vk_component_text_event_length(
                                                 &v->text_edits, uid, len), v->now_ms);
    }
}

static void vk_host_vkp_teardown(void)
{
    vk_host_vkp.active = false;
    vk_component_text_edit_deinit(&vk_host_vkp.text_edits);
    vk_component_chart_pool_deinit(&vk_host_vkp.charts);
    vk_component_range_deinit(&vk_host_vkp.ranges);
    if(vk_host_vkp.behavior_inited) {
        vk_component_behavior_unmount(&vk_host_vkp.behavior);
        vk_host_vkp.behavior_inited = false;
    }
    if(vk_host_vkp.policy_inited) {
        vk_component_policy_deinit(&vk_host_vkp.policy);
        vk_host_vkp.policy_inited = false;
    }
    free(vk_host_vkp.arena);
    free(vk_host_vkp.fb_pixels);
    free(vk_host_vkp.color_fb);
    free(vk_host_vkp.rgba_pixels);
    free(vk_host_vkp.blur_scratch);
    free(vk_host_vkp.layer_pixels);
    free(vk_host_vkp.layer_alpha);
    memset(&vk_host_vkp, 0, sizeof(vk_host_vkp));
}

static int vk_host_vkp_mount_slices(void)
{
    vk_component_workspace_slices_t slices;
    if(!vk_component_workspace_layout(vk_host_vkp.arena, vk_host_vkp.arena_size,
                                      &vk_host_vkp.plan, &slices))
        return -1;

    vk_component_text_edit_deinit(&vk_host_vkp.text_edits);
    vk_component_chart_pool_deinit(&vk_host_vkp.charts);
    vk_component_range_deinit(&vk_host_vkp.ranges);
    if(vk_host_vkp.behavior_inited) {
        vk_component_behavior_unmount(&vk_host_vkp.behavior);
        vk_host_vkp.behavior_inited = false;
    }
    if(vk_host_vkp.policy_inited) {
        vk_component_policy_deinit(&vk_host_vkp.policy);
        vk_host_vkp.policy_inited = false;
    }

    slices.policy.layout.width=vk_host_vkp.width;
    slices.policy.layout.height=vk_host_vkp.height;
    vk_gui_err_t err = vk_component_policy_init(&vk_host_vkp.policy, &vk_host_ctx,
                                                &slices.policy,
                                                vk_host_vkp.uib.bytes, vk_host_vkp.uib.size);
    if(err != VK_GUI_OK) return (int)err;
    vk_host_vkp.policy_inited = true;

    memset(&vk_host_vkp.paint, 0, sizeof(vk_host_vkp.paint));
    vk_host_vkp.paint.entries = slices.paint_entries;
    vk_host_vkp.paint.capacity = slices.paint_capacity;
    vk_host_vkp.paint.effects = &vk_host_vkp.effects;
    vk_host_vkp.paint.target = &vk_host_vkp.draw_target;
    vk_host_vkp.policy.repaint_effects = vk_component_repaint_subtree_effects;
    vk_host_vkp.policy.repaint_user = &vk_host_vkp.paint;

    vk_component_animator_init(&vk_host_vkp.animator,
                               slices.anim_tracks, slices.anim_track_capacity,
                               slices.anim_bindings, slices.anim_binding_capacity);

    vk_host_vkp.now_ms = 0u;
    trace_count = 0;
    vk_host_vkp.last_signal_id = 0u;
    vk_host_vkp.last_signal_value = 0;
    vk_host_vkp.last_range_uid = 0u;
    vk_host_vkp.last_range_value = 0;
    vk_host_vkp.range_change_seq = 0u;

    vk_component_range_init(&vk_host_vkp.ranges, &vk_host_vkp.policy,
                            slices.ranges, slices.range_capacity,
                            vk_host_on_range_change, &vk_host_vkp);
    if(!vk_component_chart_pool_init(&vk_host_vkp.charts, &vk_host_ctx,
                                     slices.charts, slices.chart_capacity,
                                     slices.chart_samples, slices.chart_sample_capacity,
                                     vk_host_vkp.has_vkc ? vk_host_vkp.vkc.bytes : NULL,
                                     vk_host_vkp.has_vkc ? vk_host_vkp.vkc.size : 0u)) {
        return -6;
    }
    /* Seed preview wave for empty charts in Studio/WASM preview */
    for(uint32_t ci = 0u; ci < vk_host_vkp.charts.count; ci++) {
        vk_component_chart_t *ch = &vk_host_vkp.charts.items[ci];
        if(ch->count == 0u && ch->capacity >= 2u) {
            static const int32_t k_wave[12] = { 22, 38, 31, 56, 48, 72, 65, 84, 58, 76, 68, 90 };
            uint32_t n = ch->capacity < 12u ? ch->capacity : 12u;
            int32_t lo = ch->min_val;
            int32_t hi = ch->max_val > lo ? ch->max_val : (lo + 100);
            for(uint32_t k = 0u; k < n; k++) {
                int32_t val = lo + (int32_t)(((int64_t)(hi - lo) * k_wave[k]) / 100);
                ch->samples[k] = (int16_t)val;
            }
            ch->count = n;
            ch->head = n % ch->capacity;
        }
    }
    vk_component_text_edit_init(&vk_host_vkp.text_edits, &vk_host_vkp.policy,
                                slices.text_edits, slices.text_edit_capacity,
                                vk_host_on_text_change, &vk_host_vkp);
    if(vk_host_vkp.has_vkc) {
        if(!vk_component_policy_load_values(&vk_host_vkp.policy, vk_host_vkp.vkc.bytes, vk_host_vkp.vkc.size) ||
           !vk_component_range_load(&vk_host_vkp.ranges,
                                    vk_host_vkp.vkc.bytes, vk_host_vkp.vkc.size) ||
           !vk_component_text_edit_load(&vk_host_vkp.text_edits,
                                        vk_host_vkp.vkc.bytes, vk_host_vkp.vkc.size))
            return -5;
    }

    if(vk_host_vkp.has_vkb) {
        vk_host_vkp.effect_adapter.numeric = &vk_host_vkp.ranges;
        vk_host_vkp.effect_adapter.policy = &vk_host_vkp.policy;
        vk_host_vkp.effect_adapter.text_edits = &vk_host_vkp.text_edits;
        vk_host_vkp.effect_adapter.on_signal = vk_host_on_signal;
        vk_host_vkp.effect_adapter.signal_user = &vk_host_vkp;

        const vk_component_behavior_storage_t bs = {
            .states = slices.behavior_states,
            .state_capacity = slices.behavior_state_capacity,
            .nodes = slices.behavior_nodes,
            .node_capacity = slices.behavior_node_capacity,
            .tracks = NULL,
            .track_capacity = 0u,
            .paint = &vk_host_vkp.paint,
            .effect_host = vk_component_policy_effect_host(&vk_host_vkp.effect_adapter),
            .animator = &vk_host_vkp.animator,
        };
        uint32_t root_node = vk_host_vkp.vkb.root_uid != 0u
            ? vk_gui_node_by_uid(&vk_host_ctx, vk_host_vkp.vkb.root_uid)
            : 0u;
        if(root_node == VK_GUI_NONE32) return -2;
        if(!vk_component_behavior_mount(&vk_host_vkp.behavior, &vk_host_ctx, root_node,
                                        vk_host_vkp.vkb.bytes, vk_host_vkp.vkb.size, &bs))
            return -3;
        vk_host_vkp.behavior_inited = true;
    }

    if(vk_host_vkp.has_vka) {
        if(!vk_component_animator_sync_state(&vk_host_vkp.animator, &vk_host_ctx,
                                             vk_component_policy_state_query, &vk_host_vkp.policy,
                                             vk_host_vkp.vka.bytes, vk_host_vkp.vka.size,
                                             &vk_host_vkp.paint, vk_host_vkp.now_ms))
            return -4;
    }

    if(vk_host_vkp.has_vkb &&
       !vk_component_behavior_commit(&vk_host_vkp.behavior, &vk_host_ctx, vk_host_vkp.now_ms))
        return -3;
    return 0;
}

static void vk_host_vkp_sync_anim(void)
{
    if(vk_host_vkp.active && vk_host_vkp.has_vka) {
        (void)vk_component_animator_sync_state(&vk_host_vkp.animator, &vk_host_ctx,
                                               vk_component_policy_state_query, &vk_host_vkp.policy,
                                               vk_host_vkp.vka.bytes, vk_host_vkp.vka.size,
                                               &vk_host_vkp.paint, vk_host_vkp.now_ms);
    }
}

void *vk_host_wasm_alloc(uint32_t n) { return malloc(n); }
void  vk_host_wasm_free(void *p) { free(p); }

int vk_host_wasm_load_viewport(const uint8_t *blob, uint32_t size, uint32_t width, uint32_t height)
{
    vk_host_vkp_teardown();
    vk_host_uib_teardown();
    vk_host_inited = 0;
    vk_host_blob = NULL;
    vk_host_size = 0u;
    vk_host_w = 0;
    vk_host_h = 0;
    vk_host_dirty_full = 1;
    vk_host_dirty_count = 0;

    if(blob == NULL || size < 4u) return -1;

    if(memcmp(blob, "VKP1", 4) == 0) {
        vk_component_bundle_entry_t uib = {0}, vkb = {0}, vka = {0}, vkc = {0};
        if(!vk_component_bundle_find(blob, size, VK_BUNDLE_VKU1, NULL, &uib))
            return -10;
        bool has_vkb = vk_component_bundle_find(blob, size, VK_BUNDLE_VKB1, NULL, &vkb);
        bool has_vka = vk_component_bundle_find(blob, size, VK_BUNDLE_VKA2, NULL, &vka);
        bool has_vkc = vk_component_bundle_find(blob, size, VK_BUNDLE_VKC1, NULL, &vkc);

        const vk_component_workspace_config_t cfg = {
            .extra_overrides = 24u,
            .repaint_capacity = VK_REPAINT_AUTO,
            .extra_paint = 24u,
            .extra_tracks = 24u,
            .extra_values = 8u,
        };
        vk_component_workspace_plan_t plan;
        if(!vk_component_workspace_measure_bundle(blob, size, &cfg, &plan))
            return -11;

        size_t arena_size = plan.total_bytes > 0u ? plan.total_bytes : 8u;
        void *arena = calloc(1u, arena_size);
        if(arena == NULL) return -12;

        vk_host_vkp.arena = arena;
        vk_host_vkp.arena_size = arena_size;
        vk_host_vkp.plan = plan;
        vk_host_vkp.uib = uib;
        vk_host_vkp.vkb = vkb;
        vk_host_vkp.vka = vka;
        vk_host_vkp.vkc = vkc;
        vk_host_vkp.has_vkb = has_vkb;
        vk_host_vkp.has_vka = has_vka;
        vk_host_vkp.has_vkc = has_vkc;

        if(uib.size < sizeof(vk_gui_blob_header_t)) {
            vk_host_vkp_teardown();
            return -13;
        }
        const vk_gui_blob_header_t *hdr = (const vk_gui_blob_header_t *)uib.bytes;
        if(width>UINT16_MAX || height>UINT16_MAX || !vk_gui_supports_viewport(hdr,width,height)) {
            vk_host_vkp_teardown();
            return -13;
        }
        vk_host_vkp.width=(uint16_t)width;
        vk_host_vkp.height=(uint16_t)height;
        int32_t w = (int32_t)(width ? width : hdr->screen_w);
        int32_t h = (int32_t)(height ? height : hdr->screen_h);
        if(w <= 0 || h <= 0) {
            vk_host_vkp_teardown();
            return -13;
        }

        size_t px_count = (size_t)w * (size_t)h;
        size_t scratch_count = (size_t)w * ((size_t)h + 64u);
        size_t layer_cap = px_count < (256u * 256u) ? (256u * 256u) : px_count;
        vk_fb_format_t fmt = vk_color_fb_normalize_format(hdr->color_format);
        vk_host_vkp.color_format = fmt;

        vk_host_vkp.rgba_pixels  = (uint8_t *)calloc(px_count * 4u, 1u);
        vk_host_vkp.layer_pixels = (uint16_t *)calloc(layer_cap, sizeof(uint16_t));
        vk_host_vkp.layer_alpha  = (uint8_t *)calloc(layer_cap, 1u);
        vk_host_vkp.layer_cap    = layer_cap;

        if(fmt == VK_FB_FMT_RGB565) {
            vk_host_vkp.fb_pixels    = (uint16_t *)calloc(px_count, sizeof(uint16_t));
            vk_host_vkp.blur_scratch = (uint16_t *)calloc(scratch_count, sizeof(uint16_t));
            if(!vk_host_vkp.fb_pixels || !vk_host_vkp.rgba_pixels || !vk_host_vkp.blur_scratch ||
               !vk_host_vkp.layer_pixels || !vk_host_vkp.layer_alpha) {
                vk_host_vkp_teardown();
                return -14;
            }
            vk_fb_target_init(&vk_host_vkp.fb_target, vk_host_vkp.fb_pixels, w, h);
            vk_host_vkp.draw_target = vk_fb_target_draw(&vk_host_vkp.fb_target);

            vk_host_vkp.blur_surface.pixels = vk_host_vkp.fb_pixels;
            vk_host_vkp.blur_surface.scratch = vk_host_vkp.blur_scratch;
            vk_host_vkp.blur_surface.width = w;
            vk_host_vkp.blur_surface.height = h;
            vk_host_vkp.blur_surface.stride = w;
            vk_host_vkp.blur_surface.scratch_pixels = scratch_count;
            vk_host_vkp.effects.backdrop_surface = &vk_host_vkp.blur_surface;
        } else {
            size_t fb_bytes = vk_color_fb_buffer_bytes(fmt, w, h);
            if(fb_bytes == 0u) {
                vk_host_vkp_teardown();
                return -14;
            }
            vk_host_vkp.color_fb = (uint8_t *)calloc(1u, fb_bytes);
            if(!vk_host_vkp.color_fb || !vk_host_vkp.rgba_pixels ||
               !vk_host_vkp.layer_pixels || !vk_host_vkp.layer_alpha ||
               !vk_color_fb_target_init(&vk_host_vkp.color_target, vk_host_vkp.color_fb, fb_bytes, w, h, 0u, fmt)) {
                vk_host_vkp_teardown();
                return -14;
            }
            vk_host_vkp.draw_target = vk_color_fb_target_draw(&vk_host_vkp.color_target);
            vk_host_vkp.effects.backdrop_surface = NULL;
        }

        vk_host_vkp.layer_surface.pixels = vk_host_vkp.layer_pixels;
        vk_host_vkp.layer_surface.alpha = vk_host_vkp.layer_alpha;
        vk_host_vkp.layer_surface.pixel_capacity = layer_cap;

        vk_host_vkp.effects.layer_surface = &vk_host_vkp.layer_surface;

        int mount_rc = vk_host_vkp_mount_slices();
        if(mount_rc != 0) {
            vk_host_vkp_teardown();
            return mount_rc;
        }

        vk_host_vkp.active = true;
        vk_host_blob = blob;
        vk_host_size = size;
        vk_host_w = w;
        vk_host_h = h;
        vk_host_inited = 1;
        return 0;
    }

    if(width || height) return -13; /* Explicit sizes require a measured bundle. */
    vk_gui_err_t e = vk_host_uib_open(&vk_host_ctx, &vk_host_policy, &vk_host_uib_arena, blob, size);
    if(e != VK_GUI_OK) return (int)e;
    int32_t w = (int32_t)vk_host_ctx.h->screen_w;
    int32_t h = (int32_t)vk_host_ctx.h->screen_h;
    if(w <= 0 || h <= 0) {
        vk_host_uib_teardown();
        return -100;
    }
    size_t px_count = (size_t)w * (size_t)h;
    vk_fb_format_t fmt = vk_color_fb_normalize_format(vk_host_ctx.h->color_format);
    vk_host_uib_color_format = fmt;
    vk_host_uib_rgba = (uint8_t *)calloc(px_count * 4u, 1u);
    if(fmt == VK_FB_FMT_RGB565) {
        vk_host_uib_fb = (uint16_t *)calloc(px_count, sizeof(uint16_t));
        if(vk_host_uib_fb == NULL || vk_host_uib_rgba == NULL) {
            vk_host_uib_teardown();
            return -100;
        }
        vk_fb_target_init(&vk_host_uib_fb_target, vk_host_uib_fb, w, h);
        vk_host_uib_draw_target = vk_fb_target_draw(&vk_host_uib_fb_target);
    } else {
        size_t fb_bytes = vk_color_fb_buffer_bytes(fmt, w, h);
        vk_host_uib_color_fb = fb_bytes > 0u ? (uint8_t *)calloc(1u, fb_bytes) : NULL;
        if(vk_host_uib_color_fb == NULL || vk_host_uib_rgba == NULL ||
           !vk_color_fb_target_init(&vk_host_uib_color_target, vk_host_uib_color_fb, fb_bytes, w, h, 0u, fmt)) {
            vk_host_uib_teardown();
            return -100;
        }
        vk_host_uib_draw_target = vk_color_fb_target_draw(&vk_host_uib_color_target);
    }
    vk_host_blob = blob;
    vk_host_size = size;
    vk_host_w = w;
    vk_host_h = h;
    vk_host_inited = 1;
    return 0;
}

int vk_host_wasm_load(const uint8_t *blob, uint32_t size)
{
    return vk_host_wasm_load_viewport(blob,size,0,0);
}

void vk_host_wasm_set_input(int kind)
{
    vk_host_input_kind = kind;
    vk_component_input_t mode = kind ? VK_COMPONENT_INPUT_TOUCH : VK_COMPONENT_INPUT_MOUSE;
    if(vk_host_vkp.active)
        vk_component_policy_pointer_set_mode(&vk_host_vkp.policy, mode);
    else
        vk_component_policy_pointer_set_mode(&vk_host_policy, mode);
}

void vk_host_wasm_reset(void)
{
    if(vk_host_blob == NULL || vk_host_size == 0u) return;
    if(vk_host_vkp.active) {
        vk_host_vkp.active = false;
        if(vk_host_vkp_mount_slices() != 0) {
            (void)vk_host_wasm_load(NULL, 0);
            return;
        }
        vk_host_vkp.active = true;
        vk_component_policy_pointer_set_mode(&vk_host_vkp.policy,
                                             vk_host_input_kind ? VK_COMPONENT_INPUT_TOUCH
                                                                : VK_COMPONENT_INPUT_MOUSE);
        return;
    }
    if(vk_component_policy_init(&vk_host_policy, &vk_host_ctx, &vk_host_policy.storage,
                                vk_host_blob, vk_host_size) != VK_GUI_OK) return;
    if(vk_host_app.reset != NULL) vk_host_app.reset();
    vk_component_policy_pointer_set_mode(&vk_host_policy,
                                         vk_host_input_kind ? VK_COMPONENT_INPUT_TOUCH
                                                            : VK_COMPONENT_INPUT_MOUSE);
}

void vk_host_wasm_screen(uint32_t idx)
{
    if(vk_host_vkp.active) vk_component_policy_screen_show(&vk_host_vkp.policy, idx);
    else vk_component_policy_screen_show(&vk_host_policy, idx);
}

uint32_t vk_host_wasm_screen_current(void)
{
    return vk_host_vkp.active ? vk_component_policy_screen_current(&vk_host_vkp.policy)
                              : vk_component_policy_screen_current(&vk_host_policy);
}

void vk_host_wasm_set_data(void)
{
    if(vk_host_app.data != NULL)
        vk_host_app.data(vk_host_vkp.active ? &vk_host_vkp.policy : &vk_host_policy);
}

uint32_t vk_host_wasm_event(int kind, int32_t x, int32_t y, int32_t dy)
{
    if(vk_host_vkp.active) {
        static const vk_backend_event_type_t types[] = {VK_BACKEND_EV_DOWN, VK_BACKEND_EV_UP,
            VK_BACKEND_EV_MOVE, VK_BACKEND_EV_SCROLL, VK_BACKEND_EV_CANCEL};
        if((unsigned)kind >= sizeof(types) / sizeof(types[0])) return 0u;
        vk_backend_event_t event = {.type=types[kind], .x=x, .y=y, .dy=dy};
        vk_input_result_t input = vk_input_route(&vk_host_vkp.policy, &vk_host_vkp.ranges,
                                                &vk_host_vkp.text_edits, &event);
        uint32_t ret = 0u;
        if(kind == 1 && !input.captured) {
            ret = input.activation;
            if(ret != VK_GUI_NONE32 && vk_host_vkp.has_vkb) {
                (void)vk_component_behavior_dispatch(&vk_host_vkp.behavior, &vk_host_ctx,
                                                     ret, 0u, vk_host_vkp.now_ms);
            }
            uint32_t dbl_uid = VK_GUI_NONE32;
            if(vk_component_policy_pointer_take_dblclick(&vk_host_vkp.policy, &dbl_uid) &&
               dbl_uid != VK_GUI_NONE32 && dbl_uid != 0u && vk_host_vkp.has_vkb) {
                (void)vk_component_behavior_dispatch(&vk_host_vkp.behavior, &vk_host_ctx,
                                                     VK_EVENT_DBLCLICK(dbl_uid), 1, vk_host_vkp.now_ms);
            }
            uint32_t sw_uid = VK_GUI_NONE32;
            uint8_t sw_dir = 0u;
            if(vk_component_policy_pointer_take_swipe(&vk_host_vkp.policy, &sw_uid, &sw_dir) &&
               sw_uid != VK_GUI_NONE32 && sw_uid != 0u && vk_host_vkp.has_vkb) {
                (void)vk_component_behavior_dispatch(&vk_host_vkp.behavior, &vk_host_ctx,
                                                     VK_EVENT_SWIPE(sw_uid), (int32_t)sw_dir, vk_host_vkp.now_ms);
            }
        }
        vk_host_vkp_sync_anim();
        return ret;
    }

    switch(kind) {
        case 0: vk_component_policy_pointer_down(&vk_host_policy, x, y); return 0;
        case 1: return vk_component_policy_pointer_up(&vk_host_policy, x, y);
        case 2: vk_component_policy_pointer_move(&vk_host_policy, x, y); return 0;
        case 3: vk_component_policy_pointer_scroll_at(&vk_host_policy, x, y, dy); return 0;
        case 4: vk_component_policy_pointer_leave(&vk_host_policy); return 0;
        default: return 0;
    }
}

uint32_t vk_host_wasm_scroll_xy(int32_t x, int32_t y, int32_t dx, int32_t dy)
{
    vk_component_policy_t *pol = vk_host_vkp.active ? &vk_host_vkp.policy : &vk_host_policy;
    return vk_component_policy_pointer_scroll_xy_at(pol, x, y, dx, dy) ? 1u : 0u;
}

int vk_host_wasm_is_bundle(void)
{
    return vk_host_vkp.active ? 1 : 0;
}

int vk_host_wasm_tick(uint32_t dt_ms)
{
    if(!vk_host_vkp.active) {
        (void)vk_component_policy_scroll_tick(&vk_host_policy, dt_ms);
        return vk_component_policy_scroll_active(&vk_host_policy) ? 1 : 0;
    }
    vk_host_vkp.now_ms += dt_ms;
    vk_timer_batch_t batch;
    if(vk_component_policy_timer_begin(&vk_host_vkp.policy, dt_ms, &batch)) {
        uint32_t event;
        while((event = vk_component_policy_timer_take(&vk_host_vkp.policy, &batch)) != 0) {
            if(vk_host_vkp.has_vkb)
                (void)vk_component_behavior_dispatch(&vk_host_vkp.behavior, &vk_host_ctx,
                                                     event, 1, vk_host_vkp.now_ms);
        }
    }
    uint32_t lp_uid = vk_component_policy_pointer_tick(&vk_host_vkp.policy,
                                                        dt_ms > 5000u ? 5000u : dt_ms);
    if(lp_uid != VK_GUI_NONE32 && lp_uid != 0u && vk_host_vkp.has_vkb) {
        (void)vk_component_behavior_dispatch(&vk_host_vkp.behavior, &vk_host_ctx,
                                             VK_EVENT_LONG_PRESS(lp_uid), 1, vk_host_vkp.now_ms);
    }
    if(dt_ms > 100u) dt_ms = 16u;
    vk_host_vkp_sync_anim();
    bool scroll_moved = vk_component_policy_scroll_tick(&vk_host_vkp.policy, dt_ms);
    bool text_active = vk_component_text_edit_tick(&vk_host_vkp.text_edits, dt_ms);
    (void)vk_component_animator_tick(&vk_host_vkp.animator, &vk_host_ctx,
                                     &vk_host_vkp.paint, vk_host_vkp.now_ms);
    return (vk_component_animator_active(&vk_host_vkp.animator) ||
            vk_component_policy_scroll_active(&vk_host_vkp.policy) || scroll_moved || text_active ||
            vk_host_wasm_needs_paint() ||
            (vk_host_vkp.policy.input_down && !vk_host_vkp.policy.dragging && !vk_host_vkp.policy.long_press_fired)) ? 1 : 0;
}

int vk_host_wasm_active(void)
{
    if(!vk_host_vkp.active) return vk_component_policy_scroll_active(&vk_host_policy) ? 1 : 0;
    return (vk_component_animator_active(&vk_host_vkp.animator) ||
            vk_component_policy_scroll_active(&vk_host_vkp.policy) ||
            vk_component_text_edit_has_focus(&vk_host_vkp.text_edits) ||
            vk_component_policy_timer_active(&vk_host_vkp.policy)) ? 1 : 0;
}

int vk_host_wasm_dispatch(uint32_t uid, uint32_t event_id)
{
    if(!vk_host_vkp.active || !vk_host_vkp.has_vkb) return 0;
    bool ok = vk_component_behavior_dispatch(&vk_host_vkp.behavior, &vk_host_ctx,
                                             uid, event_id, vk_host_vkp.now_ms);
    vk_host_vkp_sync_anim();
    return ok ? 1 : 0;
}

/* The WASM host owns policy and behavior directly. Use the same compiled
 * destinations as the native binding, without a second app or a device catalog.
 * A sample can feed a DeviceMetric and a behavior subscription at once. */
int vk_host_wasm_reading(uint32_t route, uint32_t absent, uint32_t metric,
                         int32_t value, const char *text, int checked, int valid)
{
    if(!vk_host_vkp.active || !text) return 0;
    uint32_t idx = vk_gui_node_by_uid(&vk_host_ctx, metric);
    const vk_gui_node_t *node = vk_gui_node_get(&vk_host_ctx, idx);
    if(node && !(node->flags & VK_GUI_NODE_FLAG_DYNAMIC)) {
        idx = vk_gui_node_first_child(&vk_host_ctx, idx);
        while((node = vk_gui_node_get(&vk_host_ctx, idx)) != NULL) {
            if(node->flags & VK_GUI_NODE_FLAG_DYNAMIC) break;
            idx = vk_gui_node_next_sibling(&vk_host_ctx, idx);
        }
    }
    if(node) {
        if(checked >= 0) {
            for(uint32_t i = 0; i < vk_host_ctx.h->node_count; ++i) {
                const vk_gui_node_t *n = &vk_host_ctx.nodes[i];
                if((n->flags & VK_GUI_NODE_FLAG_DYNAMIC) && n->text == node->text)
                    (void)vk_component_policy_set_checked(&vk_host_vkp.policy, i, checked != 0);
            }
        }
        if(vk_gui_set_text(&vk_host_ctx, node->text, text) != 0) return 0;
    }
    if(vk_host_vkp.has_vkb &&
       vk_component_behavior_has_handler(&vk_host_vkp.behavior, route) &&
       vk_component_behavior_has_handler(&vk_host_vkp.behavior, absent))
        return vk_host_wasm_dispatch(valid ? route : absent, valid ? (uint32_t)value : 0);
    return node != NULL;
}

uint32_t vk_host_wasm_text_bytes(void) { return VK_DEVICE_TEXT_BYTES; }

/* The operator explicitly supplies the outcome. A timeout is injected, so
 * wall-clock delays in the browser do not change a pending request. */
vk_setting_t *vk_host_wasm_setting_new(void) { return calloc(1, sizeof(vk_setting_t)); }

uint32_t vk_host_wasm_setting_begin(vk_setting_t *s)
{
    return s ? vk_setting_begin(s, vk_host_vkp.now_ms) : 0;
}

static bool debug_readback(void *ctx, int32_t *out)
{
    *out = *(const int32_t *)ctx;
    return true;
}

int vk_host_wasm_setting_finish(vk_setting_t *s, uint32_t ticket, int outcome, int32_t actual)
{
    if(!s || s->ticket != ticket) return 0;
    if(outcome == VK_SETTING_TIMEOUT || outcome == VK_SETTING_UNKNOWN) {
        if(!vk_setting_expire(s, vk_host_vkp.now_ms, 0,
                              outcome == VK_SETTING_TIMEOUT ? debug_readback : NULL, &actual)) return 0;
    } else if((outcome != VK_SETTING_APPLIED && outcome != VK_SETTING_DENIED) ||
              !vk_setting_resolve(s, ticket, outcome == VK_SETTING_APPLIED, actual)) return 0;
    return (int)s->status;
}

uint32_t vk_host_wasm_last_signal(void)
{
    return vk_host_vkp.active ? vk_host_vkp.last_signal_id : 0u;
}

int32_t vk_host_wasm_last_signal_value(void)
{
    return vk_host_vkp.active ? vk_host_vkp.last_signal_value : 0;
}

int vk_host_wasm_preview_prop(uint32_t node, uint32_t prop_id, int32_t value)
{
    if(!vk_host_vkp.active || vk_gui_node_get(&vk_host_ctx, node) == NULL) return 0;
    vk_gui_node_ref_t ref = vk_gui_node_ref(&vk_host_ctx, node);
    return vk_component_animator_set_property(&vk_host_vkp.animator, &vk_host_ctx,
                                              &vk_host_vkp.paint, ref,
                                              (vk_component_property_t)prop_id, value) ? 1 : 0;
}

int vk_host_wasm_preview_hidden(uint32_t node, int hidden)
{
    vk_gui_node_properties_t properties;
    if(!vk_host_vkp.active || !vk_gui_node_get_properties(&vk_host_ctx, node, &properties)) return 0;
    properties.hidden = hidden != 0;
    return vk_gui_node_set_properties(&vk_host_ctx, node, &properties) ? 1 : 0;
}

int vk_host_wasm_set_prop(uint32_t uid, uint32_t prop_id, int32_t value)
{
    if(!vk_host_vkp.active || uid == 0u) return 0;
    return vk_host_wasm_preview_prop(vk_gui_node_by_uid(&vk_host_ctx, uid), prop_id, value);
}

int vk_host_wasm_set_shadow_color(uint32_t uid, uint32_t rgba)
{
    if(!vk_host_vkp.active) return 0;
    uint32_t node = vk_gui_node_by_uid(&vk_host_ctx, uid);
    if(node == VK_GUI_NONE32) return 0;
    vk_gui_node_ref_t ref = vk_gui_node_ref(&vk_host_ctx, node);
    return vk_component_set_shadow_color(&vk_host_ctx, ref, &vk_host_vkp.paint, rgba) ? 1 : 0;
}

int vk_host_wasm_animate(uint32_t uid, uint32_t prop_id, int32_t target, uint32_t duration_ms)
{
    if(!vk_host_vkp.active) return 0;
    uint32_t node = vk_gui_node_by_uid(&vk_host_ctx, uid);
    if(node == VK_GUI_NONE32) return 0;
    vk_gui_node_ref_t ref = vk_gui_node_ref(&vk_host_ctx, node);
    return vk_component_animator_start_linear(&vk_host_vkp.animator, &vk_host_ctx,
                                              &vk_host_vkp.paint, ref,
                                              (vk_component_property_t)prop_id, target,
                                              duration_ms, vk_host_vkp.now_ms) ? 1 : 0;
}

int vk_host_wasm_set_state(uint32_t uid, uint32_t state_id, int on)
{
    if(!vk_host_vkp.active) return 0;
    uint32_t node = vk_gui_node_by_uid(&vk_host_ctx, uid);
    if(node == VK_GUI_NONE32) return 0;
    bool ok = false;
    bool flag = (on != 0);
    if(state_id == VK_COMPONENT_ST_CHECKED)
        ok = vk_component_policy_set_checked(&vk_host_vkp.policy, node, flag);
    else if(state_id == VK_COMPONENT_ST_DISABLED)
        ok = vk_component_policy_set_disabled(&vk_host_vkp.policy, node, flag);
    else if(state_id == VK_COMPONENT_ST_FOCUS)
        ok = vk_component_policy_set_focus(&vk_host_vkp.policy, node, flag);
    else
        return 0;
    vk_host_vkp_sync_anim();
    return ok ? 1 : 0;
}

uint32_t vk_host_wasm_ram_bytes(void)
{
    return vk_host_vkp.active ? (uint32_t)vk_host_vkp.plan.total_bytes : 0u;
}

static bool keydown(void *self, const vk_backend_event_t *ev)
{
    (void)self;
    return vk_host_vkp.active && vk_host_vkp.has_vkb && !vk_component_range_active(&vk_host_vkp.ranges) &&
           vk_component_behavior_keydown(&vk_host_vkp.behavior, &vk_host_ctx, ev->key, ev->mods, vk_host_vkp.now_ms);
}

uint32_t vk_host_wasm_key(uint32_t key, uint32_t mods)
{
    if(!vk_host_inited) return 0u;
    vk_backend_event_t ev = {0};
    ev.type = VK_BACKEND_EV_KEY_DOWN;
    ev.key = key;
    ev.mods = mods;
    if(vk_host_vkp.active) {
        if(keydown(NULL, &ev)) {
            vk_host_vkp_sync_anim();
            return 0u;
        }
        uint32_t uid = vk_input_route(&vk_host_vkp.policy, &vk_host_vkp.ranges,
                                      &vk_host_vkp.text_edits, &ev).activation;
        if(uid != VK_GUI_NONE32 && uid != 0u && vk_host_vkp.has_vkb) {
            (void)vk_component_behavior_dispatch(&vk_host_vkp.behavior, &vk_host_ctx,
                                                 uid, 0, vk_host_vkp.now_ms);
        }
        vk_host_vkp_sync_anim();
        return uid;
    }
    return vk_component_policy_handle_key(&vk_host_policy, &ev);
}

int vk_host_wasm_encoder(int32_t dy)
{
    if(!vk_host_inited) return 0;
    vk_backend_event_t ev = {0};
    ev.type = VK_BACKEND_EV_ENCODER;
    ev.dy = dy;
    if(vk_host_vkp.active) {
        bool handled = vk_input_route(&vk_host_vkp.policy, &vk_host_vkp.ranges,
                                      &vk_host_vkp.text_edits, &ev).handled;
        vk_host_vkp_sync_anim();
        return handled ? 1 : 0;
    }
    (void)vk_component_policy_handle_key(&vk_host_policy, &ev);
    return 1;
}

int vk_host_wasm_set_range(uint32_t uid, int32_t value)
{
    if(!vk_host_vkp.active) return 0;
    bool ok = vk_component_range_set(&vk_host_vkp.ranges, uid, value);
    vk_host_vkp_sync_anim();
    return ok ? 1 : 0;
}

int32_t vk_host_wasm_get_range(uint32_t uid)
{
    int32_t val = 0;
    if(!vk_host_vkp.active) return 0;
    return vk_component_range_get(&vk_host_vkp.ranges, uid, &val) ? val : 0;
}

uint32_t vk_host_wasm_last_range_uid(void)
{
    return vk_host_vkp.active ? vk_host_vkp.last_range_uid : 0u;
}

int32_t vk_host_wasm_last_range_value(void)
{
    return vk_host_vkp.active ? vk_host_vkp.last_range_value : 0;
}

uint32_t vk_host_wasm_range_seq(void)
{
    return vk_host_vkp.active ? vk_host_vkp.range_change_seq : 0u;
}

int vk_host_wasm_text_input(uint32_t codepoint)
{
    if(!vk_host_inited || !vk_host_vkp.active) return 0;
    vk_backend_event_t ev = {0};
    ev.type = VK_BACKEND_EV_TEXT_INPUT;
    ev.codepoint = codepoint;
    bool handled = vk_input_route(&vk_host_vkp.policy, &vk_host_vkp.ranges,
                                  &vk_host_vkp.text_edits, &ev).handled;
    if(handled) vk_host_vkp_sync_anim();
    return handled ? 1 : 0;
}

int vk_host_wasm_text_paste(const char *utf8)
{
    if(!vk_host_inited || !vk_host_vkp.active) return 0;
    bool changed = vk_component_text_edit_paste(&vk_host_vkp.text_edits, utf8);
    if(changed) vk_host_vkp_sync_anim();
    return changed ? 1 : 0;
}

int vk_host_wasm_set_input_text(uint32_t uid, const char *utf8)
{
    if(!vk_host_inited || !vk_host_vkp.active) return 0;
    bool ok = vk_component_text_edit_set(&vk_host_vkp.text_edits, uid, utf8);
    if(ok) vk_host_vkp_sync_anim();
    return ok ? 1 : 0;
}

const char *vk_host_wasm_get_input_text(uint32_t uid)
{
    if(!vk_host_inited || !vk_host_vkp.active) return NULL;
    return vk_component_text_edit_get(&vk_host_vkp.text_edits, uid);
}

int vk_host_wasm_text_edit_focused(void)
{
    if(!vk_host_inited || !vk_host_vkp.active) return 0;
    return vk_component_text_edit_has_focus(&vk_host_vkp.text_edits) ? 1 : 0;
}

static vk_gui_ctx_t *vk_host_dirty_ctx(void)
{
    if(vk_host_vkp.active && vk_host_vkp.policy_inited) return vk_host_vkp.policy.gui;
    if(vk_host_inited) return vk_host_policy.gui;
    return NULL;
}

static void vk_host_dirty_capture(void)
{
    vk_host_dirty_count = 0;
    vk_host_dirty_full = 1;
    vk_gui_ctx_t *ctx = vk_host_dirty_ctx();
    if(ctx == NULL) return;

    if(vk_gui_repaint_is_full(ctx)) {
        vk_gui_repaint_clear(ctx);
        return;
    }
    uint32_t n = vk_gui_repaint_count(ctx);
    if(n > VK_HOST_DIRTY_CAP) {
        vk_gui_repaint_clear(ctx); /* Export a complete frame, never a prefix. */
        return;
    }
    uint32_t stored = 0;
    for(uint32_t i = 0; i < n; i++) {
        if(!vk_gui_repaint_get(ctx, i, &vk_host_dirty_rects[stored])) break;
        stored++;
    }
    vk_host_dirty_full = stored != n;
    vk_host_dirty_count = stored == n ? stored : 0;
    vk_gui_repaint_clear(ctx);
}

static uint8_t vk_host_vkp_paint_node(const vk_gui_ctx_t *ctx, uint32_t node,
                                      const vk_gui_node_geometry_t *geom,
                                      const vk_gui_visual_t *visual, void *user)
{
    vk_host_vkp_t *v = (vk_host_vkp_t *)user;
    uint8_t handled = vk_component_paint_node(ctx, node, geom, visual, &v->paint);
    if(v->charts.count > 0u) {
        handled |= vk_component_chart_paint_node(&v->charts, node, geom, visual, v->paint.target);
    }
    return handled;
}

static bool vk_host_vkp_paint_patch(const vk_gui_ctx_t *ctx, uint32_t node,
                                    vk_gui_node_patch_t *patch, void *user)
{
    vk_host_vkp_t *v = (vk_host_vkp_t *)user;
    return vk_component_paint_patch(ctx, node, patch, &v->paint);
}

static bool vk_host_vkp_paint_subtree(const vk_gui_ctx_t *ctx, uint32_t node,
                                      const vk_gui_node_geometry_t *geom,
                                      const vk_gui_render_options_t *options, void *user)
{
    vk_host_vkp_t *v = (vk_host_vkp_t *)user;
    return vk_component_paint_subtree(ctx, node, geom, options, &v->paint);
}

int vk_host_wasm_chart_push(uint32_t uid, int32_t sample)
{
    if(!vk_host_vkp.active) return 0;
    return vk_component_chart_push(&vk_host_vkp.charts, uid, (int16_t)sample) ? 1 : 0;
}

int vk_host_wasm_render(void)
{
    if(!vk_host_inited) return 0;
    vk_host_dirty_capture();
    if(vk_host_vkp.active) {
        vk_host_vkp.paint.blur_unavailable = vk_host_vkp.paint.layer_unavailable = false;
        vk_draw_fill(&vk_host_vkp.draw_target, 0, 0, vk_host_w, vk_host_h, 0x000000FFu, 255u);
        vk_component_policy_render_full(&vk_host_vkp.policy, &vk_host_vkp.draw_target,
                                        vk_host_vkp_paint_node, vk_host_vkp_paint_patch,
                                        vk_host_vkp_paint_subtree, &vk_host_vkp);
        return !vk_host_vkp.paint.blur_unavailable && !vk_host_vkp.paint.layer_unavailable;
    }
    vk_draw_fill(&vk_host_uib_draw_target, 0, 0, vk_host_w, vk_host_h, 0x000000FFu, 255u);
    vk_component_policy_render_to(&vk_host_policy, &vk_host_uib_draw_target);
    return 1;
}

int vk_host_wasm_needs_paint(void)
{
    vk_gui_ctx_t *ctx = vk_host_dirty_ctx();
    if(ctx == NULL) return 0;
    /* As in vk_app_repaint_is_full, zero storage changes how we draw,
     * not whether there is a pending change after a clear. */
    if(ctx->repaint_full) return 1;
    return vk_gui_repaint_count(ctx) > 0u ? 1 : 0;
}

int vk_host_wasm_dirty_full(void) { return vk_host_dirty_full; }
uint32_t vk_host_wasm_dirty_count(void) { return vk_host_dirty_count; }

int32_t vk_host_wasm_dirty_x(uint32_t index)
{
    return index < vk_host_dirty_count ? vk_host_dirty_rects[index].x : 0;
}
int32_t vk_host_wasm_dirty_y(uint32_t index)
{
    return index < vk_host_dirty_count ? vk_host_dirty_rects[index].y : 0;
}
int32_t vk_host_wasm_dirty_w(uint32_t index)
{
    return index < vk_host_dirty_count ? vk_host_dirty_rects[index].w : 0;
}
int32_t vk_host_wasm_dirty_h(uint32_t index)
{
    return index < vk_host_dirty_count ? vk_host_dirty_rects[index].h : 0;
}

uint8_t *vk_host_wasm_rgba_rows(uint32_t first, uint32_t rows)
{
    uint8_t *rgba = vk_host_vkp.active ? vk_host_vkp.rgba_pixels : vk_host_uib_rgba;
    vk_fb_format_t fmt = vk_host_vkp.active ? vk_host_vkp.color_format : vk_host_uib_color_format;
    if(!rgba || vk_host_w <= 0 || vk_host_h <= 0 ||
       first >= (uint32_t)vk_host_h || rows == 0 || rows > (uint32_t)vk_host_h - first)
        return NULL;
    size_t offset = (size_t)first * (size_t)vk_host_w;
    if(fmt == VK_FB_FMT_RGB565) {
        uint16_t *fb = vk_host_vkp.active ? vk_host_vkp.fb_pixels : vk_host_uib_fb;
        if(!fb) return NULL;
        vk_backend_rgb565_to_rgba8888(fb + offset, vk_host_w, (int32_t)rows, rgba + offset * 4u);
    } else {
        const vk_color_fb_target_t *ct = vk_host_vkp.active ? &vk_host_vkp.color_target
                                                            : &vk_host_uib_color_target;
        if(!ct->pixels) return NULL;
        vk_color_fb_to_rgba8888_rows(ct, (int32_t)first, (int32_t)rows, rgba + offset * 4u);
    }
    return rgba;
}

uint32_t vk_host_wasm_color_format(void)
{
    if(!vk_host_inited) return (uint32_t)VK_FB_FMT_RGB565;
    return (uint32_t)(vk_host_vkp.active ? vk_host_vkp.color_format : vk_host_uib_color_format);
}

uint8_t *vk_host_wasm_rgba(void)
{
    return vk_host_wasm_rgba_rows(0, vk_host_h > 0 ? (uint32_t)vk_host_h : 0);
}

int32_t vk_host_wasm_width(void) { return vk_host_w; }
int32_t vk_host_wasm_height(void) { return vk_host_h; }

static void vk_host_replay_dispatch(void *self, uint32_t uid, int32_t payload)
{
    (void)self;
    if(vk_host_vkp.active) (void)vk_host_wasm_dispatch(uid, (uint32_t)payload);
    else if(vk_host_app.route) vk_host_app.route(&vk_host_policy, uid);
}

static void vk_host_replay_tick(void *self, uint32_t ms) { (void)self; (void)vk_host_wasm_tick(ms); }
static void vk_host_replay_sync(void *self) { (void)self; if(vk_host_vkp.active) vk_host_vkp_sync_anim(); }

uint32_t vk_host_wasm_replay(const char *events)
{
    if(!vk_host_inited) return 0;
    const vk_host_replay_t replay = { vk_host_vkp.active ? &vk_host_vkp.policy : &vk_host_policy,
                                      NULL, vk_host_replay_dispatch, vk_host_replay_tick, vk_host_replay_sync,
                                      vk_host_vkp.active ? &vk_host_vkp.ranges : NULL,
                                      vk_host_vkp.active ? &vk_host_vkp.text_edits : NULL, keydown };
    return vk_host_replay(&replay, events);
}
