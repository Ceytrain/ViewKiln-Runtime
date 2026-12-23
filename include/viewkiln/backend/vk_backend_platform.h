#ifndef VK_BACKEND_PLATFORM_H
#define VK_BACKEND_PLATFORM_H

#include "viewkiln/backend/vk_backend_draw.h"
#include "viewkiln/backend/vk_backend_events.h"

typedef void (*vk_backend_render_frame_fn)(void *user);
typedef bool (*vk_backend_region_repaint_fn)(void *user, int32_t x, int32_t y, int32_t w, int32_t h);

/** Opaque multi-instance PC/test platform adapter (zero file-scope globals). */
typedef struct vk_platform vk_platform_t;

/** Create an instance with window/framebuffer (title may be ignored headless). NULL on failure. */
vk_platform_t *vk_platform_create(int32_t w, int32_t h, const char *title);

/** Idempotently destroy platform instance and free owned resources. */
void vk_platform_destroy(vk_platform_t *plat);

/** Polymorphic draw target bound to this platform framebuffer. */
vk_draw_target_t vk_platform_target(vk_platform_t *plat);

/** Read-only RGB565 framebuffer pointer for tests/screenshots. */
const uint16_t *vk_platform_fb(const vk_platform_t *plat, int32_t *w, int32_t *h);

/** Present framebuffer to screen (no-op headless). */
void vk_platform_present(vk_platform_t *plat);

/** Non-blocking event poll. Returns false when queue is empty. */
bool vk_platform_poll(vk_platform_t *plat, vk_backend_event_t *ev);

/** Sleep for ms milliseconds (may be no-op headless). */
void vk_platform_delay(vk_platform_t *plat, uint32_t ms);

/** Optional PFB / frame-driven rendering support. */
void vk_platform_set_frame_callback(vk_platform_t *plat, vk_backend_render_frame_fn fn, void *user);
bool vk_platform_frame(vk_platform_t *plat);
void vk_platform_set_pfb(vk_platform_t *plat, bool enable);
bool vk_platform_is_pfb(const vk_platform_t *plat);
void vk_platform_set_repaint_query(vk_platform_t *plat, vk_backend_region_repaint_fn fn, void *user);

#endif
