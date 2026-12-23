#ifndef VK_GUI_DISPATCH_H
#define VK_GUI_DISPATCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct vk_gui_ctx;

typedef uint32_t vk_gui_event_id_t;
typedef void (*vk_gui_event_handler_t)(struct vk_gui_ctx *ctx, uint32_t target,
                                   vk_gui_event_id_t id, const void *data,
                                   size_t size, void *user);

typedef struct {
    uint32_t target;
    vk_gui_event_id_t id;
    vk_gui_event_handler_t handle;
    void *user;
} vk_gui_event_binding_t;

/** Borrow a table until replaced or until the next successful blob reload.
 * Targets are node indexes in the mounted blob. NULL clears the table. */
void vk_gui_event_set_bindings(struct vk_gui_ctx *ctx, const vk_gui_event_binding_t *bindings,
                           size_t count);

/** Synchronously invoke the first matching binding. The producer defines the
 * payload and keeps it alive until dispatch returns. Returns true if handled. */
bool vk_gui_event_dispatch(struct vk_gui_ctx *ctx, uint32_t target, vk_gui_event_id_t id,
                 const void *data, size_t size);

#endif
