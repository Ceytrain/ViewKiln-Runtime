#ifndef VK_COMPONENT_STATE_H
#define VK_COMPONENT_STATE_H

#include "viewkiln/core/vk_core.h"
#include "viewkiln/backend/vk_backend_events.h"
#include "viewkiln/interaction/vk_pointer.h"

/* Compatibility defaults */
#define VK_COMPONENT_MAX_BIND 8
#define VK_COMPONENT_MAX_SCROLL 4
#define VK_COMPONENT_MAX_REPAINT 16
#define VK_COMPONENT_NAV_STACK_MAX 8

typedef struct {
    uint32_t slot;
    int32_t value;
    const int32_t *var;
    bool used, has_value;
} vk_component_value_t;

enum {
    VK_COMPONENT_SCROLL_AXIS_Y = 1u << 0,
    VK_COMPONENT_SCROLL_AXIS_X = 1u << 1,
};

enum {
    VK_COMPONENT_SCROLL_EDGE_CLAMP  = 0u,
    VK_COMPONENT_SCROLL_EDGE_BOUNCE = 1u,
    VK_COMPONENT_SCROLL_EDGE_LOOP   = 2u,
};

#ifndef VK_ENABLE_SCROLL_FLING
#define VK_ENABLE_SCROLL_FLING 1
#endif

typedef struct {
    int32_t offset_x, offset_y;
    int32_t max_offset_x, max_offset_y;
    int32_t viewport_w, viewport_h;
    int32_t content_w, content_h;
    uint8_t axes;
    uint8_t edge_mode;
    bool bouncing;
    bool flinging;
} vk_component_scroll_metrics_t;

typedef struct {
    uint32_t first, count;
    uint32_t thumb_node, track_node;
    int32_t offset, max_offset;
    int32_t offset_x, max_offset_x;
    int32_t period_y, period_x;
    int32_t snap_x, snap_y;
    int32_t vel_x, vel_y;
    int32_t frac_x, frac_y;
    uint8_t axes;
    uint8_t edge_mode;
    bool used;
    bool bouncing;
} vk_component_scroll_t;

typedef struct {
    uint32_t node;
    bool modal;
} vk_component_overlay_t;

typedef struct {
    uint32_t event_id;
    uint32_t remaining_ms;
    uint32_t period_ms;
    /* Target-local storage, never serialized. Pending stores lateness in remaining_ms. */
    unsigned active : 1;
    unsigned pending : 1;
    unsigned independent : 1;
    unsigned generation : 29;
} vk_component_timer_t;

/* Scoped to one mounted policy. Discard on unbind. Zero generation is invalid. */
typedef struct { uint32_t slot, generation; } vk_timer_handle_t;
/* Short-lived cursor. No per-event output array or nested scheduler stack. */
typedef struct { uint32_t index, late, next; bool more; } vk_timer_batch_t;

typedef struct {
    uint8_t *state;                      uint32_t state_capacity;
    vk_gui_dyn_t *text;                  uint32_t text_capacity;
    vk_gui_dyn_glyph_t *dyn_glyphs;      uint32_t dyn_glyph_capacity;
    vk_component_scroll_t *scroll;       uint32_t scroll_capacity;
    vk_component_value_t *values;        uint32_t value_capacity;
    vk_gui_node_override_t *overrides;   uint32_t override_capacity;
    vk_gui_asset_override_t *asset_overrides; uint32_t asset_override_capacity;
    vk_gui_rect_t *repaint;              uint32_t repaint_capacity;
    vk_gui_dyn_node_t *dyn_nodes;        uint32_t dyn_node_capacity;
    vk_component_overlay_t *overlays;    uint32_t overlay_capacity;
    vk_component_timer_t *timers;        uint32_t timer_capacity;
    char *text_pool, *text_scratch;
    uint32_t text_bytes, text_scratch_bytes;
    vk_gui_layout_t layout;
} vk_component_policy_storage_t;

/* Per-instance policy state */
typedef struct vk_component_policy {
    vk_gui_ctx_t *gui;
    vk_gui_hook_listener_t lifecycle, pointer_lifecycle;
    vk_component_policy_storage_t storage;
    uint32_t screen;
    uint32_t nav_stack[VK_COMPONENT_NAV_STACK_MAX];
    uint8_t  nav_depth;
    uint32_t overlay_count;
    uint32_t hovered, pressed, drag_container, pointer_capture, focused_node;
    int32_t down_x, down_y, drag_x, drag_y, pointer_x, pointer_y;
    uint32_t press_hold_ms, last_swipe_uid;
    uint32_t last_click_uid, last_click_age_ms, last_dblclick_uid;
    int32_t last_click_x, last_click_y;
    uint8_t last_swipe_dir;
    vk_component_input_t input_mode;
    bool dragging, input_down, pointer_dispatch_enabled, click_suppressed, long_press_fired;
    bool timer_overflow; /* Sticky until the next mount. */
    vk_component_pointer_handler_t pointer_handler;
    void *pointer_user;
    vk_component_pointer_event_ids_t pointer_event_ids;
    const uint8_t *value_controls;
    uint32_t value_controls_size;
    /* Optional paint extents outside layout boxes. Geometry-only hosts omit this. */
    void (*repaint_effects)(vk_gui_ctx_t *ctx, uint32_t root, const void *user);
    const void *repaint_user;
} vk_component_policy_t;

/* Validate policy references */
vk_gui_err_t vk_component_state_audit(const uint8_t *blob, uint32_t size);

/* Initialize from slices */
vk_gui_err_t vk_component_policy_init(vk_component_policy_t *policy, vk_gui_ctx_t *ctx,
                                      const vk_component_policy_storage_t *storage,
                                      const uint8_t *blob, uint32_t size);
/* Replace policy and scene */
vk_gui_err_t vk_component_policy_reload(vk_component_policy_t *policy,
                                        const vk_component_policy_storage_t *storage,
                                        const uint8_t *blob, uint32_t size);
/* Idempotent teardown */
void vk_component_policy_deinit(vk_component_policy_t *policy);
bool vk_component_policy_scroll_node(vk_component_policy_t *policy, uint32_t node, int32_t dy);
bool vk_component_policy_scroll_node_xy(vk_component_policy_t *policy, uint32_t node,
                                        int32_t dx, int32_t dy);
bool vk_component_policy_scroll_tick(vk_component_policy_t *policy, uint32_t dt_ms);
bool vk_component_policy_scroll_active(const vk_component_policy_t *policy);
bool vk_component_policy_scroll_metrics(const vk_component_policy_t *policy, uint32_t node,
                                        vk_component_scroll_metrics_t *out);
bool vk_component_policy_scroll_set_edge_mode(vk_component_policy_t *policy, uint32_t node,
                                              uint8_t edge_mode);
bool vk_component_policy_scroll_set_snap(vk_component_policy_t *policy, uint32_t node,
                                         int32_t snap_x, int32_t snap_y);
bool vk_component_policy_refresh_scroll(vk_component_policy_t *policy, uint32_t scroll_node);
int32_t vk_component_policy_scroll_offset(const vk_component_policy_t *policy, uint32_t node);
int32_t vk_component_policy_scroll_offset_x(const vk_component_policy_t *policy, uint32_t node);
bool vk_component_policy_load_values(vk_component_policy_t *policy, const uint8_t *data, uint32_t size);
bool vk_component_policy_set_value(vk_component_policy_t *policy, uint32_t slot, int32_t value);
bool vk_component_policy_bind_int(vk_component_policy_t *policy, uint32_t slot, const int32_t *var);
bool vk_component_policy_poll_values(vk_component_policy_t *policy);
void vk_component_policy_render_to(vk_component_policy_t *policy, const vk_draw_target_t *target);
void vk_component_policy_render_ex(vk_component_policy_t *policy, const vk_draw_target_t *target,
                                   vk_gui_paint_fn paint, vk_gui_patch_fn patch, void *user);
void vk_component_policy_render_full(vk_component_policy_t *policy, const vk_draw_target_t *target,
                                     vk_gui_paint_fn paint, vk_gui_patch_fn patch,
                                     vk_gui_subtree_fn subtree, void *user);
void vk_component_policy_render_region(vk_component_policy_t *policy, const vk_draw_target_t *target,
                                       const vk_gui_rect_t *clip,
                                       vk_gui_paint_fn paint, vk_gui_patch_fn patch,
                                       vk_gui_subtree_fn subtree, void *user);
void vk_component_policy_screen_show(vk_component_policy_t *policy, uint32_t idx);
uint32_t vk_component_policy_screen_current(const vk_component_policy_t *policy);
/** Return the root node user_id of the currently active screen (0 if unset). */
uint32_t vk_component_policy_screen_current_uid(const vk_component_policy_t *policy);
/** Find screen index whose root node has user_id == uid, or VK_GUI_NONE32 if not found. */
uint32_t vk_component_policy_screen_find_by_uid(const vk_component_policy_t *policy, uint32_t uid);
/** Push current screen onto nav_stack and navigate to idx. */
bool vk_component_policy_screen_push(vk_component_policy_t *policy, uint32_t idx);
/** Resolve screen by root user_id, push current screen onto nav_stack, and navigate. */
bool vk_component_policy_screen_push_uid(vk_component_policy_t *policy, uint32_t uid);
/** Pop previous screen from nav_stack and navigate back (returns false if stack empty). */
bool vk_component_policy_screen_pop(vk_component_policy_t *policy);
/** Replace current screen without modifying nav_stack. */
bool vk_component_policy_screen_replace(vk_component_policy_t *policy, uint32_t idx);
/** Replace current screen by root user_id without modifying nav_stack. */
bool vk_component_policy_screen_replace_uid(vk_component_policy_t *policy, uint32_t uid);
/** Current navigation history depth (0..VK_COMPONENT_NAV_STACK_MAX). */
uint32_t vk_component_policy_screen_depth(const vk_component_policy_t *policy);
/** Promote a node subtree to the top-layer overlay stack (escapes parent overflow-hidden clip). */
bool vk_component_policy_overlay_open(vk_component_policy_t *policy, uint32_t node, bool modal);
bool vk_component_policy_overlay_open_anchored(vk_component_policy_t *policy, uint32_t node,
                                               uint32_t anchor_node, bool modal);
/** Remove a node subtree from the overlay stack and hide it. */
bool vk_component_policy_overlay_close(vk_component_policy_t *policy, uint32_t node);
/** Pop and hide the topmost active overlay (returns false if none). */
bool vk_component_policy_overlay_close_top(vk_component_policy_t *policy);
/** Number of currently active overlays. */
uint32_t vk_component_policy_overlay_count(const vk_component_policy_t *policy);
/** Select one direct child of container (mode 0 = visible/hidden, mode 1 = checked state). */
bool vk_component_policy_select_child(vk_component_policy_t *policy, uint32_t container,
                                      int32_t index, uint8_t mode);
/** Schedule or reset a one-shot (repeat=false) or periodic (repeat=true) event timer. */
bool vk_component_policy_timer_set(vk_component_policy_t *policy, uint32_t event_id,
                                   uint32_t delay_ms, bool repeat);
/** Cancel a named timer. Independent registrations are unaffected. */
bool vk_component_policy_timer_cancel(vk_component_policy_t *policy, uint32_t event_id);
/** Multiple independent registrations may share a callback. False on exhaustion. */
bool vk_component_policy_timer_start(vk_component_policy_t *policy, uint32_t event_id,
                                     uint32_t delay_ms, bool repeat, vk_timer_handle_t *out);
bool vk_component_policy_timer_stop(vk_component_policy_t *policy, vk_timer_handle_t handle);
/** Time until the earliest registration, including zero for pending work. */
bool vk_component_policy_timer_next(const vk_component_policy_t *policy, uint32_t *delay_ms);
/** Advance once per turn. A null cursor only ages timers, e.g. before input.
 * While draining, handlers may schedule/cancel, but not reenter or unmount. */
bool vk_component_policy_timer_begin(vk_component_policy_t *policy, uint32_t dt_ms,
                                     vk_timer_batch_t *batch);
/** Consume the next due event in this turn. Zero ends the batch. */
uint32_t vk_component_policy_timer_take(vk_component_policy_t *policy, vk_timer_batch_t *batch);
/** Returns the count actually written. Remaining due events stay pending.
 * Drain with dt_ms=0, or use begin/take for in-turn cancellation. */
uint32_t vk_component_policy_timer_tick(vk_component_policy_t *policy, uint32_t dt_ms,
                                        uint32_t *out_events, uint32_t max_events);
/** True while at least one timer is active. */
bool vk_component_policy_timer_active(const vk_component_policy_t *policy);
bool vk_component_policy_get_geometry(const vk_component_policy_t *policy, uint32_t node,
                                      vk_gui_node_geometry_t *out);
uint8_t vk_component_policy_state_get(const vk_component_policy_t *policy, uint32_t node);
/** Callback adapter compatible with vk_component_animator_sync_state() (zero header coupling to motion). */
uint8_t vk_component_policy_state_query(const void *user, uint32_t node);
bool vk_component_policy_set_checked(vk_component_policy_t *policy, uint32_t node, bool on);
bool vk_component_policy_set_disabled(vk_component_policy_t *policy, uint32_t node, bool on);
bool vk_component_policy_set_focus(vk_component_policy_t *policy, uint32_t node, bool on);
uint32_t vk_component_policy_focused_node(const vk_component_policy_t *policy);
uint32_t vk_component_policy_move_focus(vk_component_policy_t *policy, int32_t direction);
/** Handle KEY_DOWN / ENCODER navigation & activation; returns activated node's user_id or 0. */
uint32_t vk_component_policy_handle_key(vk_component_policy_t *policy, const vk_backend_event_t *ev);

/** Zero-malloc horizontal marquee ticker state for clipped text nodes. */
typedef struct {
    int32_t  offset_x;      /* current scroll distance (>= 0) */
    uint32_t pause_ms;      /* remaining dwell time at start/end */
    uint32_t frac_ms;       /* sub-pixel integer time accumulator */
    uint16_t speed_px_s;    /* scroll speed in px/s (0 => default 32 px/s) */
    uint16_t pause_cfg_ms;  /* dwell duration at start/end in ms (0 => default 1000 ms) */
    bool     at_end;        /* false = paused at start or scrolling left, true = paused at end */
    bool     started;       /* initialized initial pause */
} vk_component_marquee_t;

/**
 * Advance horizontal marquee scrolling on text_node inside a viewport of viewport_w px.
 * Returns true while text overflows and marquee animation is active.
 */
bool vk_component_marquee_tick(vk_gui_ctx_t *ctx, uint32_t text_node, int32_t viewport_w,
                               uint32_t dt_ms, vk_component_marquee_t *m);

#endif
