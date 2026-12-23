#ifndef VK_COMPONENT_POINTER_H
#define VK_COMPONENT_POINTER_H

#include "viewkiln/core/vk_event_dispatch.h"

typedef enum { VK_COMPONENT_INPUT_MOUSE = 0, VK_COMPONENT_INPUT_TOUCH = 1 } vk_component_input_t;
#define VK_GUI_TOUCH_SLOP      8
#define VK_GUI_LONG_PRESS_MS   500u
#define VK_GUI_SWIPE_THRESHOLD 36
#define VK_GUI_DBLCLICK_MS     300u
#define VK_GUI_DBLCLICK_SLOP   16

typedef enum {
    VK_COMPONENT_SWIPE_NONE  = 0,
    VK_COMPONENT_SWIPE_LEFT  = 1,
    VK_COMPONENT_SWIPE_RIGHT = 2,
    VK_COMPONENT_SWIPE_UP    = 3,
    VK_COMPONENT_SWIPE_DOWN  = 4,
} vk_component_swipe_dir_t;

typedef enum {
    VK_COMPONENT_POINTER_DOWN, VK_COMPONENT_POINTER_MOVE, VK_COMPONENT_POINTER_UP, VK_COMPONENT_POINTER_CANCEL,
} vk_component_pointer_event_kind_t;

typedef struct {
    vk_component_pointer_event_kind_t kind;
    uint32_t target;
    int32_t x, y;
} vk_component_pointer_event_t;

typedef struct {
    vk_gui_event_id_t down, move, up, cancel;
} vk_component_pointer_event_ids_t;

typedef void (*vk_component_pointer_handler_t)(struct vk_gui_ctx *ctx,
                                     const vk_component_pointer_event_t *event, void *user);

struct vk_component_policy;

/** Explicit-receiver pointer API (zero lifecycle list lookup). */
void vk_component_policy_pointer_set_event_ids(struct vk_component_policy *policy,
                                               const vk_component_pointer_event_ids_t *ids);
void vk_component_policy_pointer_set_handler(struct vk_component_policy *policy,
                                             vk_component_pointer_handler_t handler, void *user);
void vk_component_policy_pointer_set_mode(struct vk_component_policy *policy,
                                          vk_component_input_t mode);
bool vk_component_policy_pointer_capture(struct vk_component_policy *policy, uint32_t node);
void vk_component_policy_pointer_cancel(struct vk_component_policy *policy);
void vk_component_policy_pointer_down(struct vk_component_policy *policy, int32_t x, int32_t y);
bool vk_component_policy_pointer_move(struct vk_component_policy *policy, int32_t x, int32_t y);
uint32_t vk_component_policy_pointer_up(struct vk_component_policy *policy, int32_t x, int32_t y);
/** Advance pointer hold timer; returns target user_id once when hold reaches VK_GUI_LONG_PRESS_MS. */
uint32_t vk_component_policy_pointer_tick(struct vk_component_policy *policy, uint32_t dt_ms);
/** Consume directional swipe detected on the most recent pointer_up (returns false if none). */
bool vk_component_policy_pointer_take_swipe(struct vk_component_policy *policy,
                                            uint32_t *out_uid, uint8_t *out_dir);
/** Consume double-click detected on the most recent pointer_up (returns false if none). */
bool vk_component_policy_pointer_take_dblclick(struct vk_component_policy *policy,
                                               uint32_t *out_uid);
void vk_component_policy_pointer_leave(struct vk_component_policy *policy);
uint32_t vk_component_policy_pointer_hit_user_id(const struct vk_component_policy *policy,
                                                 int32_t x, int32_t y);
bool vk_component_policy_pointer_scroll_at(struct vk_component_policy *policy,
                                           int32_t x, int32_t y, int32_t dy);
bool vk_component_policy_pointer_scroll_xy_at(struct vk_component_policy *policy,
                                              int32_t x, int32_t y, int32_t dx, int32_t dy);

#endif
