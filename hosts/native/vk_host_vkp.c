#include "viewkiln/interaction/vk_input.h"

#include "../vk_host_replay.h"
#include "vk_host_vkp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "viewkiln/asset/vk_blob.h"
#include "viewkiln/interaction/vk_pointer.h"
#include "viewkiln/motion/vk_motion.h"

#define VK_HOST_SIGNAL_NAV_SCREEN 0x564B4E56u /* "VKNV": auto screen nav from data-to-screen */

static void vk_host_vkp_on_signal(void *user, uint32_t signal_id, int32_t value)
{
    vk_host_vkp_t *host = (vk_host_vkp_t *)user;
    if(host == NULL) return;
    host->signal_count++;
    host->last_signal_id = signal_id;
    host->last_signal_value = value;
    if(signal_id == VK_HOST_SIGNAL_NAV_SCREEN && value >= 0 && host->loaded) {
        vk_component_policy_screen_show(&host->policy, (uint32_t)value);
    }
}

static void vk_host_vkp_on_range_change(void *user, uint32_t uid, int32_t value)
{
    vk_host_vkp_t *host = (vk_host_vkp_t *)user;
    if(host == NULL || !host->loaded) return;
    if(host->has_vkb && uid != 0u) {
        (void)vk_component_behavior_dispatch(&host->behavior, &host->ctx,
                                             VK_EVENT_CHANGE(uid), value, host->now_ms);
    }
}

static void vk_host_vkp_on_text_change(void *user, uint32_t uid,
                                        const char *utf8, uint32_t len, bool submitted)
{
    (void)utf8;
    vk_host_vkp_t *host = user;
    if(!host || !host->loaded || !host->has_vkb || !uid) return;
    uint32_t event = submitted ? VK_EVENT_SUBMIT(uid) : VK_EVENT_CHANGE(uid);
    (void)vk_component_behavior_dispatch(&host->behavior, &host->ctx, event,
        (int32_t)vk_component_text_event_length(&host->text_edits, uid, len), host->now_ms);
}

void vk_host_vkp_init(vk_host_vkp_t *host)
{
    if(host == NULL) return;
    memset(host, 0, sizeof(*host));
    host->input_mode = VK_COMPONENT_INPUT_MOUSE;
}

static void vk_host_vkp_unload_mounted(vk_host_vkp_t *host)
{
    if(host == NULL) return;
    if(host->loaded) {
        vk_component_text_edit_deinit(&host->text_edits);
        vk_component_range_deinit(&host->ranges);
        if(host->has_vkb) {
            vk_component_behavior_unmount(&host->behavior);
        }
        vk_component_policy_deinit(&host->policy);
        host->loaded = false;
    }
    free(host->arena);
    free(host->blur_scratch);
    free(host->layer_pixels);
    free(host->layer_alpha);
    free(host->blob_copy);
    host->arena = NULL;
    host->arena_size = 0u;
    host->blur_scratch = NULL;
    host->blur_scratch_pixels = 0u;
    host->layer_pixels = NULL;
    host->layer_alpha = NULL;
    host->layer_cap = 0u;
    host->blob_copy = NULL;
    host->blob_size = 0u;
    host->is_bundle = false;
    host->has_vkb = false;
    host->has_vka = false;
    host->has_vkc = false;
    memset(&host->plan, 0, sizeof(host->plan));
    memset(&host->ctx, 0, sizeof(host->ctx));
}

void vk_host_vkp_deinit(vk_host_vkp_t *host)
{
    if(host == NULL) return;
    vk_component_input_t mode = host->input_mode;
    vk_host_vkp_unload_mounted(host);
    memset(host, 0, sizeof(*host));
    host->input_mode = mode;
}

static bool vk_host_vkp_prepare_plan(const uint8_t *blob, uint32_t size,
                                     bool *out_is_bundle,
                                     vk_component_bundle_entry_t *out_uib,
                                     vk_component_bundle_entry_t *out_vkb,
                                     bool *out_has_vkb,
                                     vk_component_bundle_entry_t *out_vka,
                                     bool *out_has_vka,
                                     vk_component_bundle_entry_t *out_vkc,
                                     bool *out_has_vkc,
                                     vk_component_workspace_plan_t *out_plan)
{
    if(blob == NULL || size < 4u) return false;

    const vk_component_workspace_config_t cfg = {
        .extra_overrides = 24u,
        .repaint_capacity = VK_REPAINT_AUTO,
        .extra_paint = 24u,
        .extra_tracks = 24u,
        .extra_values = 8u,
        .extra_dyn_nodes = 16u,
    };

    memset(out_uib, 0, sizeof(*out_uib));
    memset(out_vkb, 0, sizeof(*out_vkb));
    memset(out_vka, 0, sizeof(*out_vka));
    memset(out_vkc, 0, sizeof(*out_vkc));
    *out_has_vkb = false;
    *out_has_vka = false;
    *out_has_vkc = false;

    if(memcmp(blob, "VKP1", 4) == 0) {
        *out_is_bundle = true;
        if(!vk_component_bundle_find(blob, size, VK_BUNDLE_VKU1, NULL, out_uib))
            return false;
        *out_has_vkb = vk_component_bundle_find(blob, size, VK_BUNDLE_VKB1, NULL, out_vkb);
        *out_has_vka = vk_component_bundle_find(blob, size, VK_BUNDLE_VKA2, NULL, out_vka);
        *out_has_vkc = vk_component_bundle_find(blob, size, VK_BUNDLE_VKC1, NULL, out_vkc);
        if(!vk_component_workspace_measure_bundle(blob, size, &cfg, out_plan))
            return false;
    } else {
        *out_is_bundle = false;
        out_uib->bytes = blob;
        out_uib->size = size;
        if(vk_gui_blob_validate(blob, size) != VK_GUI_OK)
            return false;
        if(vk_component_state_audit(blob, size) != VK_GUI_OK)
            return false;
        if(!vk_component_workspace_measure(blob, size, NULL, 0u, NULL, 0u, &cfg, out_plan))
            return false;
    }

    if(out_uib->size < sizeof(vk_gui_blob_header_t)) return false;
    const vk_gui_blob_header_t *hdr = (const vk_gui_blob_header_t *)out_uib->bytes;
    if(hdr->screen_w == 0u || hdr->screen_h == 0u) return false;
    return true;
}

static bool vk_host_vkp_install(vk_host_vkp_t *host, const uint8_t *blob, uint32_t size)
{
    if(host == NULL || blob == NULL || size < 4u) return false;

    uint8_t *blob_copy = (uint8_t *)malloc(size);
    if(blob_copy == NULL) return false;
    memcpy(blob_copy, blob, size);

    bool is_bundle = false, has_vkb = false, has_vka = false, has_vkc = false;
    vk_component_bundle_entry_t uib, vkb, vka, vkc;
    vk_component_workspace_plan_t plan;
    if(!vk_host_vkp_prepare_plan(blob_copy, size, &is_bundle,
                                 &uib, &vkb, &has_vkb, &vka, &has_vka, &vkc, &has_vkc, &plan)) {
        free(blob_copy);
        return false;
    }

    const vk_gui_blob_header_t *hdr = (const vk_gui_blob_header_t *)uib.bytes;
    if(!vk_gui_supports_viewport(hdr, host->viewport_w, host->viewport_h)) {
        free(blob_copy);
        return false;
    }
    int32_t w = host->viewport_w ? host->viewport_w : (int32_t)hdr->screen_w;
    int32_t h = host->viewport_h ? host->viewport_h : (int32_t)hdr->screen_h;
    size_t px_count = (size_t)w * (size_t)h;
    size_t scratch_count = (size_t)w * ((size_t)h + 64u);
    size_t layer_cap = px_count < (256u * 256u) ? (256u * 256u) : px_count;
    size_t arena_size = plan.total_bytes > 0u ? plan.total_bytes : 8u;

    void *arena = calloc(1u, arena_size);
    uint16_t *blur_scratch = (uint16_t *)calloc(scratch_count, sizeof(uint16_t));
    uint16_t *layer_pixels = (uint16_t *)calloc(layer_cap, sizeof(uint16_t));
    uint8_t *layer_alpha = (uint8_t *)calloc(layer_cap, 1u);
    if(arena == NULL || blur_scratch == NULL || layer_pixels == NULL || layer_alpha == NULL) {
        free(arena);
        free(blur_scratch);
        free(layer_pixels);
        free(layer_alpha);
        free(blob_copy);
        return false;
    }

    vk_component_workspace_slices_t slices;
    if(!vk_component_workspace_layout(arena, arena_size, &plan, &slices)) {
        free(arena);
        free(blur_scratch);
        free(layer_pixels);
        free(layer_alpha);
        free(blob_copy);
        return false;
    }

    vk_component_input_t saved_mode = host->input_mode;
    vk_host_vkp_unload_mounted(host);

    host->blob_copy = blob_copy;
    host->blob_size = size;
    host->is_bundle = is_bundle;
    host->uib = uib;
    host->vkb = vkb;
    host->has_vkb = has_vkb;
    host->vka = vka;
    host->has_vka = has_vka;
    host->vkc = vkc;
    host->has_vkc = has_vkc;
    host->arena = arena;
    host->arena_size = arena_size;
    host->plan = plan;
    host->blur_scratch = blur_scratch;
    host->blur_scratch_pixels = scratch_count;
    host->layer_pixels = layer_pixels;
    host->layer_alpha = layer_alpha;
    host->layer_cap = layer_cap;
    host->width = w;
    host->height = h;
    host->now_ms = 0u;
    host->signal_count = 0u;
    host->last_signal_id = 0u;
    host->last_signal_value = 0;
    host->input_mode = saved_mode;

    slices.policy.layout.width = host->viewport_w;
    slices.policy.layout.height = host->viewport_h;
    if(vk_component_policy_init(&host->policy, &host->ctx, &slices.policy,
                                host->uib.bytes, host->uib.size) != VK_GUI_OK) {
        vk_host_vkp_unload_mounted(host);
        return false;
    }
    host->loaded = true;
    vk_component_policy_pointer_set_mode(&host->policy, host->input_mode);

    memset(&host->effects, 0, sizeof(host->effects));
    memset(&host->blur_surface, 0, sizeof(host->blur_surface));
    memset(&host->layer_surface, 0, sizeof(host->layer_surface));
    host->layer_surface.pixels = host->layer_pixels;
    host->layer_surface.alpha = host->layer_alpha;
    host->layer_surface.pixel_capacity = host->layer_cap;
    host->effects.layer_surface = &host->layer_surface;

    memset(&host->paint, 0, sizeof(host->paint));
    host->paint.entries = slices.paint_entries;
    host->paint.capacity = slices.paint_capacity;
    host->paint.effects = &host->effects;
    host->policy.repaint_effects = vk_component_repaint_subtree_effects;
    host->policy.repaint_user = &host->paint;

    vk_component_animator_init(&host->animator,
                               slices.anim_tracks, slices.anim_track_capacity,
                               slices.anim_bindings, slices.anim_binding_capacity);

    vk_component_range_init(&host->ranges, &host->policy,
                            slices.ranges, slices.range_capacity,
                            vk_host_vkp_on_range_change, host);
    vk_component_text_edit_init(&host->text_edits, &host->policy,
                                slices.text_edits, slices.text_edit_capacity,
                                vk_host_vkp_on_text_change, host);
    if(host->has_vkc) {
        if(!vk_component_policy_load_values(&host->policy, host->vkc.bytes, host->vkc.size) ||
           !vk_component_range_load(&host->ranges, host->vkc.bytes, host->vkc.size) ||
           !vk_component_text_edit_load(&host->text_edits, host->vkc.bytes, host->vkc.size)) {
            vk_host_vkp_unload_mounted(host);
            return false;
        }
    }

    if(host->has_vkb) {
        host->effect_adapter.numeric = &host->ranges;
        host->effect_adapter.text_edits = &host->text_edits;
        host->effect_adapter.policy = &host->policy;
        host->effect_adapter.on_signal = vk_host_vkp_on_signal;
        host->effect_adapter.signal_user = host;

        const vk_component_behavior_storage_t bs = {
            .states = slices.behavior_states,
            .state_capacity = slices.behavior_state_capacity,
            .nodes = slices.behavior_nodes,
            .node_capacity = slices.behavior_node_capacity,
            .tracks = NULL,
            .track_capacity = 0u,
            .paint = &host->paint,
            .effect_host = vk_component_policy_effect_host(&host->effect_adapter),
            .animator = &host->animator,
        };
        uint32_t root_node = host->vkb.root_uid != 0u
            ? vk_gui_node_by_uid(&host->ctx, host->vkb.root_uid)
            : 0u;
        if(root_node == VK_GUI_NONE32 ||
           !vk_component_behavior_mount(&host->behavior, &host->ctx, root_node,
                                        host->vkb.bytes, host->vkb.size, &bs)) {
            host->has_vkb = false;
            vk_host_vkp_unload_mounted(host);
            return false;
        }
    }

    if(host->has_vka) {
        if(!vk_component_animator_sync_state(&host->animator, &host->ctx,
                                             vk_component_policy_state_query, &host->policy,
                                             host->vka.bytes, host->vka.size,
                                             &host->paint, host->now_ms)) {
            vk_host_vkp_unload_mounted(host);
            return false;
        }
    }

    /* Match the application and Wasm activation boundary. All bindings and
     * animation state must exist before the first commit can publish effects. */
    if(host->has_vkb &&
       !vk_component_behavior_commit(&host->behavior, &host->ctx, host->now_ms)) {
        vk_host_vkp_unload_mounted(host);
        return false;
    }
    vk_gui_repaint_all(&host->ctx);
    return true;
}

bool vk_host_vkp_load(vk_host_vkp_t *host, const uint8_t *blob, uint32_t size)
{
    return vk_host_vkp_install(host, blob, size);
}

bool vk_host_vkp_reload(vk_host_vkp_t *host, const uint8_t *blob, uint32_t size)
{
    return vk_host_vkp_install(host, blob, size);
}

bool vk_host_vkp_load_file(vk_host_vkp_t *host, const char *path)
{
    if(host == NULL || path == NULL) return false;
    FILE *f = fopen(path, "rb");
    if(f == NULL) return false;
    if(fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return false;
    }
    long len = ftell(f);
    if(len <= 0 || len > 64L * 1024L * 1024L || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return false;
    }
    uint8_t *buf = (uint8_t *)malloc((size_t)len);
    if(buf == NULL) {
        fclose(f);
        return false;
    }
    size_t got = fread(buf, 1u, (size_t)len, f);
    fclose(f);
    if(got != (size_t)len) {
        free(buf);
        return false;
    }
    bool ok = vk_host_vkp_install(host, buf, (uint32_t)len);
    free(buf);
    return ok;
}

void vk_host_vkp_set_input_mode(vk_host_vkp_t *host, vk_component_input_t mode)
{
    if(host == NULL) return;
    host->input_mode = mode;
    if(host->loaded) vk_component_policy_pointer_set_mode(&host->policy, mode);
}

void vk_host_vkp_sync_anim(vk_host_vkp_t *host)
{
    if(host != NULL && host->loaded && host->has_vka) {
        (void)vk_component_animator_sync_state(&host->animator, &host->ctx,
                                               vk_component_policy_state_query, &host->policy,
                                               host->vka.bytes, host->vka.size,
                                               &host->paint, host->now_ms);
    }
}

bool vk_host_vkp_tick(vk_host_vkp_t *host, uint32_t dt_ms)
{
    if(host == NULL || !host->loaded) return false;
    host->now_ms += dt_ms;
    /* Snapshot once. A callback can cancel or replace a pending event.
     * Newly armed zero-delay timers must wait for the next tick. */
    vk_timer_batch_t batch;
    if(host->has_vkb && vk_component_policy_timer_begin(&host->policy, dt_ms, &batch)) {
        uint32_t event;
        while((event = vk_component_policy_timer_take(&host->policy, &batch)) != 0)
            (void)vk_component_behavior_dispatch(&host->behavior, &host->ctx, event, 1, host->now_ms);
    }
    vk_host_vkp_sync_anim(host);
    (void)vk_component_animator_tick(&host->animator, &host->ctx, &host->paint, host->now_ms);
    bool text_active = vk_component_text_edit_tick(&host->text_edits, dt_ms);
    return text_active || vk_component_text_edit_has_focus(&host->text_edits) ||
           vk_component_animator_active(&host->animator) ||
           vk_component_policy_timer_active(&host->policy);
}

static bool keydown(void *self, const vk_backend_event_t *ev)
{
    vk_host_vkp_t *host = self;
    return host->has_vkb && !vk_component_range_active(&host->ranges) &&
           vk_component_behavior_keydown(&host->behavior, &host->ctx, ev->key, ev->mods, host->now_ms);
}

static vk_input_result_t route_event(vk_host_vkp_t *host, const vk_backend_event_t *ev)
{
    if(ev->type == VK_BACKEND_EV_KEY_DOWN && keydown(host, ev)) {
        vk_host_vkp_sync_anim(host);
        return (vk_input_result_t){.handled=true, .activation=VK_GUI_NONE32};
    }
    vk_input_result_t r = vk_input_route(&host->policy, &host->ranges, &host->text_edits, ev);
    if(r.activation != VK_GUI_NONE32 && r.activation != 0 && host->has_vkb)
        (void)vk_component_behavior_dispatch(&host->behavior, &host->ctx, r.activation, 0u, host->now_ms);
    vk_host_vkp_sync_anim(host);
    return r;
}

uint32_t vk_host_vkp_pointer_down(vk_host_vkp_t *host, int32_t x, int32_t y)
{
    if(!host || !host->loaded) return VK_GUI_NONE32;
    (void)route_event(host, &(vk_backend_event_t){.type=VK_BACKEND_EV_DOWN,.x=x,.y=y});
    return 0u;
}

uint32_t vk_host_vkp_pointer_up(vk_host_vkp_t *host, int32_t x, int32_t y)
{
    if(!host || !host->loaded) return VK_GUI_NONE32;
    return route_event(host, &(vk_backend_event_t){.type=VK_BACKEND_EV_UP,.x=x,.y=y}).activation;
}

bool vk_host_vkp_pointer_move(vk_host_vkp_t *host, int32_t x, int32_t y)
{
    return host && host->loaded &&
        route_event(host, &(vk_backend_event_t){.type=VK_BACKEND_EV_MOVE,.x=x,.y=y}).handled;
}

bool vk_host_vkp_pointer_scroll(vk_host_vkp_t *host, int32_t x, int32_t y, int32_t dy)
{
    return host && host->loaded &&
        route_event(host, &(vk_backend_event_t){.type=VK_BACKEND_EV_SCROLL,.x=x,.y=y,.dy=dy}).handled;
}

void vk_host_vkp_pointer_leave(vk_host_vkp_t *host)
{
    if(host && host->loaded)
        (void)route_event(host, &(vk_backend_event_t){.type=VK_BACKEND_EV_CANCEL});
}

uint32_t vk_host_vkp_handle_event(vk_host_vkp_t *host, const vk_backend_event_t *ev, bool *out_quit)
{
    if(out_quit) *out_quit = false;
    if(!host || !host->loaded || !ev) return 0u;
    if(ev->type == VK_BACKEND_EV_QUIT) {
        if(out_quit) *out_quit = true;
        return 0u;
    }
    uint32_t uid = route_event(host, ev).activation;
    return ev->type == VK_BACKEND_EV_UP || uid != VK_GUI_NONE32 ? uid : 0u;
}

static void vk_host_replay_dispatch(void *self, uint32_t uid, int32_t payload)
{
    vk_host_vkp_t *host = self;
    if(host->has_vkb)
        (void)vk_component_behavior_dispatch(&host->behavior, &host->ctx, uid, payload, host->now_ms);
}

static void vk_host_replay_tick(void *self, uint32_t ms) { (void)vk_host_vkp_tick(self, ms); }
static void vk_host_replay_sync(void *self) { vk_host_vkp_sync_anim(self); }

bool vk_host_vkp_replay_events(vk_host_vkp_t *host, const char *events)
{
    if(!host || !host->loaded) return false;
    const vk_host_replay_t replay = { &host->policy, host, vk_host_replay_dispatch,
                                      vk_host_replay_tick, vk_host_replay_sync, &host->ranges, &host->text_edits, keydown };
    (void)vk_host_replay(&replay, events);
    return true;
}

bool vk_host_vkp_render_to(vk_host_vkp_t *host, const vk_draw_target_t *target,
                           uint16_t *backdrop_fb, int32_t backdrop_w, int32_t backdrop_h)
{
    if(host == NULL || !host->loaded || target == NULL || target->ops == NULL)
        return false;

    host->paint.target = target;
    host->paint.blur_unavailable = host->paint.layer_unavailable = false;
    if(backdrop_fb != NULL && backdrop_w > 0 && backdrop_h > 0 && host->blur_scratch != NULL) {
        host->blur_surface.pixels = backdrop_fb;
        host->blur_surface.scratch = host->blur_scratch;
        host->blur_surface.width = backdrop_w;
        host->blur_surface.height = backdrop_h;
        host->blur_surface.stride = backdrop_w;
        host->blur_surface.scratch_pixels = host->blur_scratch_pixels;
        host->effects.backdrop_surface = &host->blur_surface;
    } else {
        host->effects.backdrop_surface = NULL;
    }

    vk_draw_fill(target, 0, 0, host->width, host->height, 0x000000FFu, 255u);
    vk_component_policy_render_full(&host->policy, target,
                                    vk_component_paint_node, vk_component_paint_patch,
                                    vk_component_paint_subtree, &host->paint);
    return !host->paint.blur_unavailable && !host->paint.layer_unavailable;
}

bool vk_host_vkp_repaint_intersects(const vk_host_vkp_t *host, int32_t x, int32_t y, int32_t w, int32_t h)
{
    if(host == NULL || !host->loaded) return false;
    const vk_gui_rect_t rect = { x, y, w, h };
    return vk_gui_repaint_intersects(&host->ctx, &rect);
}

void vk_host_vkp_repaint_clear(vk_host_vkp_t *host)
{
    if(host != NULL && host->loaded) vk_gui_repaint_clear(&host->ctx);
}

void vk_host_vkp_repaint_all(vk_host_vkp_t *host)
{
    if(host != NULL && host->loaded) vk_gui_repaint_all(&host->ctx);
}

int32_t vk_host_vkp_width(const vk_host_vkp_t *host)
{
    return (host != NULL && host->loaded) ? host->width : 0;
}

int32_t vk_host_vkp_height(const vk_host_vkp_t *host)
{
    return (host != NULL && host->loaded) ? host->height : 0;
}

size_t vk_host_vkp_ram_bytes(const vk_host_vkp_t *host)
{
    return (host != NULL && host->loaded) ? host->plan.total_bytes : 0u;
}

uint32_t vk_host_vkp_flash_bytes(const vk_host_vkp_t *host)
{
    return (host != NULL && host->loaded) ? host->blob_size : 0u;
}

bool vk_host_vkp_anim_active(const vk_host_vkp_t *host)
{
    return (host != NULL && host->loaded && vk_component_animator_active(&host->animator));
}
