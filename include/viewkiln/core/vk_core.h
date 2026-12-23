/* Scene lifecycle, geometry, text and invalidation. */
#ifndef VK_GUI_RUNTIME_H
#define VK_GUI_RUNTIME_H

#ifndef VK_ENABLE_FRAME_PLAN
#define VK_ENABLE_FRAME_PLAN 0
#endif

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "viewkiln/backend/vk_backend_draw.h"
#include "viewkiln/asset/vk_blob.h"
#include "viewkiln/core/vk_event_dispatch.h"
#include "viewkiln/core/vk_hooks.h"

#ifndef VK_GUI_MAX_NODE_OVERRIDES
#define VK_GUI_MAX_NODE_OVERRIDES 8
#endif

typedef struct {
    int32_t x, y, w, h;
} vk_gui_rect_t;

/* Test point containment */
static inline bool vk_gui_rect_contains(const vk_gui_rect_t *rect, int32_t x, int32_t y)
{
    return rect != NULL && x >= rect->x && y >= rect->y &&
           (int64_t)x < (int64_t)rect->x + rect->w &&
           (int64_t)y < (int64_t)rect->y + rect->h;
}

typedef struct {
    uint32_t first, count;
    vk_gui_rect_t viewport;
} vk_gui_view_t;

/* Offsets are relative to the compiled layout and apply to the whole subtree.
 * An enabled clip is local to the moved node and clips the node and its descendants. */
typedef struct {
    int16_t offset_x, offset_y;
    int16_t clip_x, clip_y;
    uint16_t clip_width, clip_height;
    bool hidden, clip_enabled;
    bool width_enabled;
    bool height_enabled;
    /* Disable hit testing for this subtree */
    bool hit_disabled;
    int32_t width;
    int32_t height;
} vk_gui_node_properties_t;

typedef struct {
    int32_t offset_x, offset_y;
    bool clip_to_parent;
} vk_gui_children_geometry_t;

typedef struct {
    vk_gui_rect_t bounds, clip;
    bool visible;
    bool width_overridden;
    bool height_overridden;
    bool hit_disabled;          /* Inherited hit exclusion */
} vk_gui_node_geometry_t;

typedef struct {
    uint32_t node;
    vk_gui_node_properties_t properties;
    vk_gui_children_geometry_t children;
} vk_gui_node_override_t;

/* Workspace-backed dynamic glyphs. */
typedef struct {
    int32_t  x;
    int16_t  y;
    uint16_t glyph;
} vk_gui_dyn_glyph_t;

typedef struct {
    uint32_t    slot;
    uint32_t    font_asset;
    uint32_t    glyph_offset;
    uint32_t    count;
    int32_t     width;
    bool        used;
} vk_gui_dyn_t;

typedef struct {
    uint32_t       node;
    uint32_t       type;    /* VK_GUI_ASSET_MASK_A8 or VK_GUI_ASSET_IMAGE */
    uint32_t       w, h, stride;
    const uint8_t *pixels;
    uint32_t       rgba;    /* A8 tint */
    bool           used;
    uint32_t       fmt;     /* Image encoding */
    const uint8_t *alpha;   /* Separate alpha plane */
} vk_gui_asset_override_t;

/* External resource resolver */
typedef const uint8_t *(*vk_resource_resolve_fn)(
    void *user, uint32_t asset_id, uint32_t expected_size, uint32_t *out_size);

typedef struct {
    vk_resource_resolve_fn resolve;
    void                  *user;
} vk_resource_provider_t;

typedef struct {
    int32_t  width;
    int32_t  line_height;
    int32_t  ascent;
    uint32_t glyph_count;
    uint32_t dropped;
} vk_gui_text_metrics_t;

typedef enum {
    VK_GUI_STATE_UNMOUNTED = 0,
    VK_GUI_STATE_MOUNTED,
    VK_GUI_STATE_TRANSITIONING,
} vk_gui_session_state_t;

typedef enum {
    VK_GUI_OK = 0,
    VK_GUI_E_FORMAT, VK_GUI_E_MAGIC, VK_GUI_E_VERSION, VK_GUI_E_TRUNCATED, VK_GUI_E_CRC, VK_GUI_E_TOOMANY,
    VK_GUI_E_SECTION,      /* Invalid section range or alignment */
    VK_GUI_E_REFERENCE,    /* Invalid core reference */
    VK_GUI_E_REENTRANT,    /* Invalid mounted state */
} vk_gui_err_t;

typedef vk_gui_err_t (*vk_gui_extension_audit_t)(const vk_gui_blob_header_t *blob);
typedef void (*vk_gui_error_fn)(void *user, vk_gui_err_t err, uint32_t node_or_slot, uint32_t detail);

enum { VK_GUI_DYN_MAX_DEPTH = 32 };

/* Flat DOD dynamic node slot (zero heap, zero pointers; lives at index node_count + slot). */
typedef struct {
    vk_gui_node_t node;          /* x, y are parent-local for dynamic nodes; subtree = 1 */
    uint32_t parent;             /* static or dynamic parent index */
    uint32_t first_child;        /* first dynamic child index, or VK_GUI_NONE32 */
    uint32_t next_sibling;       /* next dynamic sibling index, or VK_GUI_NONE32 */
    uint32_t prev_sibling;       /* prev dynamic sibling index, or VK_GUI_NONE32 */
    uint32_t generation;         /* incremented on create/destroy for ABA-safe refs */
    bool     used;
} vk_gui_dyn_node_t;

/* Descriptor for creating a single dynamic node at runtime (parent-local coordinates). */
typedef struct {
    uint32_t type;        /* VK_GUI_NODE_VIEW / LABEL / BUTTON / IMAGE */
    uint32_t flags;       /* VK_GUI_NODE_FLAG_* */
    int32_t  x, y;        /* parent-local offset relative to parent origin */
    uint32_t w, h;
    uint32_t visual;      /* compiled visual index or VK_GUI_NONE32 */
    uint32_t state_off;   /* optional compiled STAT record index or VK_GUI_NONE32 */
    uint32_t text;        /* string index or dynamic text slot (when DYNAMIC set) */
    uint32_t glyph_run;
    uint32_t glyph_count;
    uint32_t user_id;
} vk_gui_node_desc_t;

/* Optional per-session layout. A zero viewport uses the compiled reference. */
typedef struct {
    void *memory;
    uint32_t bytes;
    uint16_t width, height;
} vk_gui_layout_t;

static inline bool vk_gui_layout_fits(const vk_gui_blob_header_t *h,const vk_gui_layout_t *layout)
{
    if(!layout->width && !layout->height) return true;
    return vk_gui_supports_viewport(h,layout->width,layout->height) &&
        (!h->flags || (layout->memory && !((uintptr_t)layout->memory & 3u) &&
                       layout->bytes>=vk_gui_layout_bytes(h)));
}

/* Caller-owned buffers. Capacity zero opts out of the corresponding storage. */
typedef struct {
    vk_gui_dyn_t *text;
    vk_gui_dyn_glyph_t *dyn_glyphs;
    vk_gui_node_override_t *overrides;
    vk_gui_asset_override_t *asset_overrides;
    /* Optional repaint list. When omitted the session reports every region dirty. */
    vk_gui_rect_t *repaint;
    vk_gui_dyn_node_t *dyn_nodes;
    uint32_t text_count;
    uint32_t dyn_glyph_capacity;
    uint32_t override_capacity;
    uint32_t asset_override_capacity;
    uint32_t repaint_capacity;
    uint32_t dyn_node_capacity;
    vk_gui_layout_t layout;
} vk_gui_storage_t;

typedef struct vk_gui_ctx {
    const vk_gui_blob_header_t *h;
    const vk_gui_asset_t       *assets;
    const vk_gui_glyph_t       *glyphs;
    const vk_gui_glyph_run_t   *runs;
    const vk_gui_node_t        *nodes;
    const vk_gui_visual_t      *visuals;
    const vk_gui_hit_t         *hits;

    uint32_t glyph_count;
    bool     dirty;
    vk_gui_err_t last_error;       /* Latest runtime diagnostic */
    vk_gui_error_fn on_error;
    void *error_user;
    const vk_gui_event_binding_t *event_bindings;
    size_t event_binding_count;
    vk_gui_hook_listener_t *lifecycle;

    vk_gui_storage_t storage;
    uint32_t dyn_glyph_used;
    uint32_t dyn_node_count;
    uint32_t override_count;
    uint32_t revision;
    vk_gui_session_state_t state;
    vk_gui_extension_audit_t extension_audit;

    /* Repaint accumulation (see vk_gui_repaint_*). */
    uint32_t repaint_count;
    bool repaint_full;              /* whole view dirty, or list overflowed */

    /* External asset resolver (Port 3, preserved across session reload). */
    vk_resource_provider_t resource_provider;
#if VK_ENABLE_FRAME_PLAN
    const uint8_t *subtree_index;
    uint32_t indexed_nodes;
    struct vk_render_frame *frame; /* Borrowed only during synchronous rendering. */
#endif
} vk_gui_ctx_t;

/* Use the immutable string directory and glyph array directly. */
static inline const vk_gui_str_t *vk_gui_strings(const vk_gui_ctx_t *ctx)
{
    return (const vk_gui_str_t *)((const uint8_t *)ctx->h+ctx->h->sec[VK_GUI_SEC_STRINGS].off);
}

static inline uint32_t vk_gui_width(const vk_gui_ctx_t *ctx)
{
    return ctx->storage.layout.width ? ctx->storage.layout.width : ctx->h->screen_w;
}
static inline uint32_t vk_gui_height(const vk_gui_ctx_t *ctx)
{
    return ctx->storage.layout.height ? ctx->storage.layout.height : ctx->h->screen_h;
}

typedef struct {
    const vk_gui_ctx_t *session;
    uint32_t revision, index, generation;
} vk_gui_node_ref_t;

/** Zero-initialize the session before first use. Keep the same object through unload
 * and remount so that references from earlier mounts stay invalid.
 * A mounted session can be replaced. Failed validation leaves it intact.
 * Blob memory must be 4-byte aligned and remain immutable for the mount lifetime. */
vk_gui_err_t vk_gui_session_init(vk_gui_ctx_t *ctx, const uint8_t *blob, uint32_t size);
/** Mount with optional mutable buffers, borrowed until session re-init.
 * The descriptor is copied and the supplied buffers are initialized. */
vk_gui_err_t vk_gui_session_init_with_storage(vk_gui_ctx_t *ctx, const uint8_t *blob, uint32_t size,
                              const vk_gui_storage_t *storage);
/** After the core audit, validate caller-defined sections on every mount and reload. */
vk_gui_err_t vk_gui_session_init_with_audit(vk_gui_ctx_t *ctx, const uint8_t *blob, uint32_t size,
                              const vk_gui_storage_t *storage, vk_gui_extension_audit_t audit);
vk_gui_session_state_t vk_gui_session_state(const vk_gui_ctx_t *ctx);

/* Replace the mounted scene */
vk_gui_err_t vk_gui_session_reload(vk_gui_ctx_t *ctx, const uint8_t *blob, uint32_t size);

/* Replace the scene and storage */
vk_gui_err_t vk_gui_session_reload_with_storage(vk_gui_ctx_t *ctx, const uint8_t *blob, uint32_t size,
                                                const vk_gui_storage_t *storage);

/* Unload and notify lifecycle listeners */
void vk_gui_session_unload(vk_gui_ctx_t *ctx);

/* Validate structure on mount */
vk_gui_err_t vk_gui_blob_validate(const uint8_t *blob, uint32_t size);

/* Validate core references */
vk_gui_err_t vk_gui_blob_audit(const uint8_t *blob, uint32_t size);

/* Write a text slot */
uint32_t vk_gui_set_text(vk_gui_ctx_t *ctx, uint32_t slot, const char *str);
/* Compiled single-owner slot. Node index and slot must match. */
bool vk_gui_set_node_text(vk_gui_ctx_t *ctx, uint32_t node, uint32_t slot, const char *utf8);
/* Fit dynamic text to a width */
uint32_t vk_gui_set_text_ellipsis(vk_gui_ctx_t *ctx, uint32_t slot, const char *str, int32_t max_width);
/* Set multiline text */
uint32_t vk_gui_set_text_multiline(vk_gui_ctx_t *ctx, uint32_t slot, const char *str,
                                   int32_t max_width, int32_t max_height);
/* Query rendered slot dimensions */
int32_t vk_gui_text_slot_width(const vk_gui_ctx_t *ctx, uint32_t slot);

/* Measure UTF-8 text */
bool vk_gui_text_measure(const vk_gui_ctx_t *ctx, uint32_t font_asset, const char *utf8,
                         vk_gui_text_metrics_t *out);

bool vk_gui_utf8_valid(const char *text);
/* Start offsets for visual rows, including any terminating LF. */
uint32_t vk_gui_text_rows(const vk_gui_ctx_t *ctx, uint32_t font, const char *text,
                          int32_t width, uint32_t *starts, uint32_t capacity);
/* Map a byte offset to a pixel position */
int32_t vk_gui_text_caret_x(const vk_gui_ctx_t *ctx, uint32_t font_asset,
                            const char *utf8, uint32_t byte_offset);

/* Map local X to a byte offset */
uint32_t vk_gui_text_hit_index(const vk_gui_ctx_t *ctx, uint32_t font_asset,
                               const char *utf8, int32_t local_x);

/* Latest diagnostic */
vk_gui_err_t vk_gui_last_error(const vk_gui_ctx_t *ctx);

/* Clear the diagnostic */
void vk_gui_clear_error(vk_gui_ctx_t *ctx);

/* Set the diagnostic callback */
void vk_gui_set_error_handler(vk_gui_ctx_t *ctx, vk_gui_error_fn fn, void *user);

/* Record the latest failure */
void vk_gui_report_error(vk_gui_ctx_t *ctx, vk_gui_err_t err, uint32_t node_or_slot, uint32_t detail);

/* Read-only asset access */
const uint8_t *vk_gui_asset_data(const vk_gui_ctx_t *ctx, uint32_t asset_idx, uint32_t *out_size);
void vk_gui_set_resource_provider(vk_gui_ctx_t *ctx, const vk_resource_provider_t *provider);
uint32_t vk_gui_external_asset_count(const vk_gui_ctx_t *ctx);
bool vk_gui_external_asset_info(const vk_gui_ctx_t *ctx, uint32_t index,
                                uint32_t *out_id, uint32_t *out_size, uint32_t *out_flags);
bool vk_gui_asset_set_override(vk_gui_ctx_t *ctx, uint32_t node, const vk_gui_asset_override_t *desc);
bool vk_gui_asset_clear_override(vk_gui_ctx_t *ctx, uint32_t node);
const vk_gui_asset_override_t *vk_gui_asset_get_override(const vk_gui_ctx_t *ctx, uint32_t node);

/* Invalidation */

/* Coalesce intersecting or adjacent regions */
void vk_gui_repaint_add(vk_gui_ctx_t *ctx, const vk_gui_rect_t *rect);

/* Invalidate the subtree */
void vk_gui_repaint_node(vk_gui_ctx_t *ctx, uint32_t node);

/* Request a full repaint */
void vk_gui_repaint_all(vk_gui_ctx_t *ctx);

/* Pending region count */
uint32_t vk_gui_repaint_count(const vk_gui_ctx_t *ctx);

/* Read one pending region */
bool vk_gui_repaint_get(const vk_gui_ctx_t *ctx, uint32_t index, vk_gui_rect_t *out);

/* Test for damage in a rectangle */
bool vk_gui_repaint_intersects(const vk_gui_ctx_t *ctx, const vk_gui_rect_t *rect);

/* Clear after successful presentation */
void vk_gui_repaint_clear(vk_gui_ctx_t *ctx);

/* Check the full repaint flag */
bool vk_gui_repaint_is_full(const vk_gui_ctx_t *ctx);

/* Scene queries */

/* Find by data-id */
uint32_t vk_gui_node_by_uid(const vk_gui_ctx_t *ctx, uint32_t uid);

/** First matching UID within the root and its descendants, or VK_GUI_NONE32. */
uint32_t vk_gui_node_by_uid_in(const vk_gui_ctx_t *ctx, uint32_t root, uint32_t uid);
/** Indices are valid only for one mount. Use a reference when keeping one across calls.
 * A failed reload preserves references. A successful mount, reload or unload invalidates them. */
vk_gui_node_ref_t vk_gui_node_ref(const vk_gui_ctx_t *ctx, uint32_t node);
uint32_t vk_gui_node_resolve(const vk_gui_ctx_t *ctx, vk_gui_node_ref_t reference);

/* Preorder subtree range */
bool vk_gui_node_subtree_range(const vk_gui_ctx_t *ctx, uint32_t node, uint32_t *first, uint32_t *count);

/* Find the parent from preorder spans */
uint32_t vk_gui_node_parent(const vk_gui_ctx_t *ctx, uint32_t node);
/* Layout and paint must agree on the scope of a reflow. */
uint32_t vk_gui_reflow_root(const vk_gui_ctx_t *ctx, uint32_t node);
void     vk_gui_reflow_from(vk_gui_ctx_t *ctx, uint32_t root);
void vk_gui_reflow_ancestors(vk_gui_ctx_t *ctx, uint32_t node);

/** Stable identity and immutable reference record, or live dynamic node. */
const vk_gui_node_t *vk_gui_node_get(const vk_gui_ctx_t *ctx, uint32_t node);
/* Resolve the mount-time base box and glyphs, before property overrides.
 * The returned pointer may alias scratch. It is valid only for its lifetime.
 * Use vk_gui_node_get_geometry_in for final clipping and interaction. */
static inline const vk_gui_node_t *vk_gui_node_layout(const vk_gui_ctx_t *ctx, uint32_t node,
                                                       vk_gui_node_t *scratch)
{
    const vk_gui_node_t *n=vk_gui_node_get(ctx,node);
#if defined(VK_FIXED_WORKSPACE) && VK_FIXED_WORKSPACE && !UI_HOST_VIEWPORT
    (void)scratch;
#else
    if(n && node<ctx->h->node_count && ctx->h->flags && ctx->storage.layout.width) {
        const vk_gui_layout_box_t *box=(const vk_gui_layout_box_t *)ctx->storage.layout.memory+node;
        *scratch=*n;
        scratch->x=box->x; scratch->y=box->y;
        scratch->w=(uint32_t)box->w; scratch->h=(uint32_t)box->h;
        scratch->glyph_run=box->first; scratch->glyph_count=box->count;
        return scratch;
    }
#endif
    return n;
}
bool vk_gui_node_is_dynamic(const vk_gui_ctx_t *ctx, uint32_t node);
uint32_t vk_gui_node_capacity(const vk_gui_ctx_t *ctx);
uint32_t vk_gui_node_dynamic_count(const vk_gui_ctx_t *ctx);
bool vk_gui_node_is_descendant(const vk_gui_ctx_t *ctx, uint32_t root, uint32_t node);
#if VK_ENABLE_FRAME_PLAN
/* Optional fast-memory copy of short static spans for slow asset mappings.
 * Supply one byte per static node, retained until detach, unload or reload. */
static inline bool vk_gui_index_subtrees(vk_gui_ctx_t *ctx, uint8_t *storage, size_t bytes)
{
    if(!ctx || !ctx->h || ctx->frame) return false;
    ctx->indexed_nodes = 0;
    ctx->subtree_index = NULL;
    if(!storage || bytes < ctx->h->node_count) return false;
    uint32_t count = ctx->h->node_count;
    for(uint32_t i = 0; i < count; i++) {
        uint32_t span = ctx->nodes[i].subtree;
        storage[i] = span <= UINT8_MAX ? (uint8_t)span : 0;
    }
    ctx->indexed_nodes = count;
    ctx->subtree_index = storage;
    return true;
}

static inline uint32_t vk_gui_static_span(const vk_gui_ctx_t *ctx, uint32_t i)
{
    if(i < ctx->indexed_nodes && ctx->subtree_index[i]) return ctx->subtree_index[i];
    return ctx->nodes[i].subtree;
}
#endif
/** Node or ancestor has hidden set. Independent of clipping, opacity and hit policy. */
bool vk_gui_node_is_hidden(const vk_gui_ctx_t *ctx, uint32_t node);
uint32_t vk_gui_node_first_child(const vk_gui_ctx_t *ctx, uint32_t parent);
uint32_t vk_gui_node_next_sibling(const vk_gui_ctx_t *ctx, uint32_t node);

/** Runtime dynamic node pool mutations (zero malloc, ABA-safe, Reconciler-aligned). */
uint32_t vk_gui_node_create(vk_gui_ctx_t *ctx, uint32_t parent, uint32_t before_sibling,
                            const vk_gui_node_desc_t *desc);
uint32_t vk_gui_node_clone_subtree(vk_gui_ctx_t *ctx, uint32_t parent, uint32_t before_sibling,
                                   uint32_t template_root, int32_t local_x, int32_t local_y,
                                   uint32_t user_id_offset);
bool vk_gui_node_destroy(vk_gui_ctx_t *ctx, uint32_t node);
bool vk_gui_node_set_rect(vk_gui_ctx_t *ctx, uint32_t node,
                          int32_t local_x, int32_t local_y, uint32_t w, uint32_t h);
bool vk_gui_node_set_visual(vk_gui_ctx_t *ctx, uint32_t node, uint32_t visual);
bool vk_gui_node_set_flags(vk_gui_ctx_t *ctx, uint32_t node, uint32_t flags);
bool vk_gui_node_set_text_slot(vk_gui_ctx_t *ctx, uint32_t node, uint32_t slot, bool is_dynamic);
bool vk_gui_node_reparent(vk_gui_ctx_t *ctx, uint32_t node,
                          uint32_t new_parent, uint32_t before_sibling);

/** Read or replace a node's properties. NULL resets properties to their defaults.
 * Returns false for an invalid node or exhausted override storage. */
bool vk_gui_node_get_properties(const vk_gui_ctx_t *ctx, uint32_t node, vk_gui_node_properties_t *out);
bool vk_gui_node_set_properties(vk_gui_ctx_t *ctx, uint32_t node, const vk_gui_node_properties_t *properties);
/** Translate descendants only and optionally clip them to the node's bounds.
 * NULL restores descendant geometry. Node properties are independent. */
bool vk_gui_node_set_children_geometry(vk_gui_ctx_t *ctx, uint32_t node,
                                        const vk_gui_children_geometry_t *geometry);

/** Coordinates and clip in the supplied viewport, including ancestor offsets. */
bool vk_gui_node_get_geometry_in(const vk_gui_ctx_t *ctx, uint32_t node, const vk_gui_rect_t *viewport,
                             vk_gui_node_geometry_t *out);

typedef uint32_t (*vk_gui_visual_selector_t)(const vk_gui_ctx_t *ctx, uint32_t node, void *user);
typedef bool (*vk_gui_hit_visitor_t)(uint32_t node, uint32_t order, void *user);

/** Returns the visual index directly declared on a mounted node. */
uint32_t vk_gui_node_base_visual(const vk_gui_ctx_t *ctx, uint32_t node, void *user);

/** Render the explicit view using the caller's visual selector.
 * VK_GUI_NONE32 from the selector skips the node. The view does not clear/present.
 * Selectors and visitors must leave the mounted blob and traversal state valid. */
bool vk_gui_render_view(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view,
                    const vk_draw_target_t *target,
                    vk_gui_visual_selector_t select_visual, void *user);

/** Optionally override the compiled dynamic-text alignment for this render pass. */
enum {
    VK_GUI_TEXT_ALIGN_LEFT = 0,
    VK_GUI_TEXT_ALIGN_CENTER = 1,
    VK_GUI_TEXT_ALIGN_RIGHT = 2
};
typedef uint32_t (*vk_gui_text_align_selector_t)(const vk_gui_ctx_t *ctx, uint32_t node,
                                                uint32_t compiled_align, void *user);
bool vk_gui_render_view_with_text_alignment(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view,
                    const vk_draw_target_t *target,
                    vk_gui_visual_selector_t select_visual, vk_gui_text_align_selector_t select_align,
                    void *user);

enum { VK_GUI_PAINT_BACKGROUND = 1u, VK_GUI_PAINT_BORDER = 2u };
/** Draw immediately after clip setup. Return the base paint passes already handled. */
typedef uint8_t (*vk_gui_paint_fn)(const vk_gui_ctx_t *ctx, uint32_t node,
                                  const vk_gui_node_geometry_t *geometry,
                                  const vk_gui_visual_t *visual, void *user);

/* Override a node before drawing */
enum {
    VK_GUI_PATCH_BG_COLOR          = 1u << 0,
    VK_GUI_PATCH_BORDER_COLOR      = 1u << 1,
    VK_GUI_PATCH_TEXT_COLOR        = 1u << 2,
    VK_GUI_PATCH_OPACITY           = 1u << 3,
    VK_GUI_PATCH_BG_COLOR_2        = 1u << 4,
    VK_GUI_PATCH_GRAD_ANGLE        = 1u << 5,
    VK_GUI_PATCH_BORDER_COLOR_2    = 1u << 6,
    VK_GUI_PATCH_BORDER_GRAD_ANGLE = 1u << 7,
};
typedef struct {
    uint32_t flags;
    uint32_t bg_color, border_color, text_color;
    uint32_t bg_color_2, border_color_2;
    int32_t  grad_angle, border_grad_angle;
    int16_t rotate_x, rotate_y;
    uint8_t  opacity;              /* Opacity from 0 to 255 */
} vk_gui_node_patch_t;

/** Return true when a patch was applied. The renderer works on a copy of the visual. */
typedef bool (*vk_gui_patch_fn)(const vk_gui_ctx_t *ctx, uint32_t node,
                                vk_gui_node_patch_t *patch, void *user);

struct vk_gui_render_options;
/** Optional subtree interceptor (e.g., offscreen compositing). Return true to skip default draw of node..subtree. */
typedef bool (*vk_gui_subtree_fn)(const vk_gui_ctx_t *ctx, uint32_t node,
                                  const vk_gui_node_geometry_t *geometry,
                                  const struct vk_gui_render_options *options,
                                  void *user);

typedef struct vk_gui_render_options {
    vk_gui_visual_selector_t select_visual;
    vk_gui_text_align_selector_t select_text_align;
    void *visual_user;
    vk_gui_paint_fn paint;
    void *paint_user;
    vk_gui_patch_fn patch;
    void *patch_user;
    vk_gui_subtree_fn render_subtree;
    void *subtree_user;
    const vk_draw_target_t *target;
} vk_gui_render_options_t;

bool vk_gui_render_view_with_options(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view,
                                     const vk_gui_render_options_t *options);

typedef struct {
    vk_gui_view_t view;
    bool modal;
} vk_gui_layer_t;

/* Paint views back to front */
bool vk_gui_render_layers_with_options(const vk_gui_ctx_t *ctx, const vk_gui_layer_t *layers,
                                       uint32_t layer_count, const vk_gui_render_options_t *options);

typedef bool (*vk_gui_hit_map_point_t)(const vk_gui_ctx_t *ctx, uint32_t node,
                                       int32_t screen_x, int32_t screen_y,
                                       int32_t *local_x, int32_t *local_y, void *user);

typedef struct {
    vk_gui_hit_map_point_t map_point;
    void *map_user;
} vk_gui_hit_options_t;

/** Visit baked hit candidates in table order. The visitor returns false to stop.
 * Filtering disabled nodes, choosing the winner and routing are caller policies. */
bool vk_gui_visit_hits(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view, int32_t x, int32_t y,
                   vk_gui_hit_visitor_t visit, void *user);
bool vk_gui_visit_hits_with_options(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view,
                                    int32_t x, int32_t y, const vk_gui_hit_options_t *options,
                                    vk_gui_hit_visitor_t visit, void *user);
/* Hit test front to back */
bool vk_gui_hit_layers_visit(const vk_gui_ctx_t *ctx, const vk_gui_layer_t *layers,
                             uint32_t layer_count, int32_t x, int32_t y,
                             const vk_gui_hit_options_t *options,
                             vk_gui_hit_visitor_t visit, void *user);

/* Focus traversal */
bool vk_gui_node_is_focusable(const vk_gui_ctx_t *ctx, uint32_t node, const vk_gui_rect_t *viewport);
uint32_t vk_gui_scene_next_focusable(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view,
                                     uint32_t current, int32_t direction);

/* Look up a string */
const char *vk_gui_string(const vk_gui_ctx_t *ctx, uint32_t str_index);

#endif /* VK_GUI_RUNTIME_H */
