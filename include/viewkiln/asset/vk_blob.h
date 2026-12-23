/* Little-endian wire layout. Match protocol/schemas/uib1.json byte for byte. Slots 7 and 8 belong to policy. */
#ifndef VK_GUI_BLOB_H
#define VK_GUI_BLOB_H

#include <stdint.h>
#include <stddef.h>
#include "viewkiln/asset/vk_geom3d.h"

#define VK_GUI_MAGIC        0x31554B56u   /* "VKU1" */
#define VK_GUI_MAJOR        0
#define VK_GUI_MINOR        4      /* v4 images use BGRA byte order. */
#define VK_GUI_HEADER_SIZE  136
#define VK_GUI_SECTION_COUNT 9   /* Core reads slots 0 through 6. */

/* Core sections */
enum {
    VK_GUI_SEC_STRINGS = 0,
    VK_GUI_SEC_ASSETS  = 1,
    VK_GUI_SEC_GLYPHS  = 2,
    VK_GUI_SEC_RUNS    = 3,
    VK_GUI_SEC_NODES   = 4,
    VK_GUI_SEC_VISUALS = 5,
    VK_GUI_SEC_HITS    = 6,
};

/* Asset kind is independent of encoding and storage. */
enum {
    VK_GUI_ASSET_MASK_A8        = 0,  /* Single-channel mask */
    VK_GUI_ASSET_MASK           = 0,
    VK_GUI_ASSET_IMAGE_BGRA8888 = 1,  /* Color image */
    VK_GUI_ASSET_IMAGE          = 1,
    VK_GUI_ASSET_FONT           = 2,
    VK_GUI_ASSET_NINEPATCH      = 3,
    VK_GUI_ASSET_NINEPATCH_RING = 4,
    VK_GUI_ASSET_GRADIENT       = 5,
    VK_GUI_ASSET_SPRITE_SEQ     = 6,  /* Reserved for animation */
};

/* Zero flags preserve legacy defaults. */
enum {
    VK_GUI_ASSET_FMT_MASK           = 0x0Fu,     /* Encoding in bits 0 to 3 */
    VK_GUI_ASSET_FLAG_EXTERNAL      = 1u << 4,   /* External storage */
    VK_GUI_ASSET_FLAG_PREMULTIPLIED = 1u << 5,   /* Premultiplied alpha */
};

/* Image encodings */
enum {
    VK_GUI_IMG_FMT_BGRA8888 = 0,  /* Default, 4 bytes per pixel */
    VK_GUI_IMG_FMT_RGB565   = 1,  /* Opaque little-endian RGB565 */
    VK_GUI_IMG_FMT_RGB565A8 = 2,  /* RGB565 followed by a separate alpha plane */
    VK_GUI_IMG_FMT_INDEXED8 = 3,  /* Reserved */
    VK_GUI_IMG_FMT_INDEXED4 = 4,  /* Reserved */
    VK_GUI_IMG_FMT_JPEG     = 5,  /* Reserved */
    VK_GUI_IMG_FMT_PNG      = 6,  /* Reserved */
    VK_GUI_IMG_FMT_QOI      = 7,  /* Reserved */
};

/* Mask and font encodings */
enum {
    VK_GUI_MASK_FMT_A8 = 0,  /* Default 8-bit coverage */
    VK_GUI_MASK_FMT_A4 = 1,  /* Reserved */
    VK_GUI_MASK_FMT_A1 = 2,  /* Reserved */
};

/* Node kinds */
enum { VK_GUI_NODE_VIEW = 0, VK_GUI_NODE_LABEL = 1, VK_GUI_NODE_BUTTON = 2, VK_GUI_NODE_IMAGE = 3 };

/* Visual kinds */
enum { VK_GUI_VIS_SOLID = 0, VK_GUI_VIS_MASK = 1, VK_GUI_VIS_IMAGE = 2,
       VK_GUI_VIS_NINEPATCH = 3, VK_GUI_VIS_GRADIENT = 4 };

/* Node flags */
enum {
    VK_GUI_NODE_FLAG_HIT       = 1u << 0,   /* Include in hit testing */
    VK_GUI_NODE_FLAG_DYNAMIC   = 1u << 1,   /* Text refers to a slot */
    VK_GUI_NODE_FLAG_SCROLL    = 1u << 2,   /* Clip children and scroll vertically */
    /* Dynamic text alignment */
    VK_GUI_NODE_FMT_SHIFT      = 3,
    VK_GUI_NODE_FMT_MASK       = 3u << 3,
    VK_GUI_NODE_FLAG_FOCUSABLE = 1u << 5,   /* Keyboard and encoder focus */
    VK_GUI_NODE_FLAG_CLIP          = 1u << 6,   /* Clip without scrolling */
    VK_GUI_NODE_FLAG_SCROLL_X      = 1u << 7,   /* Clip children and scroll horizontally */
    VK_GUI_NODE_FLAG_SCROLL_BOUNCE = 1u << 8,   /* Elastic overscroll */
    VK_GUI_NODE_FLAG_SCROLL_LOOP   = 1u << 9,   /* Wrap children periodically */
    VK_GUI_NODE_FLAG_SCROLL_THUMB  = 1u << 10,  /* Custom scroll thumb */
    VK_GUI_NODE_FLAG_ELLIPSIS      = 1u << 11,  /* Truncate overflowing dynamic text */
    VK_GUI_NODE_FLAG_MULTILINE     = 1u << 12,  /* Allow hard line breaks */
    VK_GUI_NODE_FLAG_INIT_HIDDEN   = 1u << 13,  /* Initially hidden */
    VK_GUI_NODE_FLAG_INIT_CHECKED  = 1u << 14,  /* Initially checked */
    VK_GUI_NODE_FLAG_REFLOW_FIXED  = 1u << 16,  /* preserve the container's declared extent */
    VK_GUI_NODE_FLAG_TOGGLE_CHECKED = 1u << 18, /* invert checked on activation */
    VK_GUI_NODE_FLAG_REFLOW_ROW    = 1u << 17,  /* shift siblings along x */
    VK_GUI_NODE_FLAG_AUTO_REFLOW   = 1u << 15,  /* Reflow children when visibility changes */
};

/* Dynamic text value type */
enum {
    VK_GUI_FMT_TEXT    = 0,   /* Application-provided string */
    VK_GUI_FMT_INT     = 1,   /* "%d" */
    VK_GUI_FMT_PERCENT = 2,   /* "%d%%" */
    VK_GUI_FMT_BOOL    = 3,   /* "On" / "Off" */
};

/* Visual flags */
enum { VK_GUI_VIS_FLAG_NO_BG = 1u << 0 };   /* Skip background */

/* Framebuffer formats */
enum {
    VK_GUI_COLOR_RGB565    = 0,   /* 16-bit RGB565 */
    VK_GUI_COLOR_RGB888    = 1,   /* 24-bit packed RGB888 (R,G,B) */
    VK_GUI_COLOR_XRGB8888  = 2,   /* 32-bit XRGB8888 (0xFFRRGGBB / LE: B,G,R,X) */
    VK_GUI_COLOR_RGB332    = 3,   /* 8-bit RGB332 */
    VK_GUI_COLOR_GRAY8     = 4,   /* 8-bit gray */
    VK_GUI_COLOR_GRAY2     = 5,   /* Four gray levels, MSB first */
    VK_GUI_COLOR_MONO1     = 6,   /* Monochrome, MSB first */
    VK_GUI_COLOR_PAL2_BWR  = 7,   /* Black, white and red */
    VK_GUI_COLOR_PAL2_BWRY = 8,   /* Black, white, red and yellow */
};

#define VK_GUI_NONE32 0xFFFFFFFFu

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t header_size;
    uint32_t total_size;
    uint32_t crc32;
    uint32_t flags; /* zero or aligned viewport plan offset (before text plan) */
    uint32_t screen_w, screen_h;   /* Design canvas size */
    uint32_t color_format;
    uint32_t node_count;
    uint32_t visual_count;
    uint32_t asset_count;
    uint32_t glyph_run_count;
    uint32_t hit_count;
    uint32_t string_size;      /* String pool in bytes */
    struct { uint32_t off, size; } sec[VK_GUI_SECTION_COUNT];
    uint32_t reserved; /* offset of optional immutable text plan */
} vk_gui_blob_header_t;            /* 136 B */

typedef struct { uint32_t glyphs, bytes, scratch, slots; } vk_gui_text_plan_t;
typedef struct { uint32_t slot, start, capacity; } vk_gui_text_span_t;

/* Only use after section validation. All offsets count glyphs, not bytes. */
static inline const vk_gui_text_plan_t *vk_gui_text_plan(const vk_gui_blob_header_t *h)
{
    return h && h->reserved ? (const vk_gui_text_plan_t *)((const uint8_t *)h+h->reserved) : NULL;
}
static inline const vk_gui_text_span_t *vk_gui_text_span(const vk_gui_text_plan_t *plan,uint32_t slot)
{
    if(!plan) return NULL;
    const vk_gui_text_span_t *s=(const vk_gui_text_span_t *)(plan+1);
    uint32_t lo=0,hi=plan->slots;
    while(lo<hi) {
        uint32_t i=lo+(hi-lo)/2;
        if(s[i].slot==slot) return s+i;
        if(s[i].slot<slot) lo=i+1; else hi=i;
    }
    return NULL;
}

typedef struct { uint32_t off, len; } vk_gui_str_t;                       /*  8 B */

typedef struct {                                                       /* 36 B */
    uint32_t type, flags, w, h, stride;
    uint32_t data_off, data_size;
    /* Font auxiliary data */
    uint32_t aux_off, aux_size;
} vk_gui_asset_t;

/* Packed glyph and run records */
#pragma pack(push, 1)

typedef struct {                                                       /* 14 B */
    uint32_t codepoint;
    uint32_t bitmap_off;        /* Relative to the glyph section */
    uint8_t  w, h;              /* Maximum 255 */
    int8_t   bearing_x, bearing_y;
    uint16_t advance;
} vk_gui_glyph_t;

typedef struct {                                                       /*  6 B */
    uint16_t glyph;             /* Glyph index */
    int16_t  x, y;              /* Relative to node origin */
} vk_gui_glyph_run_t;

#pragma pack(pop)

typedef struct {                                                       /* 52 B */
    uint32_t type, flags;
    int32_t  x, y;
    uint32_t w, h;
    uint32_t state_off;   /* Policy extension */
    uint32_t subtree;     /* Preorder span including this node */
    uint32_t visual;      /* Default visual */
    uint32_t text;
    uint32_t glyph_run, glyph_count;
    uint32_t user_id;
} vk_gui_node_t;

typedef struct {                                                       /* 44 B */
    uint32_t type, flags, opa;
    uint32_t bg_color;          /* 0xRRGGBBAA */
    uint32_t bg_asset;
    uint32_t border_color, border_w;
    uint32_t border_asset;      /* Corner ring asset */
    uint32_t text_color;
    uint32_t font;
    uint32_t text_align;
} vk_gui_visual_t;

typedef struct {                                                       /* 24 B */
    uint32_t node;
    int32_t  x, y;
    uint32_t w, h;
    uint32_t order;
} vk_gui_hit_t;

/* A full edge is defined by disjoint inclusive spans. The signed numerator
 * fits i32 (15-bit extent and 16-bit step); CSS rounding is encoded in phase. */
static inline int32_t vk_layout_value(const vk_gui_viewport_rule_t *r, int32_t offset)
{
    int32_t n = offset * r->step + r->phase;
    return r->base + n/r->divisor - (n%r->divisor < 0);
}

/* Use only after blob validation. The reference geometry stays in flash. */
static inline uint32_t vk_gui_layout_bytes(const vk_gui_blob_header_t *h)
{
    if(!h->flags) return 0;
    const vk_gui_viewport_header_t *v=(const vk_gui_viewport_header_t *)((const uint8_t *)h+h->flags);
    const vk_gui_viewport_band_t *b=(const vk_gui_viewport_band_t *)(v+1);
    /* Only plans which write glyph positions need a mutable run table. */
    uint32_t bytes=h->node_count*sizeof(vk_gui_layout_box_t);
    for(;;) {
        const vk_gui_viewport_rule_t *r=(const vk_gui_viewport_rule_t *)(b+1);
        if(b->count && r[b->count-1].slot>=4u*h->node_count)
            return bytes+h->glyph_run_count*sizeof(vk_gui_glyph_run_t);
        if(b->end_width==v->max_w) return bytes;
        b=(const vk_gui_viewport_band_t *)(r+b->count);
    }
}

static inline int vk_gui_supports_viewport(const vk_gui_blob_header_t *h,uint32_t w,uint32_t height)
{
    if(!w && !height) return 1;
    if(!h->flags) return w==h->screen_w && height==h->screen_h;
    const vk_gui_viewport_header_t *v=(const vk_gui_viewport_header_t *)((const uint8_t *)h+h->flags);
    return w>=v->min_w && w<=v->max_w && height>=v->min_h && height<=v->max_h;
}

/* Compile-time wire sizes */
#define VK_GUI_STATIC_ASSERT(c, msg) typedef char vk_gui_sa_##msg[(c) ? 1 : -1]
VK_GUI_STATIC_ASSERT(sizeof(vk_gui_blob_header_t) == VK_GUI_HEADER_SIZE, header_size);
VK_GUI_STATIC_ASSERT(sizeof(vk_gui_str_t)   == 8, str_size);
VK_GUI_STATIC_ASSERT(sizeof(vk_gui_node_t)  == 52, node_size);
VK_GUI_STATIC_ASSERT(sizeof(vk_gui_visual_t)== 44, visual_size);
VK_GUI_STATIC_ASSERT(sizeof(vk_gui_asset_t) == 36, asset_size);
VK_GUI_STATIC_ASSERT(sizeof(vk_gui_glyph_t) == 14, glyph_size);
VK_GUI_STATIC_ASSERT(sizeof(vk_gui_glyph_run_t) == 6, run_size);
VK_GUI_STATIC_ASSERT(sizeof(vk_gui_hit_t)   == 24, hit_size);

/* Section base */
const uint8_t *vk_gui_blob_section(const vk_gui_blob_header_t *header, uint32_t idx);

/* Update IEEE CRC-32 */
uint32_t vk_gui_crc32_update(uint32_t crc, const uint8_t *data, uint32_t size);

/* Compute IEEE CRC-32 */
uint32_t vk_gui_crc32(const uint8_t *data, uint32_t size);

#endif /* VK_GUI_BLOB_H */
