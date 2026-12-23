#ifndef VK_BACKEND_EFFECTS_H
#define VK_BACKEND_EFFECTS_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "viewkiln/backend/vk_backend_draw.h"

typedef struct { int32_t x, y, w, h; } vk_backend_rect_t;
typedef struct { uint16_t top_left, top_right, bottom_right, bottom_left; } vk_backend_corners_t;
typedef struct { vk_backend_rect_t bounds, clip; vk_backend_corners_t corners; } vk_backend_shape_t;

typedef struct {
    vk_backend_shape_t shape;
    uint32_t rgba, border_rgba;
    uint16_t border_width;
    uint8_t opacity;
    bool fill;
} vk_backend_round_rect_t;

typedef struct {
    vk_backend_shape_t shape;
    uint32_t rgba;
    int16_t offset_x, offset_y, spread;
    uint16_t softness;
    uint8_t opacity;
    vk_backend_rect_t occluder; /* optional opaque inner rect overwritten by caller (w<=0 disables) */
} vk_backend_shadow_t;

typedef struct { vk_backend_shape_t shape; uint16_t radius; } vk_backend_blur_t;

/** Caller-owned reusable offscreen layer surface (RGB565 + A8 coverage, zero malloc). */
typedef struct {
    uint16_t *pixels;
    uint8_t  *alpha;
    size_t    pixel_capacity;
} vk_backend_layer_surface_t;

/** 2D affine & group-opacity subtree composite command (pure integer fixed-point). */
typedef struct {
    const uint16_t   *pixels;
    const uint8_t    *alpha;
    int32_t           src_x, src_y, src_w, src_h;
    int32_t           pivot_x2, pivot_y2; /* transform pivot * 2 (exact half-pixel center) */
    int16_t           scale_x, scale_y;   /* 1000 = 1.0x (0..4096) */
    int32_t           rotate_decideg;     /* 0.1 deg (-36000..36000), clockwise */
    uint8_t           opacity;            /* group opacity 0..255 */
    vk_backend_rect_t clip;               /* destination clip rect */
} vk_backend_layer_blit_t;

/** Explicit-instance offscreen draw target backed by a caller-owned layer surface. */
typedef struct {
    uint16_t *pixels;
    uint8_t  *alpha;
    int32_t   ox, oy, w, h;
    int32_t   clip_x, clip_y, clip_w, clip_h;
    bool      clip_empty;
} vk_layer_target_t;

/** Software backdrop filter for a full RGB565 surface. Pixels and scratch must be
 * disjoint. Scratch holds the clipped output width times its height plus vertical
 * halo (at most radius rows above and below). */
typedef struct {
    uint16_t *pixels, *scratch;
    int32_t width, height, stride;
    size_t scratch_pixels;
} vk_backend_blur_surface_t;

/** Accelerators are optional. Return false before changing the target to use software.
 * Honor the supplied clip, draw order, and the pixel coverage contract. Consume the
 * borrowed command before returning or copy it to an ordered backend queue. */
typedef struct {
    void *user;
    bool (*round_rect)(void *user, const vk_backend_round_rect_t *request);
    /* Outer shadow: exclude the original rounded shape even for transparent
       fills. Return false to delegate unsupported masks to software. */
    bool (*shadow)(void *user, const vk_backend_shadow_t *request);
    bool (*backdrop_blur)(void *user, const vk_backend_blur_t *request);
    bool (*blit_layer)(void *user, const vk_backend_layer_blit_t *request);
    /** Optional fallback. The surface must reflect earlier draws before CPU access. */
    vk_backend_blur_surface_t *backdrop_surface;
    /** Optional reusable offscreen surface for 2D scale/rotate/group-opacity compositing. */
    vk_backend_layer_surface_t *layer_surface;
    /* Optional smaller low-latency scratch layer (e.g. internal SRAM) tried before layer_surface */
    vk_backend_layer_surface_t *fast_layer_surface;
} vk_backend_effects_t;

/** Explicit-target rounded boxes, shadows, and backdrop blur (NULL/empty target is ignored). */
void vk_backend_draw_round_rect_to(const vk_draw_target_t *target,
                                   const vk_backend_effects_t *effects,
                                   const vk_backend_round_rect_t *request);
void vk_backend_draw_shadow_to(const vk_draw_target_t *target,
                               const vk_backend_effects_t *effects,
                               const vk_backend_shadow_t *request);
bool vk_backend_draw_backdrop_blur_to(const vk_draw_target_t *target,
                                      const vk_backend_effects_t *effects,
                                      const vk_backend_blur_t *request);

/** Can also be used as a standalone backdrop_blur callback. */
bool vk_backend_software_backdrop_blur(void *user, const vk_backend_blur_t *request);
/** Seed a fresh isolated layer without modifying its parent. */
bool vk_backend_layer_backdrop(const vk_backend_blur_surface_t *surface,
                               const vk_backend_blur_t *request, vk_layer_target_t *layer);

/** Initialize an offscreen layer target covering screen rect [origin_x, origin_y, w, h). */
bool vk_backend_layer_target_init(vk_layer_target_t *layer,
                                  vk_backend_layer_surface_t *surface,
                                  int32_t origin_x, int32_t origin_y,
                                  int32_t w, int32_t h);

/** Return a polymorphic vk_draw_target_t backed by an initialized vk_layer_target_t. */
vk_draw_target_t vk_backend_layer_target_draw(vk_layer_target_t *layer);

/** One synchronous subtree draw. Set blit geometry, transform and opacity before
 * begin. The returned target and any borrowed planes expire at end. Pass NULL
 * for assets unless the entire range is immutable until end and no further
 * processing (e.g. rounded clipping) needs the scratch pixels. */
typedef struct {
    vk_layer_target_t layer;
    vk_backend_layer_blit_t blit;
    const void *assets;
    size_t asset_bytes;
} vk_backend_layer_pass_t;

vk_draw_target_t vk_backend_layer_pass_begin(vk_backend_layer_pass_t *pass,
                                            const vk_backend_effects_t *effects,
                                            const void *assets, size_t asset_bytes);
void vk_backend_layer_pass_end(vk_backend_layer_pass_t *pass, const vk_draw_target_t *target,
                               const vk_backend_effects_t *effects);

/** Compute conservative screen-space integer AABB of src after scale & rotation around pivot/2. */
bool vk_backend_transform_bounds(vk_backend_rect_t src, int32_t pivot_x2, int32_t pivot_y2,
                                 int16_t scale_x, int16_t scale_y, int32_t rotate_decideg,
                                 vk_backend_rect_t *out);

/** Inverse-map a screen point (x, y) back into pre-transform space around pivot/2. */
bool vk_backend_transform_inv_point(int32_t x, int32_t y, int32_t pivot_x2, int32_t pivot_y2,
                                    int16_t scale_x, int16_t scale_y, int32_t rotate_decideg,
                                    int32_t *out_x, int32_t *out_y);

/** Modulate an offscreen layer's alpha[] mask to clip its contents against a rounded box. */
void vk_backend_layer_apply_round_clip(vk_layer_target_t *layer, vk_backend_rect_t clip_rect,
                                       vk_backend_corners_t corners);

/** Composite an offscreen layer onto target with optional hardware hook or software bilinear affine. */
void vk_backend_draw_layer_to(const vk_draw_target_t *target,
                              const vk_backend_effects_t *effects,
                              const vk_backend_layer_blit_t *request);

#endif
