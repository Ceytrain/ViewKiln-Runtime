#ifndef VK_PASS_INTERNAL_H
#define VK_PASS_INTERNAL_H

/* Mapped immutable first pass. All PFB bands can read any source coordinate.
 * A second plane selects a precomposed material for the visible fragment. */
static inline uint8_t vk_pass_read(const vk_geom_view_t *v, const uint16_t *pages,
                                   uint32_t x, uint32_t y)
{
    enum { S = VK_GUI_GEOM3D_TILE_SIDE };
    uint32_t cell = (y / S) * (v->grid->width / S) + x / S;
    return v->tiles[pages[cell] * S*S + (y % S) * S + x % S];
}

static inline uint32_t vk_pass_uv(uint32_t x, uint32_t extent, uint32_t cells)
{
    return ((2*x + 1) * cells / (2*extent)) * extent / cells;
}

/* Decode matching runs of the two tiled index planes together. The caller
 * has proved that every lookup is local to the pixel and fully opaque. */
static void vk_pass_row(const vk_geom_view_t *v, const uint16_t *base, uint32_t plane,
                        uint32_t x, uint32_t y, uint32_t end, uint16_t *dst)
{
    enum { S = VK_GUI_GEOM3D_TILE_SIDE };
    const uint16_t *row = base + (y / S) * (v->grid->width / S);
    const uint8_t *line = v->tiles + y % S * S;
    while(x < end) {
        uint32_t cell = x / S;
        const uint8_t *colors = line + row[cell] * S*S;
        const uint8_t *ids = line + row[plane + cell] * S*S;
        uint32_t stop = end - cell*S;
        if(stop > S) stop = S;
        for(uint32_t i = x % S; i < stop; ++i) {
            uint32_t id = ids[i];
            const uint32_t *lut = id ? v->tables + (id-1) * v->header->palette_count : v->palette;
            uint32_t c = lut[colors[i]];
            *dst++ = (uint16_t)(((c >> 16) & 0xf800) | ((c >> 13) & 0x7e0) | ((c >> 11) & 31));
        }
        x = cell*S + stop;
    }
}

/* Borrow only the unused tail of the host's scratch. Never publish a cache
 * entry or fall back after a submission, even if a provider fails mid-tile. */
static bool vk_pass_copy(const vk_draw_target_t *t, const vk_geom_view_t *v,
                         const uint16_t *base, uint32_t plane,
                         const vk_gui_rect_t *box, const vk_gui_rect_t *clip)
{
    if(!t->ops->scratch || !t->ops->blit_rgb565) return false;
    vk_draw_scratch_t *s = t->ops->scratch(t->self);
    if(!s || !s->data || s->used > s->capacity || (((uintptr_t)s->data | s->used) & 7u))
        return false;
    uint32_t capacity = (s->capacity - s->used) / sizeof(uint16_t);
    if(capacity < VK_GUI_GEOM3D_TILE_SIDE * VK_GUI_GEOM3D_TILE_SIDE) return false;

    const vk_gui_pass_grid_t *g = v->grid;
    int64_t left = (int64_t)clip->x - box->x, top = (int64_t)clip->y - box->y;
    int64_t right = left + clip->w, bottom = top + clip->h;
    if(left < 0) left = 0;
    if(top < 0) top = 0;
    if(right > g->width) right = g->width;
    if(bottom > g->height) bottom = g->height;
    if(left >= right || top >= bottom) return true;

    for(uint32_t i = 0; i < g->filters; ++i) if(v->grids[i]) return false;
    uint32_t colors = v->header->palette_count;
    for(uint32_t i = 0; i < colors; ++i) if((v->palette[i] & 255u) != 255u) return false;
    for(uint32_t i = 0; i < g->filters * colors; ++i)
        if((v->tables[i] & 255u) != 255u) return false;

    uint16_t *buf = (uint16_t *)((uint8_t *)s->data + s->used);
    uint32_t width = (uint32_t)(right - left);
    uint32_t rows = capacity >= width ? capacity / width : 1u;
    for(uint32_t y = (uint32_t)top; y < (uint32_t)bottom;) {
        uint32_t h = (uint32_t)bottom - y;
        if(h > rows) h = rows;
        for(uint32_t x = (uint32_t)left; x < (uint32_t)right;) {
            uint32_t w = (uint32_t)right - x;
            if(w > capacity) w = capacity;
            for(uint32_t i = 0; i < h; ++i)
                vk_pass_row(v, base, plane, x, y+i, x+w, buf+i*w);
            vk_draw_blit_rgb565(t, box->x+(int32_t)x, box->y+(int32_t)y,
                               (const uint8_t *)buf, (int32_t)w, (int32_t)h, (int32_t)(w*2), 255);
            x += w;
        }
        y += h;
    }
    return true;
}

static void vk_pass_draw(const vk_draw_target_t *t, const vk_geom_view_t *v,
                         const vk_projector_t *p, const vk_gui_rect_t *box,
                         const vk_gui_rect_t *clip, uint8_t opacity)
{
    enum { S = VK_GUI_GEOM3D_TILE_SIDE };
    const vk_gui_pass_grid_t *g = v->grid;
    uint32_t phase = vk_geom_phase(p->u_offset, v->header->phase_count);
    uint32_t plane = (uint32_t)g->width * g->height / (S*S);
    uint32_t frame = (uint32_t)p->view_index * v->header->phase_count + phase;
    const uint16_t *base = v->pages + 2u * plane * frame;
    int32_t step = g->scale;
    if(step == 1 && opacity == 255 && vk_pass_copy(t, v, base, plane, box, clip)) return;
    for(uint32_t y = 0; y < g->height; ++y) {
        int32_t top = box->y + (int32_t)y * step;
        if(top >= (int64_t)clip->y + clip->h) break;
        if(top + step <= clip->y) continue;
        uint32_t last = 0, start = 0;
        for(uint32_t x = 0; x <= g->width; ++x) {
            uint32_t c = 0;
            if(x < g->width) {
                uint32_t id = vk_pass_read(v, base + plane, x, y);
                uint32_t grid = id ? v->grids[id-1] : 0;
                uint32_t u = grid ? vk_pass_uv(x, g->width, grid) : x;
                uint32_t w = grid ? vk_pass_uv(y, g->height, grid) : y;
                const uint32_t *lut = id ? v->tables + (id-1)*v->header->palette_count : v->palette;
                c = lut[vk_pass_read(v, base, u, w)];
            }
            if(x && c != last) {
                uint8_t a = (uint8_t)(((last & 255u)*opacity + 127u) / 255u);
                if(a) vk_draw_fill(t, box->x + (int32_t)start * step, top,
                                   (int32_t)(x-start)*step, step, last, a);
                start = x;
            }
            last = c;
        }
    }
}
#endif
