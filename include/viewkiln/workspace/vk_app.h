#ifndef VK_WORKSPACE_APP_H
#define VK_WORKSPACE_APP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "viewkiln/asset/vk_bundle.h"
#include "viewkiln/backend/vk_backend_draw.h"
#include "viewkiln/backend/vk_backend_effects.h"
#include "viewkiln/backend/vk_backend_events.h"
#include "viewkiln/core/vk_core.h"
#include "viewkiln/interaction/vk_effects.h"
#include "viewkiln/interaction/vk_pointer.h"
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

/* Application lifetime and input dispatch. */
typedef struct {
    void (*on_click)(void *user, uint32_t uid);
    void (*on_signal)(void *user, uint32_t signal_id, int32_t value);
    void (*on_pointer)(void *user, vk_component_pointer_event_kind_t kind,
                       uint32_t uid, int32_t x, int32_t y);
    void (*on_error)(void *user, vk_gui_err_t err, uint32_t node_or_slot, uint32_t detail);
    void (*on_value_change)(void *user, uint32_t uid, int32_t value);
    void (*on_text_change)(void *user, uint32_t uid, const char *utf8, uint32_t len, bool submitted);
#if VK_ENABLE_ASYNC
    vk_async_port_t *async_port; /* Persistent Host pool, not part of the application arena. */
#endif
} vk_app_callbacks_t;

typedef struct vk_app {
    void *arena;
    size_t arena_size;
    const vk_component_workspace_config_t *workspace_config;
    vk_component_workspace_plan_t plan;

    vk_gui_ctx_t gui;
    vk_component_policy_t policy;
    vk_component_behavior_t behavior;
    vk_component_animator_t animator;
    vk_component_paint_t paint;
    vk_component_policy_effects_t effect_adapter;
    vk_component_range_set_t ranges;
    vk_component_text_edit_set_t text_edits;
    vk_component_chart_pool_t charts;
#if VK_ENABLE_SERIES
    vk_series_t *series;
    uint32_t series_count;
#endif

    const vk_draw_target_t *target;
    const vk_backend_effects_t *effects;
    vk_resource_provider_t resource_provider;

    vk_app_callbacks_t callbacks;
    void *user;

    vk_component_bundle_entry_t uib;
    vk_component_bundle_entry_t vkb;
    vk_component_bundle_entry_t vka;
    vk_component_bundle_entry_t vkc;

    vk_component_input_t input_mode;
    uint32_t now_ms;
    uint32_t last_tick_ms;
    bool tick_started;
    bool mounted;
    bool is_bundle;
    bool has_vkb;
    bool has_vka;
    bool has_vkc;
    bool touch_down;
    uint8_t phase; /* VK_APP_* below. mounted alone allows binding and paint. */
} vk_app_t;

enum { VK_APP_EMPTY, VK_APP_PREPARED, VK_APP_LIVE, VK_APP_RETIRED };

/* UI context only, between dispatches. A prepared app may bind and paint.
 * Activate once after success. Retire BEFORE cancelling producers. Unbind and
 * finish all outstanding loans before reusing the package/arena or deinit.
 * Direct mount/reload keep their synchronous prepare + activate semantics. */
static inline bool vk_app_is_live(const vk_app_t *app)
{
    return app && app->phase == VK_APP_LIVE;
}
bool vk_app_activate(vk_app_t *app);
void vk_app_retire(vk_app_t *app);
bool vk_app_prepare_viewport(vk_app_t *app, void *arena, size_t arena_size,
                  const uint8_t *blob, uint32_t blob_size,
                  const vk_draw_target_t *target,
                  const vk_app_callbacks_t *callbacks, void *user,
                  const vk_component_workspace_config_t *cfg,
                  uint16_t width, uint16_t height);

/* Optional immutable host budget, borrowed through reload until deinit. */
size_t vk_app_measure_ram_ex(const uint8_t *blob, uint32_t blob_size,
                             const vk_component_workspace_config_t *cfg);
/* Smallest aligned arena accepted by prepare/mount. Only automatic dirty
 * storage may shrink. Use measure_ram_ex for the preferred allocation. */
size_t vk_app_measure_ram_min(const uint8_t *blob, uint32_t blob_size,
                             const vk_component_workspace_config_t *cfg);
bool vk_app_mount_viewport(vk_app_t *app, void *arena, size_t arena_size,
                  const uint8_t *blob, uint32_t blob_size,
                  const vk_draw_target_t *target,
                  const vk_app_callbacks_t *callbacks, void *user,
                  const vk_component_workspace_config_t *cfg,
                  uint16_t width, uint16_t height);
bool vk_app_mount_ex(vk_app_t *app, void *arena, size_t arena_size,
                  const uint8_t *blob, uint32_t blob_size,
                  const vk_draw_target_t *target,
                  const vk_app_callbacks_t *callbacks, void *user,
                  const vk_component_workspace_config_t *cfg);

/* Measure the required workspace before mount. */
size_t vk_app_measure_ram(const uint8_t *blob, uint32_t blob_size);

/* Mount using caller-owned contiguous storage. */
bool vk_app_mount(vk_app_t *app, void *arena, size_t arena_size,
                  const uint8_t *blob, uint32_t blob_size,
                  const vk_draw_target_t *target,
                  const vk_app_callbacks_t *callbacks, void *user);

/* Replace only after validation. */
bool vk_app_reload(vk_app_t *app, const uint8_t *blob, uint32_t blob_size);

/* Idempotent unload clears borrowed references. */
void vk_app_deinit(vk_app_t *app);

void vk_app_set_target(vk_app_t *app, const vk_draw_target_t *target);
void vk_app_set_effects(vk_app_t *app, const vk_backend_effects_t *effects);
void vk_app_set_input_mode(vk_app_t *app, vk_component_input_t mode);
void vk_app_set_resource_provider(vk_app_t *app, const vk_resource_provider_t *provider);
bool vk_app_set_image(vk_app_t *app, uint32_t uid, uint32_t w, uint32_t h, uint32_t stride,
                      const uint8_t *pixels, uint32_t fmt, const uint8_t *alpha);
bool vk_app_clear_image(vk_app_t *app, uint32_t uid);

enum {
    VK_INPUT_TOUCH = 1u, VK_INPUT_MOUSE = 2u, VK_INPUT_KEYBOARD = 4u,
    VK_INPUT_ENCODER = 8u, VK_INPUT_TEXT = 16u
};

/** Route one physical event. One source per call. True means accepted,
 * not necessarily activated. The first DOWN owns the stream through UP/CANCEL. */
bool vk_app_input(vk_app_t *app, uint32_t source, const vk_backend_event_t *event, uint32_t now_ms);

/* Convert touch samples to pointer transitions. */
void vk_app_touch(vk_app_t *app, bool pressed, int32_t x, int32_t y, uint32_t now_ms);

/* Dispatch explicit pointer events. */
void vk_app_pointer(vk_app_t *app, vk_backend_event_type_t type,
                    int32_t x, int32_t y, int32_t dy, uint32_t now_ms);

/* Keyboard and encoder navigation. */
uint32_t vk_app_key(vk_app_t *app, const vk_backend_event_t *ev, uint32_t now_ms);

/* Send UTF-32 input to the focused editor. */
bool vk_app_text_paste(vk_app_t *app, const char *utf8, uint32_t now_ms);
bool vk_app_text_input(vk_app_t *app, uint32_t codepoint, uint32_t now_ms);

/* Dispatch an application event. */
bool vk_app_dispatch(vk_app_t *app, uint32_t event_id, int32_t payload, uint32_t now_ms);

/** Compatibility tick includes outstanding timers. Use a monotonic u32
 * millisecond clock for both input and ticks. Wrap is supported. */
bool vk_app_tick(vk_app_t *app, uint32_t now_ms);

/* One clock owner per UI loop. Optional synchronous work samples at this time.
 * dirty describes outstanding damage. active requests continuous updates.
 * Before sleeping also check vk_app_timer_wait and any other host deadlines. */
typedef struct {
    bool active, dirty;
} vk_app_step_t;
/* Relative to the last input/step. Zero means run another turn, false means
 * no timer. Optional query so hosts with a fixed cadence need no extra scan. */
static inline bool vk_app_timer_wait(const vk_app_t *app, uint32_t *delay_ms)
{
    return vk_app_is_live(app) && vk_component_policy_timer_next(&app->policy, delay_ms);
}
typedef void (*vk_app_update_fn)(vk_app_t *, uint32_t now, void *user);
vk_app_step_t vk_app_step(vk_app_t *app, uint32_t now, vk_app_update_fn update, void *user);

/* Synchronize and draw. */
bool vk_app_render(vk_app_t *app);
bool vk_app_render_to(vk_app_t *app, const vk_draw_target_t *target);
bool vk_app_render_region(vk_app_t *app, const vk_draw_target_t *target,
                          int32_t x, int32_t y, int32_t w, int32_t h);

/* Band damage query. */
bool vk_app_repaint_is_full(const vk_app_t *app);
uint32_t vk_app_repaint_count(const vk_app_t *app);
bool vk_app_repaint_get(const vk_app_t *app, uint32_t index, vk_gui_rect_t *out_rect);
bool vk_app_repaint_intersects(const vk_app_t *app, int32_t x, int32_t y, int32_t w, int32_t h);
void vk_app_repaint_clear(vk_app_t *app);

/* UI properties */

bool vk_app_set_value(vk_app_t *app, uint32_t slot, int32_t value);
bool vk_app_set_value_by_name(vk_app_t *app, const char *name, int32_t value);
bool vk_app_set_range(vk_app_t *app, uint32_t uid, int32_t value);
bool vk_app_get_range(const vk_app_t *app, uint32_t uid, int32_t *out_value);
bool vk_app_set_text(vk_app_t *app, uint32_t slot, const char *utf8);
bool vk_app_text_slot(const vk_app_t *app, uint32_t uid, uint32_t *slot);
bool vk_app_set_text_by_name(vk_app_t *app, const char *name, const char *utf8);
bool vk_app_set_text_ellipsis(vk_app_t *app, uint32_t slot, const char *utf8, int32_t max_width);
bool vk_app_set_text_multiline(vk_app_t *app, uint32_t slot, const char *utf8,
                               int32_t max_width, int32_t max_height);
bool vk_app_navigate(vk_app_t *app, uint32_t screen_idx);
bool vk_app_navigate_uid(vk_app_t *app, uint32_t screen_uid);
bool vk_app_back(vk_app_t *app);
uint32_t vk_app_screen_depth(const vk_app_t *app);
#if VK_ENABLE_SERIES
/* Numeric source keys are bound by the compiler. The host never names a visual. */
vk_series_t *vk_app_series(vk_app_t *app, uint32_t source);
bool vk_app_series_push(vk_app_t *app, uint32_t source, uint32_t now, int32_t value);
#endif
bool vk_app_chart_push(vk_app_t *app, uint32_t uid, int16_t sample);
bool vk_app_chart_set_samples(vk_app_t *app, uint32_t uid, const int16_t *samples, uint32_t count);
bool vk_app_set_input_text(vk_app_t *app, uint32_t uid, const char *utf8);
const char *vk_app_get_input_text(const vk_app_t *app, uint32_t uid);
bool vk_app_set_checked(vk_app_t *app, uint32_t uid, bool on);
bool vk_app_set_disabled(vk_app_t *app, uint32_t uid, bool on);
bool vk_app_set_focus(vk_app_t *app, uint32_t uid, bool on);
void vk_app_show_screen(vk_app_t *app, uint32_t screen_index);
uint32_t vk_app_current_screen(const vk_app_t *app);
uint32_t vk_app_current_screen_uid(const vk_app_t *app);
bool vk_app_set_property(vk_app_t *app, uint32_t uid, vk_component_property_t prop, int32_t value);
bool vk_app_set_progress(vk_app_t *app, uint32_t uid, int32_t percent);
uint32_t vk_app_hash_name(const char *name);
bool vk_app_animate(vk_app_t *app, uint32_t uid, vk_component_property_t prop,
                    int32_t target_value, uint32_t duration_ms, uint32_t now_ms);

int32_t vk_app_width(const vk_app_t *app);
int32_t vk_app_height(const vk_app_t *app);
size_t vk_app_ram_bytes(const vk_app_t *app);
bool vk_app_anim_active(const vk_app_t *app);

#ifdef __cplusplus
}
#endif

#endif /* VK_WORKSPACE_APP_H */
