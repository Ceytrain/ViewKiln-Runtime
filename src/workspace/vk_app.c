#include "viewkiln/asset/vk_wire.h"
#include "viewkiln/interaction/vk_input.h"
#include <string.h>
#include "viewkiln/asset/vk_blob.h"
#include "viewkiln/motion/vk_motion.h"
#include "viewkiln/workspace/vk_app.h"

#if VK_ENABLE_SERIES
static bool mount_series(vk_app_t *app, const vk_component_workspace_slices_t *ws)
{
    app->series = ws->series;
    app->series_count = ws->series_count;
    if(!ws->series_count) return true;
    vk_sample_t *cursor = ws->samples;
    uint32_t count = vk_wire_read_u32(app->vkc.bytes + 8);
    for(uint32_t i = 0; i < count; ++i) {
        vk_ctrl_record_t r;
        if(!vk_controls_blob_get(app->vkc.bytes, app->vkc.size, i, &r)) return false;
        if(r.kind == VK_CTRL_KIND_SERIES) {
            if(i >= ws->series_count) return false;
            app->series[i] = (vk_series_t){cursor, (uint32_t)r.step, 0, 0, (uint32_t)r.max_val};
            cursor += r.step;
            if(r.min_val >= 0) {
                bool found = false;
                for(uint32_t j = 0; j < app->gui.h->node_count; ++j) {
                    const vk_gui_node_t *n = &app->gui.nodes[j];
                    if((n->flags & VK_GUI_NODE_FLAG_DYNAMIC) && n->text == (uint32_t)r.min_val)
                        found = true;
                }
                if(!found) return false;
            }
        } else if(r.kind == VK_CTRL_KIND_SERIES_VIEW) {
            if(app->charts.count >= app->charts.capacity || r.value_slot >= ws->series_count) return false;
            vk_component_chart_t *c = &app->charts.items[app->charts.count++];
            *c = (vk_component_chart_t){
                .node = r.track_node, .min_val = r.min_val, .max_val = r.max_val,
                .mode = r.flags & VK_CHART_MODE_MASK, .line_w = (uint8_t)r.init_val,
                .autoscale = (r.flags & VK_CHART_FLAG_AUTOSCALE) != 0,
                .series = &app->series[r.value_slot]
            };
        }
    }
    return true;
}

vk_series_t *vk_app_series(vk_app_t *app, uint32_t source)
{
    if(!app || !app->mounted) return NULL;
    for(uint32_t i = 0; i < app->series_count; ++i) {
        vk_ctrl_record_t rec;
        if(vk_controls_blob_get(app->vkc.bytes, app->vkc.size, i, &rec) && rec.value_slot == source)
            return &app->series[i];
    }
    return NULL;
}

static bool publish_series(vk_app_t *app, const vk_series_t *s)
{
    for(uint32_t j = 0; j < app->charts.count; ++j) {
        const vk_component_chart_t *c = &app->charts.items[j];
        if(c->series == s) vk_gui_repaint_node(&app->gui, c->node);
    }
    vk_ctrl_record_t rec;
    if(!vk_controls_blob_get(app->vkc.bytes, app->vkc.size, (uint32_t)(s-app->series), &rec)) return false;
    if(rec.min_val < 0) return true;
    int32_t peak;
    if(!vk_series_max(s, &peak)) return vk_app_set_text(app, (uint32_t)rec.min_val, "--");
    char buf[12], *p = buf + sizeof(buf);
    *--p = 0;
    uint32_t v = peak < 0 ? 0u - (uint32_t)peak : (uint32_t)peak;
    do { *--p = (char)('0' + v % 10u); v /= 10u; } while(v);
    if(peak < 0) *--p = '-';
    return vk_app_set_text(app, (uint32_t)rec.min_val, p);
}

bool vk_app_series_push(vk_app_t *app, uint32_t source, uint32_t now, int32_t value)
{
    vk_series_t *s = vk_app_series(app, source);
    return vk_series_push(s, now, value) && publish_series(app, s);
}
#endif

static void vk_app_on_signal_bridge(void *user, uint32_t signal_id, int32_t value)
{
    vk_app_t *app = (vk_app_t *)user;
    if(vk_app_is_live(app) && app->callbacks.on_signal != NULL) {
        app->callbacks.on_signal(app->user, signal_id, value);
    }
}

static void vk_app_on_error_bridge(void *user, vk_gui_err_t err, uint32_t node_or_slot, uint32_t detail)
{
    vk_app_t *app = (vk_app_t *)user;
    if(app != NULL && app->callbacks.on_error != NULL) {
        app->callbacks.on_error(app->user, err, node_or_slot, detail);
    }
}

static void vk_app_on_pointer_bridge(vk_gui_ctx_t *ctx, const vk_component_pointer_event_t *ev, void *user)
{
    vk_app_t *app = (vk_app_t *)user;
    if(!vk_app_is_live(app) || ev == NULL || app->callbacks.on_pointer == NULL) return;
    uint32_t uid = 0u;
    if(ctx != NULL && ev->target != VK_GUI_NONE32) {
        const vk_gui_node_t *node = vk_gui_node_get(ctx, ev->target);
        if(node != NULL) uid = node->user_id;
    }
    app->callbacks.on_pointer(app->user, ev->kind, uid, ev->x, ev->y);
}

static void vk_app_sync_vka(vk_app_t *app)
{
    if(app != NULL && app->mounted && app->has_vka) {
        (void)vk_component_animator_sync_state(&app->animator, &app->gui,
                                               vk_component_policy_state_query, &app->policy,
                                               app->vka.bytes, app->vka.size,
                                               &app->paint, app->now_ms);
    }
}

static void vk_app_on_range_change_bridge(void *user, uint32_t uid, int32_t value)
{
    vk_app_t *app = (vk_app_t *)user;
    if(!vk_app_is_live(app)) return;
    if(VK_ENABLE_VM && app->has_vkb && uid != 0u) {
        (void)vk_component_behavior_dispatch(&app->behavior, &app->gui,
                                             VK_EVENT_CHANGE(uid), value, app->now_ms);
    }
    if(app->callbacks.on_value_change != NULL) {
        app->callbacks.on_value_change(app->user, uid, value);
    }
    vk_app_sync_vka(app);
}

static bool vk_app_prepare(const uint8_t *blob, uint32_t blob_size,
                           const vk_component_workspace_config_t *cfg,
                           bool *out_is_bundle,
                           vk_component_bundle_entry_t *out_uib,
                           vk_component_bundle_entry_t *out_vkb, bool *out_has_vkb,
                           vk_component_bundle_entry_t *out_vka, bool *out_has_vka,
                           vk_component_bundle_entry_t *out_vkc, bool *out_has_vkc,
                           vk_component_workspace_plan_t *out_plan)
{
    if(blob == NULL || blob_size < 4u) return false;
    *out_is_bundle = memcmp(blob, "VKP1", 4) == 0;
    if(*out_is_bundle) {
        if(!vk_component_bundle_app(blob,blob_size,out_uib,out_vkb,out_vka,out_vkc)) return false;
    } else {
        *out_uib = (vk_component_bundle_entry_t){.bytes=blob, .size=blob_size};
        *out_vkb = *out_vka = *out_vkc = (vk_component_bundle_entry_t){0};
    }
    *out_has_vkb = out_vkb->bytes != NULL;
    *out_has_vka = out_vka->bytes != NULL;
    *out_has_vkc = out_vkc->bytes != NULL;
    if(!VK_ENABLE_VM && *out_has_vkb) return false;
#if defined(VK_FIXED_WORKSPACE) && VK_FIXED_WORKSPACE
    /* Immutable firmware only. Reject other bundles before touching a live arena. */
    if(!*out_is_bundle || blob_size != UI_PACKAGE_BYTES ||
       vk_wire_read_u32(blob + 16) != UI_WORKSPACE_CRC ||
       vk_component_state_audit(out_uib->bytes,out_uib->size) != VK_GUI_OK) return false;
    *out_plan = (vk_component_workspace_plan_t)UI_WORKSPACE_INIT;
    const vk_gui_blob_header_t *header = (const vk_gui_blob_header_t *)out_uib->bytes;
    return out_plan->state_capacity == header->node_count &&
           vk_component_workspace_finish(out_plan,cfg);
#else
    return vk_component_workspace_measure_ex(out_uib->bytes,out_uib->size,
        out_vkb->bytes,out_vkb->size,out_vka->bytes,out_vka->size,
        out_vkc->bytes,out_vkc->size,cfg,out_plan);
#endif
}

static void vk_app_on_text_change_bridge(void *user, uint32_t uid,
                                         const char *utf8, uint32_t len, bool submitted)
{
    vk_app_t *app = (vk_app_t *)user;
    if(!vk_app_is_live(app)) return;
    if(VK_ENABLE_VM && app->has_vkb && uid != 0u) {
        uint32_t ev_id = submitted ? VK_EVENT_SUBMIT(uid) : VK_EVENT_CHANGE(uid);
        (void)vk_component_behavior_dispatch(&app->behavior, &app->gui,
                                             ev_id, (int32_t)vk_component_text_event_length(&app->text_edits, uid, len), app->now_ms);
    }
    if(app->callbacks.on_text_change != NULL) {
        app->callbacks.on_text_change(app->user, uid, utf8, len, submitted);
    }
}

bool vk_app_activate(vk_app_t *app)
{
    if(!app || app->phase != VK_APP_PREPARED) return false;
#if VK_ENABLE_ASYNC && VK_ENABLE_VM
    if(app->has_vkb && !vk_component_behavior_activate(&app->behavior)) return false;
#endif
    app->phase = VK_APP_LIVE;
    if(VK_ENABLE_VM && app->has_vkb)
        (void)vk_component_behavior_commit(&app->behavior, &app->gui, app->now_ms);
    return true;
}

void vk_app_retire(vk_app_t *app)
{
    if(!app || !app->mounted || app->phase == VK_APP_RETIRED) return;
    app->phase = VK_APP_RETIRED;
#if VK_ENABLE_ASYNC && VK_ENABLE_VM
    if(app->has_vkb) vk_component_behavior_retire(&app->behavior);
#endif
    /* Cancellation callbacks can complete synchronously during unbind. */
    vk_component_policy_storage_t *storage = &app->policy.storage;
    if(storage->timers)
        memset(storage->timers, 0, storage->timer_capacity * sizeof(*storage->timers));
}

static void vk_app_teardown_mounted(vk_app_t *app)
{
    if(app == NULL || !app->mounted) return;
    vk_app_retire(app);
    vk_component_text_edit_deinit(&app->text_edits);
    vk_component_chart_pool_deinit(&app->charts);
    vk_component_range_deinit(&app->ranges);
    if(VK_ENABLE_VM && app->has_vkb) {
        vk_component_behavior_unmount(&app->behavior);
    }
    vk_component_policy_deinit(&app->policy);
    app->mounted = false;
    app->phase = VK_APP_EMPTY;
    app->has_vkb = false;
    app->has_vka = false;
    app->has_vkc = false;
    app->is_bundle = false;
    app->touch_down = false;
}

/* Slices are aligned to 8 and each rectangle occupies a multiple of 8.
 * Keep the first slot, so the alignment of following slices never changes.
 * Other reserves are already included. Never apply the config twice. */
static bool vk_app_fit_dirty(vk_component_workspace_plan_t *plan,
                             const vk_component_workspace_config_t *cfg, size_t available)
{
    if(plan->total_bytes <= available) return true;
    if((cfg && cfg->repaint_capacity != VK_REPAINT_AUTO) || plan->repaint_capacity <= 1u)
        return false;
    size_t remove = 1u + (plan->total_bytes - available - 1u) / sizeof(vk_gui_rect_t);
    if(remove >= plan->repaint_capacity) return false;
    plan->repaint_capacity -= (uint32_t)remove;
    return vk_component_workspace_finish(plan, NULL) && plan->total_bytes <= available;
}

static bool vk_app_install(vk_app_t *app, const uint8_t *blob, uint32_t blob_size, uint16_t width, uint16_t height)
{
    bool is_bundle = false, has_vkb = false, has_vka = false, has_vkc = false;
    vk_component_bundle_entry_t uib, vkb, vka, vkc;
    vk_component_workspace_plan_t plan;

    if(!vk_app_prepare(blob, blob_size, app->workspace_config, &is_bundle, &uib,
                       &vkb, &has_vkb, &vka, &has_vka, &vkc, &has_vkc, &plan)) {
        return false;
    }
    size_t padding = (size_t)(-(uintptr_t)app->arena & 7u);
    if(app->arena == NULL || padding > app->arena_size ||
       !vk_app_fit_dirty(&plan, app->workspace_config, app->arena_size - padding) ||
       vk_gui_session_state(&app->gui) == VK_GUI_STATE_TRANSITIONING) return false;

    uint32_t root_node = 0u;
    if(VK_ENABLE_VM && has_vkb) {
        vk_gui_ctx_t candidate = {0};
        if(vk_gui_session_init(&candidate, uib.bytes, uib.size) != VK_GUI_OK) return false;
        if(vkb.root_uid != 0u) root_node = vk_gui_node_by_uid(&candidate, vkb.root_uid);
        vk_component_policy_effects_t adapter = { .policy = &app->policy, .numeric = &app->ranges };
        vk_behavior_effect_host_t host = vk_component_policy_effect_host(&adapter);
#if VK_ENABLE_ASYNC
        host.async_port = app->callbacks.async_port;
#endif
        bool valid = vk_component_behavior_check_bindings(&candidate, root_node, vkb.bytes, vkb.size, &host);
        vk_gui_session_unload(&candidate);
        if(!valid) return false;
    }

    vk_component_workspace_slices_t slices;
    if(!vk_component_workspace_layout(app->arena, app->arena_size, &plan, &slices)) return false;
    slices.policy.layout.width=width;
    slices.policy.layout.height=height;
    if(!vk_gui_layout_fits((const vk_gui_blob_header_t *)uib.bytes,&slices.policy.layout)) return false;
    vk_app_retire(app);
    vk_component_text_edit_deinit(&app->text_edits);
    vk_component_chart_pool_deinit(&app->charts);
    vk_component_range_deinit(&app->ranges);
    if(VK_ENABLE_VM && app->has_vkb) vk_component_behavior_unmount(&app->behavior);
    if(app->callbacks.on_error != NULL)
        vk_gui_set_error_handler(&app->gui, vk_app_on_error_bridge, app);

    vk_gui_err_t error = app->mounted
        ? vk_component_policy_reload(&app->policy, &slices.policy, uib.bytes, uib.size)
        : vk_component_policy_init(&app->policy, &app->gui, &slices.policy, uib.bytes, uib.size);
    if(error != VK_GUI_OK) {
        vk_app_teardown_mounted(app);
        return false;
    }
    if(app->resource_provider.resolve != NULL) {
        vk_gui_set_resource_provider(&app->gui, &app->resource_provider);
    }

    app->plan = plan;
    app->uib = uib;
    app->vkb = vkb;
    app->vka = vka;
    app->vkc = vkc;
    app->is_bundle = is_bundle;
    app->has_vkb = false;
    app->has_vka = has_vka;
    app->has_vkc = has_vkc;
    app->now_ms = 0u;
    app->last_tick_ms = 0u;
    app->tick_started = false;
    app->touch_down = false;
    app->mounted = true;
    app->phase = VK_APP_PREPARED;

    vk_component_policy_pointer_set_mode(&app->policy, app->input_mode);
    if(app->callbacks.on_pointer != NULL) {
        vk_component_policy_pointer_set_handler(&app->policy, vk_app_on_pointer_bridge, app);
    }

    memset(&app->paint, 0, sizeof(app->paint));
    app->paint.entries = slices.paint_entries;
    app->paint.capacity = slices.paint_capacity;
    app->paint.effects = app->effects;
    app->paint.target = app->target;
    app->policy.repaint_effects = vk_component_repaint_subtree_effects;
    app->policy.repaint_user = &app->paint;

    vk_component_animator_init(&app->animator,
                               slices.anim_tracks, slices.anim_track_capacity,
                               slices.anim_bindings, slices.anim_binding_capacity);

    vk_component_range_init(&app->ranges, &app->policy,
                            slices.ranges, slices.range_capacity,
                            vk_app_on_range_change_bridge, app);
    vk_component_text_edit_init(&app->text_edits, &app->policy,
                                slices.text_edits, slices.text_edit_capacity,
                                vk_app_on_text_change_bridge, app);
    if(!vk_component_chart_pool_init(&app->charts, &app->gui,
                                     slices.charts, slices.chart_capacity,
                                     slices.chart_samples, slices.chart_sample_capacity,
                                     has_vkc ? vkc.bytes : NULL, has_vkc ? vkc.size : 0u)) {
        vk_app_teardown_mounted(app);
        return false;
    }
#if VK_ENABLE_SERIES
    if(!mount_series(app, &slices)) {
        vk_app_teardown_mounted(app);
        return false;
    }
#endif
    if(has_vkc) {
        if(!vk_component_policy_load_values(&app->policy, vkc.bytes, vkc.size) ||
           !vk_component_range_load(&app->ranges, vkc.bytes, vkc.size) ||
           !vk_component_text_edit_load(&app->text_edits, vkc.bytes, vkc.size)) {
            vk_app_teardown_mounted(app);
            return false;
        }
    }

    if(VK_ENABLE_VM && has_vkb) {
        app->effect_adapter.policy = &app->policy;
        app->effect_adapter.text_edits = &app->text_edits;
        app->effect_adapter.numeric = &app->ranges;
        app->effect_adapter.on_signal = vk_app_on_signal_bridge;
        app->effect_adapter.signal_user = app;

        vk_component_behavior_storage_t bs = {
            .states = slices.behavior_states,
            .state_capacity = slices.behavior_state_capacity,
            .nodes = slices.behavior_nodes,
            .node_capacity = slices.behavior_node_capacity,
            .tracks = NULL,
            .track_capacity = 0u,
            .paint = &app->paint,
            .effect_host = vk_component_policy_effect_host(&app->effect_adapter),
            .animator = &app->animator,
        };
#if VK_ENABLE_ASYNC
        bs.effect_host.async_port = app->callbacks.async_port;
#endif
        if(root_node == VK_GUI_NONE32 ||
           !vk_component_behavior_mount(&app->behavior, &app->gui, root_node,
                                        vkb.bytes, vkb.size, &bs)) {
            vk_app_teardown_mounted(app);
            return false;
        }
        app->has_vkb = true;
    }

    vk_app_sync_vka(app);
    vk_gui_repaint_all(&app->gui);
    return true;
}

size_t vk_app_measure_ram(const uint8_t *blob, uint32_t blob_size)
{
    return vk_app_measure_ram_ex(blob,blob_size,NULL);
}

static size_t vk_app_measure(const uint8_t *blob, uint32_t blob_size, bool minimum,
                             const vk_component_workspace_config_t *cfg)
{
    bool is_bundle = false, has_vkb = false, has_vka = false, has_vkc = false;
    vk_component_bundle_entry_t uib, vkb, vka, vkc;
    vk_component_workspace_plan_t plan;
    if(!vk_app_prepare(blob, blob_size, cfg, &is_bundle, &uib,
                       &vkb, &has_vkb, &vka, &has_vka, &vkc, &has_vkc, &plan)) {
        return 0u;
    }
    if(minimum && (!cfg || cfg->repaint_capacity == VK_REPAINT_AUTO) && plan.repaint_capacity > 1u)
        return plan.total_bytes - (plan.repaint_capacity - 1u) * sizeof(vk_gui_rect_t);
    return plan.total_bytes;
}

size_t vk_app_measure_ram_ex(const uint8_t *blob, uint32_t blob_size,
                             const vk_component_workspace_config_t *cfg)
{
    return vk_app_measure(blob, blob_size, false, cfg);
}

size_t vk_app_measure_ram_min(const uint8_t *blob, uint32_t blob_size,
                              const vk_component_workspace_config_t *cfg)
{
    return vk_app_measure(blob, blob_size, true, cfg);
}

bool vk_app_mount(vk_app_t *app, void *arena, size_t arena_size,
                  const uint8_t *blob, uint32_t blob_size,
                  const vk_draw_target_t *target,
                  const vk_app_callbacks_t *callbacks, void *user)
{
    return vk_app_mount_ex(app,arena,arena_size,blob,blob_size,target,callbacks,user,NULL);
}

bool vk_app_mount_ex(vk_app_t *app, void *arena, size_t arena_size,
                  const uint8_t *blob, uint32_t blob_size,
                  const vk_draw_target_t *target,
                  const vk_app_callbacks_t *callbacks, void *user,
                  const vk_component_workspace_config_t *cfg)
{
    return vk_app_mount_viewport(app,arena,arena_size,blob,blob_size,target,callbacks,user,cfg,0,0);
}

bool vk_app_mount_viewport(vk_app_t *app, void *arena, size_t arena_size,
                  const uint8_t *blob, uint32_t blob_size,
                  const vk_draw_target_t *target,
                  const vk_app_callbacks_t *callbacks, void *user,
                  const vk_component_workspace_config_t *cfg,
                  uint16_t width, uint16_t height)
{
    return vk_app_prepare_viewport(app, arena, arena_size, blob, blob_size, target,
                                   callbacks, user, cfg, width, height) && vk_app_activate(app);
}

bool vk_app_prepare_viewport(vk_app_t *app, void *arena, size_t arena_size,
                  const uint8_t *blob, uint32_t blob_size,
                  const vk_draw_target_t *target,
                  const vk_app_callbacks_t *callbacks, void *user,
                  const vk_component_workspace_config_t *cfg,
                  uint16_t width, uint16_t height)
{
    if(app == NULL || arena == NULL || arena_size == 0u || blob == NULL) return false;
    memset(app, 0, sizeof(*app));
    app->workspace_config = cfg;
    app->arena = arena;
    app->arena_size = arena_size;
    app->target = target;
    app->user = user;
    app->input_mode = VK_COMPONENT_INPUT_MOUSE;
    if(callbacks != NULL) {
        app->callbacks = *callbacks;
    }
    return vk_app_install(app, blob, blob_size, width, height);
}

bool vk_app_reload(vk_app_t *app, const uint8_t *blob, uint32_t blob_size)
{
    if(!vk_app_is_live(app) || !app->arena || !blob) return false;
    return vk_app_install(app, blob, blob_size, app->gui.storage.layout.width,
                          app->gui.storage.layout.height) && vk_app_activate(app);
}

void vk_app_deinit(vk_app_t *app)
{
    if(app == NULL) return;
    vk_app_teardown_mounted(app);
    memset(app, 0, sizeof(*app));
}

void vk_app_set_target(vk_app_t *app, const vk_draw_target_t *target)
{
    if(app == NULL) return;
    app->target = target;
    app->paint.target = target;
}

void vk_app_set_effects(vk_app_t *app, const vk_backend_effects_t *effects)
{
    if(app == NULL) return;
    app->effects = effects;
    app->paint.effects = effects;
}

void vk_app_set_input_mode(vk_app_t *app, vk_component_input_t mode)
{
    if(app == NULL) return;
    if(app->mounted && app->touch_down && mode != app->input_mode)
        vk_app_pointer(app, VK_BACKEND_EV_CANCEL, 0, 0, 0, app->now_ms);
    app->input_mode = mode;
    if(app->mounted) {
        vk_component_policy_pointer_set_mode(&app->policy, mode);
    }
}

/* Activation has no host timestamp. Anchor startup timers on the first
 * timed entry, without charging them for the board's prior uptime. */
static void app_clock_start(vk_app_t *app, uint32_t now)
{
    if(VK_ENABLE_VM && !app->tick_started && app->has_vkb &&
       vk_component_behavior_has_commit(&app->behavior)) {
        app->last_tick_ms = app->now_ms = now;
        app->tick_started = true;
    }
}

/* Inputs can create timers between display ticks. Age only registrations
 * that already exist, without running a callback inside input routing. */
static void app_input_time(vk_app_t *app, uint32_t now)
{
    app_clock_start(app, now);
    if(app->policy.storage.timer_capacity && app->now_ms != now)
        (void)vk_component_policy_timer_begin(&app->policy, now - app->now_ms, NULL);
    app->now_ms = now;
}

static void vk_app_handle_activation(vk_app_t *app, uint32_t uid, uint32_t now_ms)
{
    if(uid == VK_GUI_NONE32 || uid == 0u) return;
    if(!vk_component_policy_timer_active(&app->policy) &&
       !vk_component_policy_scroll_active(&app->policy)) {
        app->last_tick_ms = now_ms;
        app->tick_started = true;
    }
    app_input_time(app, now_ms);
    if(VK_ENABLE_VM && app->has_vkb) {
        (void)vk_component_behavior_dispatch(&app->behavior, &app->gui, uid, 0, now_ms);
    }
    if(app->callbacks.on_click != NULL) {
        app->callbacks.on_click(app->user, uid);
    }
    vk_app_sync_vka(app);
}

static void deliver_pointer(vk_app_t *app, vk_backend_event_type_t type,
                    int32_t x, int32_t y, int32_t dy, uint32_t now_ms)
{
    if(!vk_app_is_live(app)) return;
    app_input_time(app, now_ms);
    if(type == VK_BACKEND_EV_DOWN) {
        if(!vk_component_policy_timer_active(&app->policy) && !vk_component_policy_scroll_active(&app->policy)) {
            app->last_tick_ms = now_ms;
            app->tick_started = true;
        }
        app->touch_down = true;
    } else if(type == VK_BACKEND_EV_UP || type == VK_BACKEND_EV_CANCEL) app->touch_down = false;
    vk_backend_event_t event = {.type = type, .x = x, .y = y, .dy = dy};
    vk_input_result_t r = vk_input_route(&app->policy, &app->ranges, &app->text_edits, &event);
    if(type == VK_BACKEND_EV_UP && !r.captured) {
        uint32_t uid = r.activation;
        vk_app_handle_activation(app, uid, now_ms);
        uint32_t dbl_uid = VK_GUI_NONE32;
        if(vk_component_policy_pointer_take_dblclick(&app->policy, &dbl_uid) &&
           dbl_uid != VK_GUI_NONE32 && dbl_uid != 0u && VK_ENABLE_VM && app->has_vkb) {
            (void)vk_component_behavior_dispatch(&app->behavior, &app->gui,
                                                 VK_EVENT_DBLCLICK(dbl_uid), 1, now_ms);
        }
        uint32_t swipe_uid = VK_GUI_NONE32;
        uint8_t swipe_dir = 0u;
        if(vk_component_policy_pointer_take_swipe(&app->policy, &swipe_uid, &swipe_dir) &&
           swipe_uid != VK_GUI_NONE32 && swipe_uid != 0u && VK_ENABLE_VM && app->has_vkb) {
            (void)vk_component_behavior_dispatch(&app->behavior, &app->gui,
                                                 VK_EVENT_SWIPE(swipe_uid),
                                                 (int32_t)swipe_dir, now_ms);
        }
    }
    vk_app_sync_vka(app);
}

bool vk_app_input(vk_app_t *app, uint32_t source, const vk_backend_event_t *e, uint32_t now)
{
    if(!vk_app_is_live(app) || !e) return false;
    switch(source) {
        case VK_INPUT_TOUCH:
        case VK_INPUT_MOUSE: {
            vk_component_input_t mode = source == VK_INPUT_TOUCH ? VK_COMPONENT_INPUT_TOUCH : VK_COMPONENT_INPUT_MOUSE;
            if(app->touch_down && app->input_mode != mode) return false;
            switch(e->type) {
                case VK_BACKEND_EV_DOWN:
                    if(app->touch_down) return false;
                    break;
                case VK_BACKEND_EV_UP:
                case VK_BACKEND_EV_CANCEL:
                    if(!app->touch_down) return false;
                    break;
                case VK_BACKEND_EV_MOVE:
                    if(!app->touch_down && source == VK_INPUT_TOUCH) return false;
                    break;
                case VK_BACKEND_EV_SCROLL:
                    if(source != VK_INPUT_MOUSE || app->touch_down) return false;
                    break;
                default: return false;
            }
            if(app->input_mode != mode) vk_app_set_input_mode(app, mode);
            deliver_pointer(app, e->type, e->x, e->y, e->dy, now);
            return true;
        }
        case VK_INPUT_KEYBOARD:
            if(e->type != VK_BACKEND_EV_KEY_DOWN && e->type != VK_BACKEND_EV_KEY_UP) return false;
            break;
        case VK_INPUT_ENCODER:
            if(e->type != VK_BACKEND_EV_ENCODER || !e->dy) return false;
            break;
        case VK_INPUT_TEXT:
            return e->type == VK_BACKEND_EV_TEXT_INPUT && vk_app_text_input(app, e->codepoint, now);
        default: return false;
    }
    if(vk_component_range_active(&app->ranges)) return false;
    (void)vk_app_key(app, e, now);
    return true;
}

void vk_app_touch(vk_app_t *app, bool pressed, int32_t x, int32_t y, uint32_t now)
{
    if(!vk_app_is_live(app)) return;
    if(!pressed && !app->touch_down) { app_input_time(app, now); return; }
    if(app->touch_down && app->input_mode != VK_COMPONENT_INPUT_TOUCH) return;
    vk_backend_event_t event = {.x = x, .y = y, .type = !pressed ? VK_BACKEND_EV_UP :
        (app->touch_down ? VK_BACKEND_EV_MOVE : VK_BACKEND_EV_DOWN)};
    (void)vk_app_input(app, VK_INPUT_TOUCH, &event, now);
}

void vk_app_pointer(vk_app_t *app, vk_backend_event_type_t type,
                    int32_t x, int32_t y, int32_t dy, uint32_t now)
{
    if(!app) return;
    vk_backend_event_t event = {.type = type, .x = x, .y = y, .dy = dy};
    uint32_t source = app->input_mode == VK_COMPONENT_INPUT_TOUCH && type != VK_BACKEND_EV_SCROLL
        ? VK_INPUT_TOUCH : VK_INPUT_MOUSE;
    (void)vk_app_input(app, source, &event, now);
}

uint32_t vk_app_key(vk_app_t *app, const vk_backend_event_t *ev, uint32_t now_ms)
{
    if(!vk_app_is_live(app) || ev == NULL || vk_component_range_active(&app->ranges)) return 0u;
    app_input_time(app, now_ms);
    if(VK_ENABLE_VM && app->has_vkb && ev->type == VK_BACKEND_EV_KEY_DOWN &&
       vk_component_behavior_keydown(&app->behavior, &app->gui, ev->key, ev->mods, now_ms)) {
        vk_app_sync_vka(app);
        return 0u;
    }
    uint32_t uid = vk_input_route(&app->policy, &app->ranges, &app->text_edits, ev).activation;
    if(uid != VK_GUI_NONE32 && uid != 0u) {
        vk_app_handle_activation(app, uid, now_ms);
        return uid;
    }
    vk_app_sync_vka(app);
    return 0u;
}

bool vk_app_text_paste(vk_app_t *app, const char *utf8, uint32_t now_ms)
{
    if(!vk_app_is_live(app)) return false;
    app_input_time(app, now_ms);
    bool changed = vk_component_text_edit_paste(&app->text_edits,utf8);
    if(changed) vk_app_sync_vka(app);
    return changed;
}

bool vk_app_text_input(vk_app_t *app, uint32_t codepoint, uint32_t now_ms)
{
    if(!vk_app_is_live(app)) return false;
    app_input_time(app, now_ms);
    vk_backend_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = VK_BACKEND_EV_TEXT_INPUT;
    ev.codepoint = codepoint;
    bool handled = vk_input_route(&app->policy, &app->ranges, &app->text_edits, &ev).handled;
    if(handled) vk_app_sync_vka(app);
    return handled;
}

bool vk_app_dispatch(vk_app_t *app, uint32_t event_id, int32_t payload, uint32_t now_ms)
{
    if(!VK_ENABLE_VM || !vk_app_is_live(app) || !app->has_vkb) return false;
    app_input_time(app, now_ms);
    bool ok = vk_component_behavior_dispatch(&app->behavior, &app->gui, event_id, payload, now_ms);
    vk_app_sync_vka(app);
    return ok;
}

static bool app_advance(vk_app_t *app, uint32_t now_ms)
{
    if(!vk_app_is_live(app)) return false;
#if VK_ENABLE_SERIES
    for(uint32_t i = 0; i < app->series_count; ++i)
        if(vk_series_expire(&app->series[i], now_ms)) (void)publish_series(app, &app->series[i]);
#endif
    app_clock_start(app, now_ms);
    uint32_t prev_ms = app->tick_started ? app->last_tick_ms : app->now_ms;
    uint32_t raw_dt_ms = now_ms - prev_ms;
    uint32_t timer_dt = now_ms - app->now_ms;
    uint32_t dt_ms = raw_dt_ms > 100u ? 16u : raw_dt_ms;
    app->now_ms = now_ms;
    app->last_tick_ms = now_ms;
    app->tick_started = true;
    vk_timer_batch_t batch;
    if(app->policy.storage.timer_capacity &&
       vk_component_policy_timer_begin(&app->policy, timer_dt, &batch)) {
        uint32_t event;
        while((event = vk_component_policy_timer_take(&app->policy, &batch)) != 0) {
            if(VK_ENABLE_VM && app->has_vkb)
                (void)vk_component_behavior_dispatch(&app->behavior, &app->gui, event, 1, now_ms);
        }
    }
#if VK_ENABLE_ASYNC && VK_ENABLE_VM
    if(app->has_vkb) vk_component_behavior_pump(&app->behavior, &app->gui, now_ms);
#endif
    uint32_t clamped_raw = raw_dt_ms > 5000u ? 5000u : raw_dt_ms;
    uint32_t lp_uid = vk_component_policy_pointer_tick(&app->policy, clamped_raw);
    if(lp_uid != VK_GUI_NONE32 && lp_uid != 0u && VK_ENABLE_VM && app->has_vkb) {
        (void)vk_component_behavior_dispatch(&app->behavior, &app->gui,
                                             VK_EVENT_LONG_PRESS(lp_uid), 1, now_ms);
    }
    vk_app_sync_vka(app);
    bool scroll_moved = vk_component_policy_scroll_tick(&app->policy, dt_ms);
    bool text_active = vk_component_text_edit_tick(&app->text_edits, dt_ms);
    (void)vk_component_animator_tick(&app->animator, &app->gui, &app->paint, now_ms);
    return vk_component_animator_active(&app->animator) ||
           vk_component_policy_scroll_active(&app->policy) || scroll_moved || text_active ||
           (app->policy.input_down && !app->policy.dragging && !app->policy.long_press_fired);
}

bool vk_app_tick(vk_app_t *app, uint32_t now_ms)
{
    return app_advance(app, now_ms) ||
           (vk_app_is_live(app) && vk_component_policy_timer_active(&app->policy));
}

vk_app_step_t vk_app_step(vk_app_t *app, uint32_t now, vk_app_update_fn update, void *user)
{
    vk_app_step_t step = {0};
    if(!app || !app->mounted || app->phase == VK_APP_RETIRED) return step;
    if(vk_app_is_live(app)) {
        step.active = app_advance(app, now);
        if(update) update(app, now, user);
    }
    step.dirty = vk_app_repaint_is_full(app) || vk_app_repaint_count(app) != 0;
    return step;
}

bool vk_app_render(vk_app_t *app)
{
    if(app == NULL) return false;
    return vk_app_render_to(app, app->target);
}

static uint8_t vk_app_paint_node_cb(const vk_gui_ctx_t *ctx, uint32_t node,
                                    const vk_gui_node_geometry_t *geometry,
                                    const vk_gui_visual_t *visual, void *user)
{
    vk_app_t *app = (vk_app_t *)user;
    uint8_t handled = vk_component_paint_node(ctx, node, geometry, visual, &app->paint);
    if(app->charts.count > 0u) {
        handled |= vk_component_chart_paint_node(&app->charts, node, geometry, visual, app->paint.target);
    }
    return handled;
}

static bool vk_app_paint_patch_cb(const vk_gui_ctx_t *ctx, uint32_t node,
                                  vk_gui_node_patch_t *patch, void *user)
{
    vk_app_t *app = (vk_app_t *)user;
    return vk_component_paint_patch(ctx, node, patch, &app->paint);
}

static bool vk_app_paint_subtree_cb(const vk_gui_ctx_t *ctx, uint32_t node,
                                    const vk_gui_node_geometry_t *geometry,
                                    const vk_gui_render_options_t *options, void *user)
{
    vk_app_t *app = (vk_app_t *)user;
    return vk_component_paint_subtree(ctx, node, geometry, options, &app->paint);
}

bool vk_app_render_to(vk_app_t *app, const vk_draw_target_t *target)
{
    if(app == NULL || !app->mounted || target == NULL || target->ops == NULL) return false;
    app->paint.layer_unavailable = false;
    app->paint.blur_unavailable = false;
    app->paint.target = target;
    app->paint.effects = app->effects;
    vk_app_sync_vka(app);
    vk_component_policy_render_full(&app->policy, target,
                                    vk_app_paint_node_cb, vk_app_paint_patch_cb,
                                    vk_app_paint_subtree_cb, app);
    return !app->paint.layer_unavailable && !app->paint.blur_unavailable;
}

bool vk_app_render_region(vk_app_t *app, const vk_draw_target_t *target,
                          int32_t x, int32_t y, int32_t w, int32_t h)
{
    if(app == NULL || !app->mounted || target == NULL || target->ops == NULL) return false;
    if(w <= 0 || h <= 0) return true;
    app->paint.layer_unavailable = false;
    app->paint.blur_unavailable = false;
    app->paint.target = target;
    app->paint.effects = app->effects;
    const vk_gui_rect_t clip = { x, y, w, h };
    vk_component_policy_render_region(&app->policy, target, &clip,
                                      vk_app_paint_node_cb, vk_app_paint_patch_cb,
                                      vk_app_paint_subtree_cb, app);
    return !app->paint.layer_unavailable && !app->paint.blur_unavailable;
}

bool vk_app_repaint_is_full(const vk_app_t *app)
{
    /* With no rect buffer, damage sets repaint_full. Clearing it must
     * still let an idle application sleep between changes. */
    return app && app->mounted && app->gui.repaint_full;
}

uint32_t vk_app_repaint_count(const vk_app_t *app)
{
    return (app != NULL && app->mounted) ? vk_gui_repaint_count(&app->gui) : 0u;
}

bool vk_app_repaint_get(const vk_app_t *app, uint32_t index, vk_gui_rect_t *out_rect)
{
    if(app == NULL || !app->mounted || out_rect == NULL) return false;
    return vk_gui_repaint_get(&app->gui, index, out_rect);
}

bool vk_app_repaint_intersects(const vk_app_t *app, int32_t x, int32_t y, int32_t w, int32_t h)
{
    if(app == NULL || !app->mounted) return false;
    const vk_gui_rect_t r = { x, y, w, h };
    return vk_gui_repaint_intersects(&app->gui, &r);
}

void vk_app_repaint_clear(vk_app_t *app)
{
    if(app != NULL && app->mounted) vk_gui_repaint_clear(&app->gui);
}

bool vk_app_set_value(vk_app_t *app, uint32_t slot, int32_t value)
{
    if(app == NULL || !app->mounted) return false;
    return vk_component_policy_set_value(&app->policy, slot, value);
}

static const vk_gui_node_t *vk_app_find_dynamic_text_node(const vk_gui_ctx_t *gui, uint32_t uid)
{
    uint32_t idx = vk_gui_node_by_uid(gui, uid);
    const vk_gui_node_t *n = vk_gui_node_get(gui, idx);
    if(n == NULL) return NULL;
    if((n->flags & VK_GUI_NODE_FLAG_DYNAMIC) != 0u) return n;
    uint32_t ch = vk_gui_node_first_child(gui, idx);
    while(ch != VK_GUI_NONE32) {
        const vk_gui_node_t *cn = vk_gui_node_get(gui, ch);
        if(cn != NULL && (cn->flags & VK_GUI_NODE_FLAG_DYNAMIC) != 0u) return cn;
        ch = vk_gui_node_next_sibling(gui, ch);
    }
    return NULL;
}

bool vk_app_set_value_by_name(vk_app_t *app, const char *name, int32_t value)
{
    if(app == NULL || !app->mounted || name == NULL || name[0] == '\0') return false;
    const vk_gui_node_t *n = vk_app_find_dynamic_text_node(&app->gui, vk_app_hash_name(name));
    if(n == NULL) return false;
    return vk_component_policy_set_value(&app->policy, n->text, value);
}

bool vk_app_set_range(vk_app_t *app, uint32_t uid, int32_t value)
{
    if(app == NULL || !app->mounted) return false;
    bool ok = vk_component_range_set(&app->ranges, uid, value);
    vk_app_sync_vka(app);
    return ok;
}

bool vk_app_get_range(const vk_app_t *app, uint32_t uid, int32_t *out_value)
{
    if(app == NULL || !app->mounted) return false;
    return vk_component_range_get(&app->ranges, uid, out_value);
}

bool vk_app_set_text(vk_app_t *app, uint32_t slot, const char *utf8)
{
    if(app == NULL || !app->mounted || utf8 == NULL) return false;
    return vk_gui_set_text(&app->gui, slot, utf8) == 0u;
}

bool vk_app_text_slot(const vk_app_t *app, uint32_t uid, uint32_t *slot)
{
    if(!app || !app->mounted || !slot) return false;
    const vk_gui_node_t *n = vk_app_find_dynamic_text_node(&app->gui, uid);
    if(!n) return false;
    *slot = n->text;
    return true;
}

bool vk_app_set_text_by_name(vk_app_t *app, const char *name, const char *utf8)
{
    if(app == NULL || !app->mounted || name == NULL || name[0] == '\0' || utf8 == NULL) return false;
    const vk_gui_node_t *n = vk_app_find_dynamic_text_node(&app->gui, vk_app_hash_name(name));
    if(n == NULL) return false;
    return vk_gui_set_text(&app->gui, n->text, utf8) == 0u;
}

bool vk_app_set_text_ellipsis(vk_app_t *app, uint32_t slot, const char *utf8, int32_t max_width)
{
    if(app == NULL || !app->mounted || utf8 == NULL) return false;
    return vk_gui_set_text_ellipsis(&app->gui, slot, utf8, max_width) == 0u;
}

bool vk_app_set_text_multiline(vk_app_t *app, uint32_t slot, const char *utf8,
                               int32_t max_width, int32_t max_height)
{
    if(app == NULL || !app->mounted || utf8 == NULL) return false;
    return vk_gui_set_text_multiline(&app->gui, slot, utf8, max_width, max_height) == 0u;
}

bool vk_app_navigate(vk_app_t *app, uint32_t screen_idx)
{
    if(app == NULL || !app->mounted) return false;
    bool ok = vk_component_policy_screen_push(&app->policy, screen_idx);
    if(ok) vk_app_sync_vka(app);
    return ok;
}

bool vk_app_navigate_uid(vk_app_t *app, uint32_t screen_uid)
{
    if(app == NULL || !app->mounted) return false;
    bool ok = vk_component_policy_screen_push_uid(&app->policy, screen_uid);
    if(ok) vk_app_sync_vka(app);
    return ok;
}

bool vk_app_back(vk_app_t *app)
{
    if(app == NULL || !app->mounted) return false;
    bool ok = vk_component_policy_screen_pop(&app->policy);
    if(ok) vk_app_sync_vka(app);
    return ok;
}

uint32_t vk_app_screen_depth(const vk_app_t *app)
{
    if(app == NULL || !app->mounted) return 0u;
    return vk_component_policy_screen_depth(&app->policy);
}

bool vk_app_chart_push(vk_app_t *app, uint32_t uid, int16_t sample)
{
    if(app == NULL || !app->mounted) return false;
    return vk_component_chart_push(&app->charts, uid, sample);
}

bool vk_app_chart_set_samples(vk_app_t *app, uint32_t uid, const int16_t *samples, uint32_t count)
{
    if(app == NULL || !app->mounted) return false;
    return vk_component_chart_set_samples(&app->charts, uid, samples, count);
}

bool vk_app_set_input_text(vk_app_t *app, uint32_t uid, const char *utf8)
{
    if(app == NULL || !app->mounted) return false;
    bool ok = vk_component_text_edit_set(&app->text_edits, uid, utf8);
    if(ok) vk_app_sync_vka(app);
    return ok;
}

const char *vk_app_get_input_text(const vk_app_t *app, uint32_t uid)
{
    if(app == NULL || !app->mounted) return NULL;
    return vk_component_text_edit_get(&app->text_edits, uid);
}

bool vk_app_set_checked(vk_app_t *app, uint32_t uid, bool on)
{
    if(app == NULL || !app->mounted || uid == 0u) return false;
    uint32_t node = vk_gui_node_by_uid(&app->gui, uid);
    if(node == VK_GUI_NONE32) return false;
    bool ok = vk_component_policy_set_checked(&app->policy, node, on);
    vk_app_sync_vka(app);
    return ok;
}

bool vk_app_set_disabled(vk_app_t *app, uint32_t uid, bool on)
{
    if(app == NULL || !app->mounted || uid == 0u) return false;
    uint32_t node = vk_gui_node_by_uid(&app->gui, uid);
    if(node == VK_GUI_NONE32) return false;
    bool ok = vk_component_policy_set_disabled(&app->policy, node, on);
    vk_app_sync_vka(app);
    return ok;
}

bool vk_app_set_focus(vk_app_t *app, uint32_t uid, bool on)
{
    if(app == NULL || !app->mounted || uid == 0u) return false;
    uint32_t node = vk_gui_node_by_uid(&app->gui, uid);
    if(node == VK_GUI_NONE32) return false;
    bool ok = vk_component_policy_set_focus(&app->policy, node, on);
    vk_app_sync_vka(app);
    return ok;
}

void vk_app_show_screen(vk_app_t *app, uint32_t screen_index)
{
    if(app != NULL && app->mounted) {
        vk_component_policy_screen_show(&app->policy, screen_index);
    }
}

uint32_t vk_app_current_screen(const vk_app_t *app)
{
    return (app != NULL && app->mounted) ? vk_component_policy_screen_current(&app->policy) : 0u;
}

uint32_t vk_app_current_screen_uid(const vk_app_t *app)
{
    return (app != NULL && app->mounted) ? vk_component_policy_screen_current_uid(&app->policy) : 0u;
}

bool vk_app_set_property(vk_app_t *app, uint32_t uid, vk_component_property_t prop, int32_t value)
{
    if(app == NULL || !app->mounted || uid == 0u) return false;
    uint32_t node = vk_gui_node_by_uid(&app->gui, uid);
    if(node == VK_GUI_NONE32) return false;
    return vk_component_property_set(&app->gui, vk_gui_node_ref(&app->gui, node),
                                     &app->paint, prop, value);
}

bool vk_app_set_progress(vk_app_t *app, uint32_t uid, int32_t percent)
{
    if(app == NULL || !app->mounted || uid == 0u || app->gui.h == NULL || app->gui.nodes == NULL)
        return false;
    uint32_t node = vk_gui_node_by_uid(&app->gui, uid);
    if(node == VK_GUI_NONE32) return false;
    if(percent < 0) percent = 0;
    if(percent > 100) percent = 100;
    int32_t track_w = (int32_t)app->gui.nodes[node].w;
    for(uint32_t p = node; p > 0u; p--) {
        uint32_t cand = p - 1u;
        if(cand + app->gui.nodes[cand].subtree > node) {
            if(app->gui.nodes[cand].w > 0) track_w = (int32_t)app->gui.nodes[cand].w;
            break;
        }
    }
    int32_t w = (track_w * percent) / 100;
    return vk_component_property_set(&app->gui, vk_gui_node_ref(&app->gui, node),
                                     &app->paint, VK_COMPONENT_WIDTH, w);
}

uint32_t vk_app_hash_name(const char *name)
{
    if(name == NULL) return 0u;
    uint32_t h = 0x811c9dc5u;
    for(const unsigned char *p = (const unsigned char *)name; *p != 0u; p++) {
        h ^= (uint32_t)(*p);
        h *= 0x01000193u;
    }
    return h;
}

bool vk_app_animate(vk_app_t *app, uint32_t uid, vk_component_property_t prop,
                    int32_t target_value, uint32_t duration_ms, uint32_t now_ms)
{
    if(app == NULL || !app->mounted || uid == 0u) return false;
    uint32_t node = vk_gui_node_by_uid(&app->gui, uid);
    if(node == VK_GUI_NONE32) return false;
    app_input_time(app, now_ms);
    return vk_component_animator_start_linear(&app->animator, &app->gui, &app->paint,
                                              vk_gui_node_ref(&app->gui, node),
                                              prop, target_value, duration_ms, now_ms);
}

int32_t vk_app_width(const vk_app_t *app)
{
    return (app != NULL && app->mounted && app->gui.h != NULL) ? (int32_t)vk_gui_width(&app->gui) : 0;
}

int32_t vk_app_height(const vk_app_t *app)
{
    return (app != NULL && app->mounted && app->gui.h != NULL) ? (int32_t)vk_gui_height(&app->gui) : 0;
}

size_t vk_app_ram_bytes(const vk_app_t *app)
{
    return (app != NULL && app->mounted) ? app->plan.total_bytes : 0u;
}

bool vk_app_anim_active(const vk_app_t *app)
{
    return (app != NULL && app->mounted && vk_component_animator_active(&app->animator));
}

void vk_app_set_resource_provider(vk_app_t *app, const vk_resource_provider_t *provider)
{
    if(app == NULL) return;
    if(provider != NULL) {
        app->resource_provider = *provider;
    } else {
        app->resource_provider.resolve = NULL;
        app->resource_provider.user = NULL;
    }
    vk_gui_set_resource_provider(&app->gui, provider);
}

bool vk_app_set_image(vk_app_t *app, uint32_t uid, uint32_t w, uint32_t h, uint32_t stride,
                      const uint8_t *pixels, uint32_t fmt, const uint8_t *alpha)
{
    if(app == NULL || !app->mounted || uid == 0u || pixels == NULL) return false;
    uint32_t node = vk_gui_node_by_uid(&app->gui, uid);
    if(node == VK_GUI_NONE32) return false;
    vk_gui_asset_override_t desc = {0};
    desc.type = VK_GUI_ASSET_IMAGE;
    desc.w = w;
    desc.h = h;
    desc.stride = stride;
    desc.pixels = pixels;
    desc.fmt = fmt;
    desc.alpha = alpha;
    return vk_gui_asset_set_override(&app->gui, node, &desc);
}

bool vk_app_clear_image(vk_app_t *app, uint32_t uid)
{
    if(app == NULL || !app->mounted || uid == 0u) return false;
    uint32_t node = vk_gui_node_by_uid(&app->gui, uid);
    if(node == VK_GUI_NONE32) return false;
    return vk_gui_asset_clear_override(&app->gui, node);
}
