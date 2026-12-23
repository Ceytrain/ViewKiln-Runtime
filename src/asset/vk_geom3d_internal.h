#ifndef VK_GEOM3D_INTERNAL_H
#define VK_GEOM3D_INTERNAL_H

#include <stdbool.h>
#include "viewkiln/asset/vk_geom3d.h"

/* Quantize in one place: invalidation must match the rasterizer at half bins. */
static inline uint16_t vk_geom_turn(int32_t degrees10)
{
    uint32_t angle = (uint32_t)((degrees10 % 3600 + 3600) % 3600);
    return (uint16_t)((angle * 65536u + 1800u) / 3600u);
}

static inline uint32_t vk_geom_phase(uint16_t turn, uint16_t count)
{
    return (((uint32_t)turn * count + 32768u) >> 16) % count;
}

/* Only mapped, validated, little-endian payloads may be viewed in place. */
typedef struct {
    const vk_gui_geom3d_header_t *header;
    const uint32_t *palette;
    const vk_gui_geom3d_vertex_t *vertices;
    const vk_gui_geom3d_primitive_t *primitives;
    const vk_gui_anchor_3d_t *anchors;
    const vk_gui_anchor_pose_t *poses;
    const vk_gui_uv_surface_t *surface;
    const vk_gui_uv_span_t *spans;
    const vk_gui_uv_sample_t *samples;
    const uint8_t *texels;
    const vk_gui_pass_grid_t *grid;
    const uint32_t *grids, *tables;
    const uint16_t *pages;
    const uint8_t *tiles;
    const uint32_t *phase_offsets;
    const vk_gui_color_span_t *colors;
} vk_geom_view_t;

static inline bool vk_geom_view(const uint8_t *data, uint32_t bytes, vk_geom_view_t *v)
{
    if(!data || ((uintptr_t)data & 3u) || bytes < sizeof(*v->header)) return false;
    const vk_gui_geom3d_header_t *h = (const vk_gui_geom3d_header_t *)data;
    uint64_t size = sizeof(*h) + (uint64_t)h->palette_count * sizeof(*v->palette) +
        (uint64_t)h->vertex_count * sizeof(*v->vertices) +
        (uint64_t)h->primitive_count * sizeof(*v->primitives) +
        (uint64_t)h->anchor_count * (sizeof(*v->anchors) +
                                     h->phase_count * sizeof(*v->poses));
    if(size > bytes || h->palette_count > 256u) return false;
    v->grid = NULL;
    v->surface = NULL;
    v->phase_offsets = NULL;
    v->colors = NULL;
    if(h->version == VK_GUI_GEOM3D_VERSION) {
        if(h->phase_count || !h->palette_count) return false;
    } else if(h->version == VK_GUI_GEOM3D_PASS_VERSION) {
        if(h->vertex_count || h->primitive_count || h->anchor_count || !h->palette_count ||
           !h->phase_count || bytes - size < sizeof(*v->grid)) return false;
        const vk_gui_pass_grid_t *g = (const vk_gui_pass_grid_t *)(data + size);
        enum { S = VK_GUI_GEOM3D_TILE_SIDE };
        if(!g->width || !g->height || !g->scale || !g->tiles || !g->views ||
           g->width % S || g->height % S || g->width * (uint32_t)g->scale > 4096 ||
           g->height * (uint32_t)g->scale > 4096 || g->filters > 255) return false;
        size += sizeof(*g);
        uint64_t lookup = 4u * g->filters * (1u + h->palette_count);
        uint64_t page = (uint64_t)g->width * g->height / (S*S) *
                         h->phase_count * g->views * 2 * sizeof(uint16_t);
        if(size + lookup + page + g->tiles * S*S != bytes) return false;
        v->grid = g;
        v->grids = (const uint32_t *)(g + 1);
        v->tables = v->grids + g->filters;
        v->pages = (const uint16_t *)(data + size + lookup);
        v->tiles = data + size + lookup + page;
        size = bytes;
    } else if(h->version == VK_GUI_GEOM3D_SPAN_VERSION) {
        if(h->vertex_count || h->primitive_count || h->anchor_count ||
           !h->phase_count || !h->palette_count) return false;
        v->phase_offsets = (const uint32_t *)(data + size);
        size += (h->phase_count + 1u) * sizeof(uint32_t);
        if(size > bytes || v->phase_offsets[0]) return false;
        v->colors = (const vk_gui_color_span_t *)(data + size);
        size += (uint64_t)v->phase_offsets[h->phase_count] * sizeof(*v->colors);
    } else if(h->version == VK_GUI_GEOM3D_UV_VERSION) {
        if(h->vertex_count || h->primitive_count || h->palette_count != 2 ||
           h->anchor_count || h->phase_count || bytes - size < sizeof(*v->surface)) return false;
        const vk_gui_uv_surface_t *s = (const vk_gui_uv_surface_t *)(data + size);
        size += sizeof(*s) + (uint64_t)s->span_count * sizeof(*v->spans) +
                (uint64_t)s->sample_count * sizeof(*v->samples) + (uint64_t)s->width * s->height;
        if(size != bytes || !s->width || !s->height || s->height > 256 ||
           !s->span_count || !s->sample_count) return false;
        v->surface = s;
        v->spans = (const vk_gui_uv_span_t *)(s + 1);
        v->samples = (const vk_gui_uv_sample_t *)(v->spans + s->span_count);
        v->texels = (const uint8_t *)(v->samples + s->sample_count);
    } else if(h->version != VK_GUI_GEOM3D_PHASE_VERSION ||
              !h->anchor_count || !h->phase_count ||
              (h->primitive_count && !h->palette_count)) return false;
    if(size != bytes) return false;
    v->header = h;
    v->palette = (const uint32_t *)(h + 1);
    v->vertices = (const vk_gui_geom3d_vertex_t *)(v->palette + h->palette_count);
    v->primitives = (const vk_gui_geom3d_primitive_t *)(v->vertices + h->vertex_count);
    v->anchors = (const vk_gui_anchor_3d_t *)(v->primitives + h->primitive_count);
    v->poses = (const vk_gui_anchor_pose_t *)(v->anchors + h->anchor_count);
    return true;
}
#endif
