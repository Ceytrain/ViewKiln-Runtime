#ifndef VK_GUI_HOOKS_H
#define VK_GUI_HOOKS_H

#include <stdint.h>

struct vk_gui_ctx;

typedef struct vk_gui_hook_listener vk_gui_hook_listener_t;
struct vk_gui_hook_listener {
    void (*leaving)(struct vk_gui_ctx *ctx, uint32_t first, uint32_t count, void *user);
    void *user;
    vk_gui_hook_listener_t *next;
    void (*mounted)(struct vk_gui_ctx *ctx, void *user);
};

/**
 * Borrow one listener until unsubscribe, unload or re-init. Reload keeps listeners
 * and calls mounted after publishing the new tree. Callbacks may dispatch events
 * and update properties. Defer subscription changes and session replacement.
 */
void vk_gui_hook_subscribe(struct vk_gui_ctx *ctx, vk_gui_hook_listener_t *listener);
void vk_gui_hook_unsubscribe(struct vk_gui_ctx *ctx, vk_gui_hook_listener_t *listener);

/** Notify before a range of nodes leaves the active scene. The old nodes and
 * their bindings remain usable during notification. */
void vk_gui_hook_nodes_leaving(struct vk_gui_ctx *ctx, uint32_t first, uint32_t count);

#endif
