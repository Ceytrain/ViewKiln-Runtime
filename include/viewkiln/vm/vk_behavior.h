#ifndef VK_COMPONENT_BEHAVIOR_H
#define VK_COMPONENT_BEHAVIOR_H

#include "viewkiln/vm/vk_behavior_abi.h"
#ifndef VK_ENABLE_ASYNC
#define VK_ENABLE_ASYNC 0
#endif
#if VK_ENABLE_ASYNC
#include "viewkiln/vm/vk_async.h"
#endif
#include "viewkiln/motion/vk_animator.h"

typedef struct {
    bool (*validate)(void *self, uint8_t effect_id, uint8_t flags, uint8_t target_slot, uint32_t param);
    bool (*invoke)(void *self, vk_gui_ctx_t *ctx, uint8_t effect_id, uint8_t flags,
                   vk_gui_node_ref_t target_node, uint8_t target_slot, uint32_t param, int32_t value);
} vk_behavior_effect_ops_t;

typedef struct {
    const vk_behavior_effect_ops_t *ops;
    void *self;
#if VK_ENABLE_ASYNC
    vk_async_port_t *async_port;
#endif
} vk_behavior_effect_host_t;

typedef struct {
    uint32_t states, nodes, events, tracks, paint_nodes;
    bool uses_effects;
} vk_component_behavior_capacity_t;

typedef struct {
    int32_t *states;
    uint32_t state_capacity;
    vk_gui_node_ref_t *nodes;
    uint32_t node_capacity;
    vk_component_animation_t *tracks;
    uint32_t track_capacity;
    vk_component_paint_t *paint;
    vk_behavior_effect_host_t effect_host;
    vk_component_animator_t *animator;
} vk_component_behavior_storage_t;

typedef uint32_t (*vk_component_behavior_clock_t)(void *user);

typedef struct {
    const uint8_t *handlers, *code;
    uint32_t handler_count, instruction_count;
    uint32_t track_count;
    vk_gui_node_ref_t root;
    int32_t *states;
    vk_gui_node_ref_t *nodes;
    vk_component_animation_t *tracks;
    vk_component_paint_t *paint;
    vk_behavior_effect_host_t effect_host;
    vk_component_animator_t *animator;
    vk_component_behavior_clock_t clock;
    void *clock_user;
} vk_component_behavior_t;

/** Query the storage required for a version 1 behavior program. */
bool vk_component_behavior_capacity(const uint8_t *program, uint32_t size,
                                    vk_component_behavior_capacity_t *out);

/** Check prospective node and host capability bindings without writing to live storage. */
bool vk_component_behavior_check_bindings(vk_gui_ctx_t *ctx, uint32_t root, const uint8_t *program,
                                         uint32_t size, const vk_behavior_effect_host_t *host);

/** Borrow immutable program bytes and caller-owned storage until unmount.
 * Attach after mounting the GUI tree and attach again after a successful GUI reload. */
bool vk_component_behavior_mount(vk_component_behavior_t *behavior, vk_gui_ctx_t *ctx,
                                 uint32_t root, const uint8_t *program, uint32_t size,
                                 const vk_component_behavior_storage_t *storage);
/** Remove any installed binding entries before releasing a live instance.
 * Session reload and unload already clear the session's binding table. */
void vk_component_behavior_unmount(vk_component_behavior_t *behavior);

/**
 * Populate caller-owned GUI binding entries in program order. After filling them,
 * the host installs its combined table with vk_gui_event_set_bindings().
 * Payload is either absent or a native int32_t. Bindings borrow this instance.
 */
bool vk_component_behavior_bindings(vk_component_behavior_t *behavior,
                                    vk_component_behavior_clock_t clock, void *user,
                                    vk_gui_event_binding_t *out, uint32_t capacity);

bool vk_component_behavior_has_handler(const vk_component_behavior_t *behavior, vk_gui_event_id_t id);

/** Execute a handler for an application event with an optional signed scalar
 * payload. Zero is the default payload. Time comes from the host. */
/* Run an optional compiled commit handler after activation. Dispatch repeats it
 * after a successful event, never for idle ticks or an unpublished candidate. */
#if VK_ENABLE_ASYNC
void vk_component_behavior_pump(vk_component_behavior_t *behavior, vk_gui_ctx_t *ctx, uint32_t now);
/* Attach only when publishing. Prepared replacements may share the Host port. */
bool vk_component_behavior_activate(vk_component_behavior_t *behavior);
void vk_component_behavior_retire(vk_component_behavior_t *behavior);
#endif
bool vk_component_behavior_has_commit(const vk_component_behavior_t *behavior);
bool vk_component_behavior_commit(vk_component_behavior_t *behavior, vk_gui_ctx_t *ctx, uint32_t now_ms);
/* Run the optional application key route. True suppresses normal navigation. */
bool vk_component_behavior_keydown(vk_component_behavior_t *behavior, vk_gui_ctx_t *ctx,
                                   uint32_t key, uint32_t mods, uint32_t now_ms);
bool vk_component_behavior_dispatch(vk_component_behavior_t *behavior, vk_gui_ctx_t *ctx,
                                    vk_gui_event_id_t id, int32_t payload, uint32_t now_ms);

/** Sample animations using the same clock as dispatch. Call before rendering. */
bool vk_component_behavior_tick(vk_component_behavior_t *behavior, vk_gui_ctx_t *ctx, uint32_t now_ms);

#endif
