#ifndef VK_COMPONENT_RANGE_H
#define VK_COMPONENT_RANGE_H

#include <stdbool.h>
#include <stdint.h>
#include "viewkiln/asset/vk_controls_blob.h"
#include "viewkiln/backend/vk_backend_events.h"
#include "viewkiln/interaction/vk_state.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*vk_component_range_change_fn)(void *user, uint32_t uid, int32_t value);

typedef struct {
    uint32_t track_node;
    uint32_t fill_node;
    uint32_t thumb_node;
    uint32_t value_slot;
    int32_t  min_val;
    int32_t  max_val;
    int32_t  step;
    int32_t  value;
    uint32_t flags;
    uint32_t used;
    uint16_t first_map, map_count;
} vk_component_range_t;

typedef struct {
    vk_component_policy_t       *policy;
    vk_component_range_t        *entries;
    uint32_t                     capacity;
    uint32_t                     count;
    uint32_t                     active_idx;
    vk_gui_hook_listener_t       lifecycle;
    vk_component_range_change_fn on_change;
    void                        *user;
    const uint8_t               *controls; /* Borrowed, like the mounted UI tables. */
    uint32_t                     controls_size;
} vk_component_range_set_t;

/**
 * Initialize a range control set with caller-borrowed slice (zero malloc, zero globals).
 * Does not mount any records yet; call vk_component_range_load() or vk_component_range_add().
 */
void vk_component_range_init(vk_component_range_set_t *set,
                             vk_component_policy_t *policy,
                             vk_component_range_t *entries,
                             uint32_t capacity,
                             vk_component_range_change_fn on_change,
                             void *user);

/** Idempotent teardown: unsubscribes lifecycle hooks and clears borrowed slice references. */
void vk_component_range_deinit(vk_component_range_set_t *set);

/**
 * Load all VK_CTRL_KIND_RANGE records from a validated VKC1 blob and synchronize
 * mapped geometry and linked value slots to init_val (fail-closed on invalid blob or insufficient capacity).
 */
bool vk_component_range_load(vk_component_range_set_t *set,
                             const uint8_t *vkc, uint32_t vkc_size);

/** Programmatically register a single range control record and sync visuals to rec->init_val. */
bool vk_component_range_add(vk_component_range_set_t *set, const vk_ctrl_record_t *rec);

/** Update a pre-resolved numeric target without emitting a change. */
bool vk_component_range_write_node(vk_component_range_set_t *set, uint32_t node, int32_t value);

/** Cancel any active pointer drag and clear PRESSED state on the active slider. */
void vk_component_range_cancel(vk_component_range_set_t *set);

/**
 * Pointer interaction hooks (call before vk_component_policy_pointer_*).
 * Returns true if the event was consumed by a range control.
 */
bool vk_component_range_pointer_down(vk_component_range_set_t *set, int32_t x, int32_t y);
bool vk_component_range_pointer_move(vk_component_range_set_t *set, int32_t x, int32_t y);
bool vk_component_range_pointer_up(vk_component_range_set_t *set, int32_t x, int32_t y);

/**
 * Keyboard / rotary encoder hook for the currently focused range control.
 * Returns true if the event was consumed by the focused slider.
 */
bool vk_component_range_handle_key(vk_component_range_set_t *set, const vk_backend_event_t *ev);

/** Programmatically set range value by track node user_id (clamps to [min, max], syncs visuals & value slot). */
bool vk_component_range_set(vk_component_range_set_t *set, uint32_t uid, int32_t value);

/** Query current range value by track node user_id. */
bool vk_component_range_get(const vk_component_range_set_t *set, uint32_t uid, int32_t *out_value);

/** Whether a range control is currently capturing the pointer. */
bool vk_component_range_active(const vk_component_range_set_t *set);

#ifdef __cplusplus
}
#endif

#endif /* VK_COMPONENT_RANGE_H */
