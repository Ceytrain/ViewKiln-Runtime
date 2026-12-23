#include "vk_geom3d_internal.h"
#include "viewkiln/backend/vk_backend_draw.h"
#include "viewkiln/backend/vk_trig.h"
#include "vk_pass_internal.h"

enum { UNIT = 1 << VK_GUI_GEOM3D_COORD_SHIFT, SUB = 16 };
typedef struct { int32_t x, y, z; } point_t;

void vk_geom_projector(vk_projector_t *p, const vk_geom_view_t *v, uint32_t node,
                       uint32_t subtree, const vk_gui_rect_t *box, const vk_gui_node_patch_t *patch)
{
    vk_sincos_q15(patch->rotate_x, &p->sx, &p->cx);
    vk_sincos_q15(patch->rotate_y, &p->sy, &p->cy);
    p->extent = box->w < box->h ? box->w : box->h;
    if(p->extent > 4096) p->extent = 4096;
    p->owner = node;
    p->end = node + subtree;
    p->first = p->next = v->anchors;
    p->from = p->to = NULL;
    p->fraction = p->blur = 0;
    uint32_t angle = (uint32_t)((patch->rotate_y % 3600 + 3600) % 3600);
    p->u_offset = vk_geom_turn(patch->rotate_y);
    p->view_index = v->grid ? (uint16_t)vk_geom_phase(vk_geom_turn(patch->rotate_x), v->grid->views) : 0;
    if(v->header->phase_count && v->header->anchor_count) {
        uint32_t phase = angle * v->header->phase_count;
        uint32_t index = phase / 3600;
        p->fraction = (uint16_t)(phase % 3600);
        p->from = v->poses + index * v->header->anchor_count;
        p->to = index + 1 == v->header->phase_count ? v->poses :
                p->from + v->header->anchor_count;
    }
    p->limit = v->anchors + v->header->anchor_count;
}

/* Y first, then X. Screen x/y retain four fractional bits. */
static point_t project(const vk_projector_t *p, int32_t x, int32_t y, int32_t z)
{
    int32_t u = (p->cy * x + p->sy * z) >> 15;
    int32_t w = (p->cy * z - p->sy * x) >> 15;
    int32_t v = (p->cx * y - p->sx * w) >> 15;
    int32_t d = (p->sx * y + p->cx * w) >> 15;
    return (point_t){u * p->extent / (2 * UNIT / SUB), -v * p->extent / (2 * UNIT / SUB), d};
}

static int32_t interpolate(int32_t a, int32_t b, int32_t t)
{
    int32_t n = a * (3600 - t) + b * t;
    return (n + (n < 0 ? -1800 : 1800)) / 3600;
}

uint8_t vk_geom_anchor(vk_projector_t *p, uint32_t node, vk_gui_rect_t *bounds)
{
    p->blur = 0;
    if(node <= p->owner || node >= p->end) return 255;
    while(p->next != p->limit && p->next->node_delta < node - p->owner) ++p->next;
    if(p->next == p->limit || p->next->node_delta != node - p->owner) return 255;
    const vk_gui_anchor_3d_t *a = p->next++;
    point_t pos = project(p, a->x, a->y, a->z);
    if(a->flags & VK_GUI_ANCHOR_3D_OFFSET_X) bounds->x += (pos.x + SUB / 2) >> 4;
    if(a->flags & VK_GUI_ANCHOR_3D_OFFSET_Y) bounds->y += (pos.y + SUB / 2) >> 4;
    if(p->from) {
        uint32_t index = (uint32_t)(a - p->first);
        const vk_gui_anchor_pose_t *s = p->from + index, *e = p->to + index;
        bounds->x += interpolate(s->dx, e->dx, p->fraction);
        bounds->y += interpolate(s->dy, e->dy, p->fraction);
        p->blur = (uint8_t)interpolate(s->blur, e->blur, p->fraction);
        return (a->flags & VK_GUI_ANCHOR_3D_OPACITY) ?
               (uint8_t)interpolate(s->opacity, e->opacity, p->fraction) : 255;
    }
    if(!(a->flags & VK_GUI_ANCHOR_3D_OPACITY)) return 255;
    /* Smooth the horizon over a narrow depth interval. */
    int32_t t = (pos.z + UNIT / 16) / 8;
    if(t <= 0) return 0;
    if(t >= 256) return 255;
    return (uint8_t)((t * t * (768 - 2 * t)) >> 16);
}

static point_t vertex(const vk_projector_t *p, const vk_gui_geom3d_vertex_t *v)
{
    return project(p, v->x, v->y, v->z);
}

static void dot(const vk_draw_target_t *t, int32_t x, int32_t y, int32_t size,
                uint32_t color, uint32_t alpha)
{
    if(size <= SUB) {
        uint32_t fx = (uint32_t)x & 15u, fy = (uint32_t)y & 15u;
        int32_t ix = x >> 4, iy = y >> 4;
        alpha = alpha * (uint32_t)size / SUB;
        uint32_t a = alpha * (16 - fy), b = alpha * fy;
        /* Submit all four bilinear samples with one clip and dispatch.
         * Fill-only backends retain the original point path. */
        if(fx && fy && t->ops && t->ops->blit_a8) {
            const uint8_t mask[4] = {
                (uint8_t)((a * (16 - fx)) >> 8), (uint8_t)((a * fx) >> 8),
                (uint8_t)((b * (16 - fx)) >> 8), (uint8_t)((b * fx) >> 8)
            };
            vk_draw_blit_a8(t, ix, iy, mask, 2, 2, 2, color, 255);
            return;
        }
        vk_draw_fill(t, ix, iy, 1, 1, color, (uint8_t)((a * (16 - fx)) >> 8));
        if(fx) vk_draw_fill(t, ix + 1, iy, 1, 1, color, (uint8_t)((a * fx) >> 8));
        if(fy) vk_draw_fill(t, ix, iy + 1, 1, 1, color, (uint8_t)((b * (16 - fx)) >> 8));
        if(fx && fy) vk_draw_fill(t, ix + 1, iy + 1, 1, 1, color, (uint8_t)((b * fx) >> 8));
        return;
    }
    int32_t r = (size + 8) >> 4;
    for(int32_t dy = -r, dx = 0; dy <= r; ++dy) {
        while((dx+1)*(dx+1) + dy*dy <= r*r) ++dx;
        while(dx*dx + dy*dy > r*r) --dx;
        vk_draw_fill(t, (x >> 4) - dx, (y >> 4) + dy, 2*dx+1, 1, color, (uint8_t)alpha);
    }
}

static void triangle(const vk_draw_target_t *t, point_t a, point_t b, point_t c,
                     uint32_t color, uint8_t alpha)
{
    if(a.y > b.y) { point_t tmp = a; a = b; b = tmp; }
    if(b.y > c.y) { point_t tmp = b; b = c; c = tmp; }
    if(a.y > b.y) { point_t tmp = a; a = b; b = tmp; }
    for(int32_t y = a.y; y < c.y; ++y) {
        point_t u = y < b.y ? a : b, v = y < b.y ? b : c;
        int32_t l = a.x + (c.x - a.x) * (y - a.y) / (c.y - a.y);
        int32_t r = u.x + (v.x - u.x) * (y - u.y) / (v.y - u.y);
        if(l > r) { int32_t temp = l; l = r; r = temp; }
        vk_draw_fill(t, l, y, r - l + 1, 1, color, alpha);
    }
}

static int32_t magnitude(int32_t x) { return x < 0 ? -x : x; }

/* Sparse inverse map baked for a fixed projection. Only the horizontal
 * texture phase changes. All addressing is local to the validated asset. */
static void draw_surface(const vk_draw_target_t *t, const vk_geom_view_t *v,
                         uint16_t offset, const vk_gui_rect_t *box,
                         const vk_gui_rect_t *clip, uint8_t opacity)
{
    enum { STRIP = 96 };
    uint8_t base[STRIP], ink[STRIP];
    const uint32_t width = v->surface->width;
    const uint32_t bg = v->palette[0], fg = v->palette[1];
    const vk_gui_uv_sample_t *src = v->samples;
    for(uint32_t i = 0; i < v->surface->span_count; ++i) {
        const vk_gui_uv_span_t *s = v->spans + i;
        int32_t y = box->y + s->y;
        if(y >= (int64_t)clip->y + clip->h) break;
        if(y >= clip->y) {
            for(int32_t j = 0; j < s->count; j += STRIP) {
                int32_t count = s->count-j < STRIP ? s->count-j : STRIP;
                for(int32_t k = 0; k < count; ++k) {
                    const vk_gui_uv_sample_t *q = src + j + k;
                    const uint8_t *row = v->texels + q->v * width;
                    uint32_t u = (uint16_t)(q->u - offset) * width;
                    uint32_t a = u >> 16, b = a+1 == width ? 0 : a+1;
                    uint32_t f = (u >> 8) & 255u;
                    uint32_t mask = (row[a]*(256u-f) + row[b]*f + 128u) >> 8;
                    base[k] = q->coverage;
                    ink[k] = (uint8_t)((mask*q->coverage + 127u) / 255u);
                }
                int32_t x = box->x + s->x + j;
                vk_draw_blit_a8(t, x, y, base, count, 1, count, bg, (uint8_t)((bg&255u)*opacity/255u));
                vk_draw_blit_a8(t, x, y, ink, count, 1, count, fg, (uint8_t)((fg&255u)*opacity/255u));
            }
        }
        src += s->count;
    }
}

/* One entry per visible run. Only frame-local storage is retained. The
 * projected coordinates are center-relative so tile origins are irrelevant. */
typedef struct {
    const vk_gui_geom3d_primitive_t *run;
    int32_t sx, cx, sy, cy, extent, sphere;
    uint32_t alpha, count;
} run_cache_t;

static uint32_t run_bytes(uint32_t n)
{
    return ((uint32_t)sizeof(run_cache_t) + 7u) / 8u * 8u + n * sizeof(vk_coverage_t);
}

static void draw_run(const vk_draw_target_t *t, const vk_projector_t *p,
                     const vk_gui_geom3d_primitive_t *q, const vk_gui_geom3d_vertex_t *src,
                     int32_t ox, int32_t oy, int32_t size, int32_t sphere,
                     uint32_t color, uint32_t alpha)
{
    enum { CHUNK = 32 };
    vk_coverage_t local[CHUNK], *batch = local;
    uint32_t count = 0, capacity = CHUNK;
    vk_draw_scratch_t *s = t->ops->scratch ? t->ops->scratch(t->self) : NULL;
    run_cache_t *entry = NULL;
    if(q->b >= CHUNK && s && s->data && !((uintptr_t)s->data & 7u) && s->used <= s->capacity) {
        uint8_t *base = (uint8_t *)s->data;
        for(uint32_t off = 0; off < s->used;) {
            const run_cache_t *e = (const run_cache_t *)(base + off);
            if(e->run == q && e->sx == p->sx && e->cx == p->cx &&
               e->sy == p->sy && e->cy == p->cy && e->extent == p->extent &&
               e->sphere == sphere && e->alpha == alpha) {
                ++s->hits;
                t->ops->coverage(t->self, ox, oy,
                    (const vk_coverage_t *)(base + off + run_bytes(0)), e->count, color);
                return;
            }
            off += run_bytes(e->count);
        }
        if(s->capacity - s->used >= run_bytes(CHUNK)) {
            entry = (run_cache_t *)(base + s->used);
            batch = (vk_coverage_t *)(base + s->used + run_bytes(0));
            capacity = (s->capacity - s->used - run_bytes(0)) / sizeof(*batch);
        }
    }

    for(uint32_t i = 0; i < q->b; ++i) {
        int32_t x = src[i].x, y = src[i].y, z = src[i].z;
        int32_t w = (p->cy * z - p->sy * x) >> 15;
        uint32_t a = alpha;
        if(sphere) {
            int32_t depth = (p->sx * y + p->cx * w) >> 15;
            if(depth <= 0) continue;
            if(depth < UNIT/2) a = a * (uint32_t)depth / (UNIT/2);
        }
        a = a * (uint32_t)size / SUB;
        if(!a) continue;
        int32_t u = (p->cy * x + p->sy * z) >> 15;
        int32_t v = (p->cx * y - p->sx * w) >> 15;
        int32_t px = u * p->extent / (2 * UNIT / SUB);
        int32_t py = -v * p->extent / (2 * UNIT / SUB);
        uint32_t fx = (uint32_t)px & 15u, fy = (uint32_t)py & 15u;
        uint32_t top = a * (16 - fy), bottom = a * fy;
        if(count == capacity) {
            /* Overflow streams the prefix exactly once, never cache a suffix. */
            t->ops->coverage(t->self, ox, oy, batch, count, color);
            entry = NULL;
            batch = local;
            capacity = CHUNK;
            count = 0;
        }
        vk_coverage_t *sample = batch + count++;
        sample->x = (int16_t)(px >> 4);
        sample->y = (int16_t)(py >> 4);
        sample->a[0] = (uint8_t)((top * (16 - fx)) >> 8);
        sample->a[1] = (uint8_t)((top * fx) >> 8);
        sample->a[2] = (uint8_t)((bottom * (16 - fx)) >> 8);
        sample->a[3] = (uint8_t)((bottom * fx) >> 8);
    }
    if(entry) {
        *entry = (run_cache_t){q, p->sx, p->cx, p->sy, p->cy, p->extent, sphere, alpha, count};
        s->used += run_bytes(count);
    }
    if(count) t->ops->coverage(t->self, ox, oy, batch, count, color);
}

void vk_geom_draw(const vk_draw_target_t *t, const vk_geom_view_t *v, const vk_projector_t *p,
                  const vk_gui_rect_t *box, const vk_gui_rect_t *clip, uint8_t opacity)
{
    if(!opacity || p->extent <= 0 || box->w > 4096 || box->h > 4096 ||
       magnitude(box->x) > INT32_MAX / 32 || magnitude(box->y) > INT32_MAX / 32) return;
    if(v->grid) {
        vk_pass_draw(t, v, p, box, clip, opacity);
        return;
    }
    if(v->phase_offsets) {
        uint32_t phase = vk_geom_phase(p->u_offset, v->header->phase_count);
        uint32_t lo = v->phase_offsets[phase], end = v->phase_offsets[phase+1];
        uint32_t hi = end;
        while(lo < hi) {
            uint32_t mid = lo + (hi - lo) / 2;
            if(box->y + v->colors[mid].y < clip->y) lo = mid + 1;
            else hi = mid;
        }
        for(; lo < end; ++lo) {
            const vk_gui_color_span_t *s = v->colors + lo;
            int32_t y = box->y + s->y;
            if(y >= (int64_t)clip->y + clip->h) break;
            uint32_t c = v->palette[s->color_index];
            vk_draw_fill(t, box->x + s->x, y, s->count, 1, c,
                         (uint8_t)(((c & 255u) * opacity + 127) / 255));
        }
        return;
    }
    if(v->surface) {
        draw_surface(t, v, p->u_offset, box, clip, opacity);
        return;
    }
    const int32_t ox = box->x + box->w / 2, oy = box->y + box->h / 2;
    int32_t sphere = 0;
    for(uint32_t i = 0; i < v->header->primitive_count; ++i) {
        const vk_gui_geom3d_primitive_t *q = &v->primitives[i];
        uint32_t color = v->palette[q->color_index];
        uint32_t alpha = ((color & 255u) * opacity + 127) / 255;
        int32_t size = ((int32_t)q->size * p->extent + UNIT / SUB) / (2 * UNIT / SUB);
        if(size < 1) size = 1;
        if(q->kind == VK_GUI_GEOM3D_POINT_RUN && size <= SUB && t->ops->coverage) {
            draw_run(t, p, q, v->vertices + q->a, ox, oy, size, sphere, color, alpha);
            continue;
        }
        if(q->kind == VK_GUI_GEOM3D_POINT || q->kind == VK_GUI_GEOM3D_POINT_RUN) {
            uint32_t n = q->kind == VK_GUI_GEOM3D_POINT ? 1u : q->b;
            for(uint32_t j = 0; j < n; ++j) {
                point_t a = vertex(p, v->vertices + q->a + j);
                int32_t x = ox + (a.x >> 4), y = oy + (a.y >> 4);
                uint32_t point_alpha = alpha;
                if(sphere && size <= SUB && a.z <= 0) continue;
                if(sphere && a.z < 0 && (int64_t)a.x*a.x + (int64_t)a.y*a.y < (int64_t)sphere*sphere) continue;
                int32_t r = (size >> 4) + 1;
                if(y+r < clip->y || y-r >= (int64_t)clip->y+clip->h ||
                   x+r < clip->x || x-r >= (int64_t)clip->x+clip->w) continue;
                if(sphere && size <= SUB) {
                    if(a.z < UNIT/2) point_alpha = alpha * (uint32_t)a.z / (UNIT/2);
                }
                dot(t, x * SUB + (a.x & 15), y * SUB + (a.y & 15), size, color, point_alpha);
            }
            continue;
        }
        point_t a = vertex(p, v->vertices + q->a);
        int32_t x = ox + (a.x >> 4), y = oy + (a.y >> 4);
        if(q->kind == VK_GUI_GEOM3D_SPHERE) {
            if(!a.x && !a.y && !a.z) sphere = size;
            if(!alpha) continue; /* Depth-only sphere over a baked base layer. */
            int32_t r = (size + 8) >> 4;
            for(int32_t dy = -r, dx = 0; dy <= r; ++dy) {
                while((dx+1)*(dx+1) + dy*dy <= r*r) ++dx;
                while(dx*dx + dy*dy > r*r) --dx;
                if(y+dy < clip->y || y+dy >= (int64_t)clip->y+clip->h) continue;
                vk_draw_fill(t, x-dx, y+dy, 2*dx+1, 1, color, (uint8_t)alpha);
                if(r && q->shadow && dx) {
                    uint8_t shade = (uint8_t)(q->shadow * alpha / 255u);
                    int32_t band = (dx + 7) / 8;
                    vk_draw_fill(t, x-dx, y+dy, band, 1, 255u, shade);
                    vk_draw_fill(t, x+dx-band+1, y+dy, band, 1, 255u, shade);
                }
                if(r && q->highlight && dy < 0)
                    vk_draw_fill(t, x-dx, y+dy, 2*dx+1, 1, UINT32_MAX,
                                 (uint8_t)(q->highlight * alpha / 255u * (uint32_t)-dy / (uint32_t)r));
            }
        }
        else {
            point_t b = vertex(p, v->vertices + q->b);
            if(q->kind == VK_GUI_GEOM3D_LINE) {
                int32_t dx = b.x-a.x, dy = b.y-a.y;
                int32_t steps = (magnitude(dx)+magnitude(dy))/SUB + 1;
                for(int32_t j = 0; j <= steps; ++j) {
                    int32_t u = a.x + (int32_t)((int64_t)dx*j/steps);
                    int32_t w = a.y + (int32_t)((int64_t)dy*j/steps);
                    if(sphere && a.z + (b.z-a.z)*j/steps < 0 &&
                       (int64_t)u*u + (int64_t)w*w < (int64_t)sphere*sphere) continue;
                    dot(t, ox*SUB+u, oy*SUB+w, size, color, alpha);
                }
            }
            else {
                point_t c = vertex(p, v->vertices + q->c);
                a.x = x; a.y = y;
                b.x = ox + (b.x >> 4); b.y = oy + (b.y >> 4);
                c.x = ox + (c.x >> 4); c.y = oy + (c.y >> 4);
                triangle(t, a, b, c, color, (uint8_t)alpha);
            }
        }
    }
}
