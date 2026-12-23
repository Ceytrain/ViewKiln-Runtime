#ifndef VK_COMPONENT_TEXT_EDIT_H
#define VK_COMPONENT_TEXT_EDIT_H

#include <stdbool.h>
#include <stdint.h>
#include "viewkiln/asset/vk_controls_blob.h"
#include "viewkiln/backend/vk_backend_events.h"
#include "viewkiln/interaction/vk_state.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VK_TEXT_EDIT_BLINK_MS   530u

typedef void (*vk_component_text_change_fn)(void *user, uint32_t uid,
                                            const char *utf8, uint32_t len, bool submitted);

typedef struct {
    uint32_t track_node;        /* Focusable input container node */
    uint32_t value_node;        /* Dynamic label node displaying text */
    uint32_t caret_node;        /* Optional caret bar node (VK_GUI_NONE32 if none) */
    uint32_t placeholder_node;  /* Optional placeholder label node (VK_GUI_NONE32 if none) */
    uint32_t value_slot;        /* Dynamic text slot index */
    uint32_t flags;             /* VK_TEXT_EDIT_FLAG_* */
    uint32_t constants;
    uint16_t constant_count;
    uint16_t mirror;            /* slot plus one or zero */
    uint32_t anchor;            /* UTF-8 selection anchor */
    uint32_t max_bytes;
    uint32_t max_units;
    uint32_t len;               /* Current UTF-8 byte length */
    uint32_t caret;             /* Caret byte offset in [0, len] */
    int32_t  scroll_x;          /* Single line pixel offset, or first visible row */
    uint32_t blink_ms;          /* Accumulated blink timer */
    uint8_t  caret_visible;     /* Current blink phase (0 or 1) */
    uint8_t  last_focused;      /* Last observed focus state for caret sync */
    uint8_t  used;
    uint8_t  _pad;
    char    *text; /* borrowed from the workspace text pool */
} vk_component_text_edit_t;

typedef struct {
    vk_component_policy_t       *policy;
    vk_component_text_edit_t    *entries;
    uint32_t                     capacity;
    uint32_t                     count;
    vk_gui_hook_listener_t       lifecycle;
    vk_component_text_change_fn  on_change;
    void                        *user;
} vk_component_text_edit_set_t;

/** Initialize a text edit control set with caller-borrowed slice (zero malloc, zero globals). */
void vk_component_text_edit_init(vk_component_text_edit_set_t *set,
                                 vk_component_policy_t *policy,
                                 vk_component_text_edit_t *entries,
                                 uint32_t capacity,
                                 vk_component_text_change_fn on_change,
                                 void *user);

/** Idempotent teardown: unsubscribes lifecycle hooks and clears borrowed slice references. */
void vk_component_text_edit_deinit(vk_component_text_edit_set_t *set);

/** Load all VK_CTRL_KIND_TEXT_EDIT records from a validated VKC1 blob (fail-closed). */
bool vk_component_text_edit_load(vk_component_text_edit_set_t *set,
                                 const uint8_t *vkc, uint32_t vkc_size);

/** Programmatically register a single VK_CTRL_KIND_TEXT_EDIT record. */
bool vk_component_text_edit_add(vk_component_text_edit_set_t *set, const vk_ctrl_record_t *rec);

/** Pointer down hook: focuses hit input, places caret via vk_gui_text_hit_index(). */
bool vk_component_text_edit_pointer_down(vk_component_text_edit_set_t *set, int32_t x, int32_t y);

/** Keyboard & UTF-32 text input hook for the currently focused text input. */
bool vk_component_text_edit_handle_event(vk_component_text_edit_set_t *set,
                                         const vk_backend_event_t *ev);

/** Insert clipboard text atomically. No platform clipboard is required. */
bool vk_component_text_edit_paste(vk_component_text_edit_set_t *set, const char *utf8);

/** Advance caret blink timer and reconcile focus/caret visibility. Returns true if active/focused. */
bool vk_component_text_edit_tick(vk_component_text_edit_set_t *set, uint32_t dt_ms);

/** Silent constant write. Programmatic writes never trigger an input event. */
bool vk_component_text_edit_write(vk_component_text_edit_set_t *set, uint32_t node, int32_t index);
uint32_t vk_component_text_event_length(const vk_component_text_edit_set_t *set, uint32_t uid,
                                        uint32_t bytes);

/** Programmatically set text by input container user_id (two-way binding sync). */
bool vk_component_text_edit_set(vk_component_text_edit_set_t *set, uint32_t uid, const char *utf8);

/** Query current UTF-8 text by input container user_id (NULL if not found). */
const char *vk_component_text_edit_get(const vk_component_text_edit_set_t *set, uint32_t uid);

/** Whether any text edit control currently holds focus. */
bool vk_component_text_edit_has_focus(const vk_component_text_edit_set_t *set);

#ifdef __cplusplus
}
#endif

#endif /* VK_COMPONENT_TEXT_EDIT_H */
