/* Arm-2D targets with caller-owned storage. */
#ifndef VK_BACKEND_ARM2D_H
#define VK_BACKEND_ARM2D_H

#include <stdint.h>
#include <stdbool.h>
#include "viewkiln/backend/vk_backend_platform.h"

/* Flush a completed band. */
typedef void (*vk_arm2d_flush_fn)(void *user, int32_t x, int32_t y, int32_t w, int32_t h,
                                  const uint16_t *pixels);

typedef struct {
    uint16_t *buf;                /* Band or framebuffer storage */
    int32_t w, h;                 /* Logical dimensions */
    int32_t cur_w, cur_h;         /* Active target dimensions */
    int32_t band_h;               /* Maximum rows per band */
    int32_t band_y;               /* First display row */
    int32_t clip_x, clip_y, clip_w, clip_h; /* Target-local clip */
    bool pfb;                     /* Band mode */
    bool clip_empty;              /* Empty clip */
    vk_arm2d_flush_fn flush;
    void *flush_user;
    vk_backend_region_repaint_fn repaint;
    void *repaint_user;
} vk_arm2d_target_t;

/* Initialize with a reusable band. */
bool vk_arm2d_target_init_pfb(vk_arm2d_target_t *t, int32_t screen_w, int32_t screen_h,
                              uint16_t *band_buf, int32_t band_h,
                              vk_arm2d_flush_fn flush, void *flush_user);

/* Provide width times height pixels. */
bool vk_arm2d_target_init_fb(vk_arm2d_target_t *t, uint16_t *fb, int32_t w, int32_t h);

/* Optional damage query for skipping clean bands. */
void vk_arm2d_target_set_repaint_query(vk_arm2d_target_t *t,
                                       vk_backend_region_repaint_fn fn, void *user);

/* Borrow the draw interface. */
vk_draw_target_t vk_arm2d_target_draw(vk_arm2d_target_t *t);

/* Target lifecycle */
bool vk_arm2d_target_render_frame(vk_arm2d_target_t *t,
                                  vk_backend_render_frame_fn render, void *user);

#endif /* VK_BACKEND_ARM2D_H */
