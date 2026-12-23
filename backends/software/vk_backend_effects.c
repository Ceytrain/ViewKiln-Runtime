#include "viewkiln/backend/vk_trig.h"
#include <string.h>
#include "viewkiln/backend/vk_backend_draw.h"
#include "viewkiln/backend/vk_backend_effects.h"

enum { VK_BACKEND_MASK_CHUNK = 64, VK_BACKEND_SOFTWARE_BLUR_LIMIT = 64 };

static int32_t vk_backend_max_i32(int32_t a, int32_t b) { return a > b ? a : b; }
static int32_t vk_backend_min_i32(int32_t a, int32_t b) { return a < b ? a : b; }

static vk_backend_rect_t vk_backend_intersection(vk_backend_rect_t a, vk_backend_rect_t b)
{
    int32_t left = vk_backend_max_i32(a.x, b.x), top = vk_backend_max_i32(a.y, b.y);
    int64_t ar = (int64_t)a.x + a.w, br = (int64_t)b.x + b.w;
    int64_t ab = (int64_t)a.y + a.h, bb = (int64_t)b.y + b.h;
    int64_t right = ar < br ? ar : br, bottom = ab < bb ? ab : bb;
    if(right <= left || bottom <= top || right > INT32_MAX || bottom > INT32_MAX)
        return (vk_backend_rect_t){0};
    return (vk_backend_rect_t){left, top, (int32_t)(right - left), (int32_t)(bottom - top)};
}

static vk_backend_corners_t vk_backend_normalize_corners(vk_backend_corners_t r, int32_t w, int32_t h)
{
    if(w <= 0 || h <= 0) return (vk_backend_corners_t){0};
    const uint32_t totals[] = {r.top_left + r.top_right, r.bottom_left + r.bottom_right,
                               r.top_left + r.bottom_left, r.top_right + r.bottom_right};
    uint32_t scale = 65536;
    for(unsigned i = 0; i < 4; i++) {
        uint32_t length = (uint32_t)(i < 2 ? w : h);
        if(totals[i] > length) {
            uint32_t factor = (uint32_t)((uint64_t)length * 65536u / totals[i]);
            if(factor < scale) scale = factor;
        }
    }
    return (vk_backend_corners_t){(uint16_t)(r.top_left * scale / 65536u),
        (uint16_t)(r.top_right * scale / 65536u), (uint16_t)(r.bottom_right * scale / 65536u),
        (uint16_t)(r.bottom_left * scale / 65536u)};
}

static uint8_t vk_backend_corner_coverage(int32_t radius, int64_t lx, int64_t ly)
{
    unsigned inside = 0;
    int64_t dx = (radius - lx) * 4, dy = (radius - ly) * 4;
    int64_t limit = (int64_t)radius * radius * 16;
    for(int sx = 1; sx <= 3; sx += 2)
        for(int sy = 1; sy <= 3; sy += 2)
            if((dx - sx) * (dx - sx) + (dy - sy) * (dy - sy) <= limit) inside++;
    return (uint8_t)((inside * 255 + 2) / 4);
}

static uint8_t vk_backend_rounded_coverage(vk_backend_shape_t shape, int32_t x, int32_t y)
{
    int64_t lx = (int64_t)x - shape.bounds.x, ly = (int64_t)y - shape.bounds.y;
    int32_t w = shape.bounds.w, h = shape.bounds.h;
    if(lx < 0 || ly < 0 || lx >= w || ly >= h) return 0;
    const vk_backend_corners_t r = shape.corners;
    int64_t rx = w - 1 - lx, ry = h - 1 - ly;
    uint8_t alpha = 255;
    if(lx < r.top_left && ly < r.top_left)
        alpha = vk_backend_corner_coverage(r.top_left, lx, ly);
    if(rx < r.top_right && ly < r.top_right)
        alpha = (uint8_t)vk_backend_min_i32(alpha, vk_backend_corner_coverage(r.top_right, rx, ly));
    if(rx < r.bottom_right && ry < r.bottom_right)
        alpha = (uint8_t)vk_backend_min_i32(alpha, vk_backend_corner_coverage(r.bottom_right, rx, ry));
    if(lx < r.bottom_left && ry < r.bottom_left)
        alpha = (uint8_t)vk_backend_min_i32(alpha, vk_backend_corner_coverage(r.bottom_left, lx, ry));
    return alpha;
}

static vk_backend_corners_t vk_backend_grow_corners(vk_backend_corners_t corners, int32_t delta)
{
    return (vk_backend_corners_t){
        (uint16_t)vk_backend_min_i32(UINT16_MAX, vk_backend_max_i32(0, corners.top_left + delta)),
        (uint16_t)vk_backend_min_i32(UINT16_MAX, vk_backend_max_i32(0, corners.top_right + delta)),
        (uint16_t)vk_backend_min_i32(UINT16_MAX, vk_backend_max_i32(0, corners.bottom_right + delta)),
        (uint16_t)vk_backend_min_i32(UINT16_MAX, vk_backend_max_i32(0, corners.bottom_left + delta))
    };
}

static uint8_t vk_backend_color_opacity(uint32_t rgba, uint8_t opacity)
{
    return (uint8_t)(((rgba & 255u) * opacity + 127u) / 255u);
}

static void vk_backend_paint_round(const vk_draw_target_t *target, vk_backend_shape_t outer,
                                   const vk_backend_shape_t *inner,
                                   uint32_t rgba, uint8_t opacity)
{
    vk_backend_rect_t area = vk_backend_intersection(outer.bounds, outer.clip);
    opacity = vk_backend_color_opacity(rgba, opacity);
    if(opacity == 0 || area.w == 0 || area.h == 0) return;
    vk_backend_corners_t r = outer.corners;
    if(inner == NULL && !(r.top_left || r.top_right || r.bottom_right || r.bottom_left)) {
        vk_draw_fill(target, area.x, area.y, area.w, area.h, rgba, opacity);
        return;
    }

    uint8_t mask[VK_BACKEND_MASK_CHUNK];
    for(int32_t y = area.y; y < area.y + area.h; y++) {
        for(int32_t x = area.x; x < area.x + area.w; ) {
            int32_t count = vk_backend_min_i32(VK_BACKEND_MASK_CHUNK, area.x + area.w - x);
            for(int32_t i = 0; i < count; i++) {
                uint8_t alpha = vk_backend_rounded_coverage(outer, x + i, y);
                uint8_t inset = inner ? vk_backend_rounded_coverage(*inner, x + i, y) : 0;
                mask[i] = alpha > inset ? (uint8_t)(alpha - inset) : 0;
            }
            vk_draw_blit_a8(target, x, y, mask, count, 1, count, rgba, opacity);
            x += count;
        }
    }
}

void vk_backend_draw_round_rect_to(const vk_draw_target_t *target,
                                   const vk_backend_effects_t *effects,
                                   const vk_backend_round_rect_t *request)
{
    vk_backend_round_rect_t normalized = *request;
    vk_backend_rect_t bounds = request->shape.bounds;
    if(bounds.w <= 0 || bounds.h <= 0 || request->opacity == 0) return;
    normalized.shape.corners = vk_backend_normalize_corners(request->shape.corners, bounds.w, bounds.h);
    if(effects && effects->round_rect && effects->round_rect(effects->user, &normalized)) return;
    if(target == NULL || target->ops == NULL) return;

    vk_draw_target_t resolved = *target;
    if(normalized.fill) vk_backend_paint_round(&resolved, normalized.shape, NULL, normalized.rgba, normalized.opacity);
    if(normalized.border_width) {
        int32_t border = normalized.border_width;
        vk_backend_shape_t inner = normalized.shape;
        inner.bounds.w -= border * 2;
        inner.bounds.h -= border * 2;
        if(inner.bounds.w <= 0 || inner.bounds.h <= 0 ||
           inner.bounds.x > INT32_MAX - border || inner.bounds.y > INT32_MAX - border) {
            vk_backend_paint_round(&resolved, normalized.shape, NULL, normalized.border_rgba, normalized.opacity);
            return;
        }
        inner.bounds.x += border;
        inner.bounds.y += border;
        inner.corners = vk_backend_normalize_corners(vk_backend_grow_corners(inner.corners, -border),
                                                     inner.bounds.w, inner.bounds.h);
        vk_backend_paint_round(&resolved, normalized.shape, &inner, normalized.border_rgba, normalized.opacity);
    }
}

/* Integer square root. Shadow bounds limit each sampled distance. */
static uint32_t vk_backend_isqrt(uint64_t value)
{
    uint64_t part = UINT64_C(1) << 62, root = 0;
    while(part > value) part >>= 2;
    while(part) {
        if(value >= root + part) {
            value -= root + part;
            root = (root >> 1) + part;
        }
        else root >>= 1;
        part >>= 2;
    }
    return (uint32_t)root;
}

static int32_t vk_backend_shadow_distance(int64_t dx, int64_t dy, int32_t radius)
{
    uint64_t square = (uint64_t)(dx * dx + dy * dy);
    if(square <= (uint64_t)radius * radius * 4) return 0;
    int64_t distance = dx == 0 || dy == 0 ? dx + dy : vk_backend_isqrt(square);
    return (int32_t)(distance - 2LL * radius);
}

static uint8_t vk_backend_shadow_coverage(vk_backend_shape_t shape, uint16_t softness, int32_t x, int32_t y)
{
    if(softness == 0) return vk_backend_rounded_coverage(shape, x, y);
    int64_t lx = (int64_t)x - shape.bounds.x, ly = (int64_t)y - shape.bounds.y;
    int64_t rx = shape.bounds.w - 1 - lx, ry = shape.bounds.h - 1 - ly;
    vk_backend_corners_t r = shape.corners;
    /* Only excursions beyond a side are converted to narrow integers. */
    int32_t dx = lx < 0 ? (int32_t)-lx : rx < 0 ? (int32_t)-rx : 0;
    int32_t dy = ly < 0 ? (int32_t)-ly : ry < 0 ? (int32_t)-ry : 0;
    int32_t distance = vk_backend_shadow_distance(2LL * dx, 2LL * dy, 0);
    if(lx < r.top_left && ly < r.top_left)
        distance = vk_backend_max_i32(distance,
            vk_backend_shadow_distance(2 * (r.top_left - lx) - 1, 2 * (r.top_left - ly) - 1, r.top_left));
    if(rx < r.top_right && ly < r.top_right)
        distance = vk_backend_max_i32(distance,
            vk_backend_shadow_distance(2 * (r.top_right - rx) - 1, 2 * (r.top_right - ly) - 1, r.top_right));
    if(rx < r.bottom_right && ry < r.bottom_right)
        distance = vk_backend_max_i32(distance,
            vk_backend_shadow_distance(2 * (r.bottom_right - rx) - 1, 2 * (r.bottom_right - ry) - 1, r.bottom_right));
    if(lx < r.bottom_left && ry < r.bottom_left)
        distance = vk_backend_max_i32(distance,
            vk_backend_shadow_distance(2 * (r.bottom_left - lx) - 1, 2 * (r.bottom_left - ry) - 1, r.bottom_left));
    int32_t span = 2 * softness;
    if(distance >= span) return 0;
    int64_t rem = (int64_t)(span - distance);
    int64_t denom = (int64_t)span * (int64_t)span;
    return (uint8_t)((rem * rem * 255LL + denom / 2) / denom);
}

static void vk_backend_shadow_draw_fringe(const vk_draw_target_t *resolved,
                                          vk_backend_shape_t shape, uint16_t softness,
                                          uint32_t rgba, uint8_t opacity,
                                          int32_t x0, int32_t x1, int32_t py,
                                          bool straight_y, const uint8_t *lut, int32_t lut_len,
                                          const vk_backend_shape_t *cutout)
{
    uint8_t mask[VK_BACKEND_MASK_CHUNK];
    if(straight_y && lut != NULL) {
        const int32_t bx0 = shape.bounds.x;
        const int32_t bx1 = shape.bounds.x + shape.bounds.w - 1;
        for(int32_t px = x0; px < x1; ) {
            int32_t count = vk_backend_min_i32(VK_BACKEND_MASK_CHUNK, x1 - px);
            for(int32_t i = 0; i < count; i++) {
                int32_t cx = px + i;
                int32_t dx = cx < bx0 ? (bx0 - cx) : (cx > bx1 ? (cx - bx1) : 0);
                mask[i] = dx < lut_len ? lut[dx] : 0u;
            }
            vk_draw_blit_a8(resolved, px, py, mask, count, 1, count, rgba, opacity);
            px += count;
        }
        return;
    }
    for(int32_t px = x0; px < x1; ) {
        int32_t count = vk_backend_min_i32(VK_BACKEND_MASK_CHUNK, x1 - px);
        for(int32_t i = 0; i < count; i++) {
            uint8_t cov = vk_backend_shadow_coverage(shape, softness, px + i, py);
            if(cutout) {
                uint32_t inside = vk_backend_rounded_coverage(*cutout, px + i, py);
                cov = (uint8_t)((cov * (255u - inside) + 127u) / 255u);
            }
            mask[i] = cov;
        }
        vk_draw_blit_a8(resolved, px, py, mask, count, 1, count, rgba, opacity);
        px += count;
    }
}

static void vk_backend_shadow_draw_segment(const vk_draw_target_t *resolved,
                                           vk_backend_shape_t shape, uint16_t softness,
                                           uint32_t rgba, uint8_t opacity,
                                           int32_t seg_x0, int32_t seg_x1, int32_t py,
                                           int32_t mid_x0, int32_t mid_x1,
                                           bool has_mid_cov, uint8_t mid_cov,
                                           bool straight_y, const uint8_t *lut, int32_t lut_len)
{
    if(seg_x0 >= seg_x1) return;
    int32_t m0 = seg_x0 > mid_x0 ? seg_x0 : mid_x0;
    int32_t m1 = seg_x1 < mid_x1 ? seg_x1 : mid_x1;
    if(m0 < m1) {
        if(seg_x0 < m0) {
            vk_backend_shadow_draw_fringe(resolved, shape, softness, rgba, opacity,
                                          seg_x0, m0, py, straight_y, lut, lut_len, NULL);
        }
        uint8_t cov = has_mid_cov ? mid_cov : vk_backend_shadow_coverage(shape, softness, m0, py);
        if(cov > 0u) {
            uint8_t eff_opa = opacity < 255u
                ? (uint8_t)((uint32_t)cov * (uint32_t)opacity / 255u)
                : cov;
            if(eff_opa > 0u) {
                vk_draw_fill(resolved, m0, py, m1 - m0, 1, rgba, eff_opa);
            }
        }
        if(m1 < seg_x1) {
            vk_backend_shadow_draw_fringe(resolved, shape, softness, rgba, opacity,
                                          m1, seg_x1, py, straight_y, lut, lut_len, NULL);
        }
    } else {
        vk_backend_shadow_draw_fringe(resolved, shape, softness, rgba, opacity,
                                      seg_x0, seg_x1, py, straight_y, lut, lut_len, NULL);
    }
}

void vk_backend_draw_shadow_to(const vk_draw_target_t *target,
                               const vk_backend_effects_t *effects,
                               const vk_backend_shadow_t *request)
{
    uint8_t opacity = vk_backend_color_opacity(request->rgba, request->opacity);
    vk_backend_shadow_t normalized = *request;
    vk_backend_rect_t bounds = request->shape.bounds;
    if(opacity == 0 || bounds.w <= 0 || bounds.h <= 0) return;
    normalized.shape.corners = vk_backend_normalize_corners(request->shape.corners, bounds.w, bounds.h);
    if(effects && effects->shadow && effects->shadow(effects->user, &normalized)) return;

    int32_t spread = request->spread, radius = request->softness;
    int64_t x = (int64_t)bounds.x + request->offset_x - spread;
    int64_t y = (int64_t)bounds.y + request->offset_y - spread;
    int64_t w = (int64_t)bounds.w + spread * 2;
    int64_t h = (int64_t)bounds.h + spread * 2;
    if(w <= 0 || h <= 0 || x - radius < INT32_MIN || y - radius < INT32_MIN ||
       x + w + radius > INT32_MAX || y + h + radius > INT32_MAX ||
       w + radius * 2 > INT32_MAX || h + radius * 2 > INT32_MAX) return;
    vk_backend_shape_t shape = normalized.shape;
    shape.bounds = (vk_backend_rect_t){(int32_t)x, (int32_t)y, (int32_t)w, (int32_t)h};
    shape.corners = vk_backend_normalize_corners(vk_backend_grow_corners(shape.corners, spread),
                                                 shape.bounds.w, shape.bounds.h);
    vk_backend_rect_t expanded = {(int32_t)x - radius, (int32_t)y - radius,
                                    (int32_t)w + radius * 2, (int32_t)h + radius * 2};
    vk_backend_rect_t area = vk_backend_intersection(expanded, shape.clip);

    if(target == NULL || target->ops == NULL || area.w <= 0 || area.h <= 0) return;
    vk_draw_target_t resolved = *target;
    const vk_backend_corners_t cr = shape.corners;
    const int32_t area_x1 = area.x + area.w;

    /* Precompute 1D quadratic falloff LUT for straight vertical/horizontal bands (bit-exact). */
    uint8_t falloff_lut[65];
    const uint8_t *lut = NULL;
    int32_t lut_len = 0;
    if(request->softness > 0u && request->softness <= 64u) {
        int32_t span = 2 * (int32_t)request->softness;
        int64_t denom = (int64_t)span * (int64_t)span;
        lut_len = (int32_t)request->softness;
        for(int32_t d = 0; d < lut_len; d++) {
            int64_t rem = (int64_t)(span - 2 * d);
            falloff_lut[d] = (uint8_t)((rem * rem * 255LL + denom / 2) / denom);
        }
        lut = falloff_lut;
    }

    const int32_t top_cr = cr.top_left > cr.top_right ? cr.top_left : cr.top_right;
    const int32_t bot_cr = cr.bottom_left > cr.bottom_right ? cr.bottom_left : cr.bottom_right;

    /* CSS outer shadows never paint beneath the originating border box,
       even when its fill is translucent. Keep straight spans on the fast
       path. Only the corner squares need per-pixel coverage. */
    const vk_backend_rect_t cut = vk_backend_intersection(bounds, area);
    const vk_backend_corners_t corners = normalized.shape.corners;

    for(int32_t py = area.y; py < area.y + area.h; py++) {
        int64_t ly = (int64_t)py - shape.bounds.y;
        int64_t ry = (int64_t)shape.bounds.h - 1 - ly;
        int32_t left_r = 0;
        if(ly < cr.top_left && cr.top_left > left_r) left_r = cr.top_left;
        if(ry < cr.bottom_left && cr.bottom_left > left_r) left_r = cr.bottom_left;
        int32_t right_r = 0;
        if(ly < cr.top_right && cr.top_right > right_r) right_r = cr.top_right;
        if(ry < cr.bottom_right && cr.bottom_right > right_r) right_r = cr.bottom_right;

        const bool straight_y = (lut != NULL && ly >= top_cr && ry >= bot_cr);
        int32_t mid_x0 = shape.bounds.x + left_r;
        int32_t mid_x1 = shape.bounds.x + shape.bounds.w - right_r;

        bool has_mid_cov = false;
        uint8_t mid_cov = 0u;
        if(lut != NULL && mid_x0 < mid_x1) {
            if(straight_y) {
                has_mid_cov = true;
                mid_cov = 255u;
            } else if(ly < 0) {
                int32_t dy = (int32_t)(-ly);
                has_mid_cov = true;
                mid_cov = dy < lut_len ? lut[dy] : 0u;
            } else if(ry < 0) {
                int32_t dy = (int32_t)(-ry);
                has_mid_cov = true;
                mid_cov = dy < lut_len ? lut[dy] : 0u;
            }
        }

        if(py >= cut.y && py < cut.y + cut.h) {
            const int32_t left_end = cut.x, right_start = cut.x + cut.w;
            const int64_t top = (int64_t)py - bounds.y;
            const int64_t bottom = (int64_t)bounds.h - 1 - top;
            const int32_t left = vk_backend_max_i32(top < corners.top_left ? corners.top_left : 0,
                                                     bottom < corners.bottom_left ? corners.bottom_left : 0);
            const int32_t right = vk_backend_max_i32(top < corners.top_right ? corners.top_right : 0,
                                                      bottom < corners.bottom_right ? corners.bottom_right : 0);
            int64_t l = (int64_t)bounds.x + left;
            int64_t r = (int64_t)bounds.x + bounds.w - right;
            if(l > right_start) l = right_start;
            if(r < left_end) r = left_end;
            if(r < l) r = l;
            if(l > left_end)
                vk_backend_shadow_draw_fringe(&resolved, shape, request->softness, request->rgba,
                                              opacity, left_end, (int32_t)l, py, false, NULL, 0, &normalized.shape);
            if(r < right_start)
                vk_backend_shadow_draw_fringe(&resolved, shape, request->softness, request->rgba,
                                              opacity, (int32_t)r, right_start, py, false, NULL, 0, &normalized.shape);
            if(area.x < left_end) {
                vk_backend_shadow_draw_segment(&resolved, shape, request->softness,
                                               request->rgba, opacity,
                                               area.x, left_end, py, mid_x0, mid_x1,
                                               has_mid_cov, mid_cov, straight_y, lut, lut_len);
            }
            if(right_start < area_x1) {
                vk_backend_shadow_draw_segment(&resolved, shape, request->softness,
                                               request->rgba, opacity,
                                               right_start, area_x1, py, mid_x0, mid_x1,
                                               has_mid_cov, mid_cov, straight_y, lut, lut_len);
            }
        } else {
            vk_backend_shadow_draw_segment(&resolved, shape, request->softness,
                                           request->rgba, opacity,
                                           area.x, area_x1, py, mid_x0, mid_x1,
                                           has_mid_cov, mid_cov, straight_y, lut, lut_len);
        }
    }
}

bool vk_backend_draw_backdrop_blur_to(const vk_draw_target_t *target,
                                      const vk_backend_effects_t *effects,
                                      const vk_backend_blur_t *request)
{
    (void)target;
    if(request->radius == 0 || request->shape.bounds.w <= 0 || request->shape.bounds.h <= 0) return true;
    if(effects == NULL) return false;
    vk_backend_blur_t normalized = *request;
    normalized.shape.corners = vk_backend_normalize_corners(request->shape.corners,
                                                            request->shape.bounds.w, request->shape.bounds.h);
    if(effects->backdrop_blur && effects->backdrop_blur(effects->user, &normalized)) return true;
    return vk_backend_software_backdrop_blur(effects->backdrop_surface, &normalized);
}

typedef struct { uint32_t red, green, blue; } vk_backend_rgb_sum_t;

static void vk_backend_accumulate(vk_backend_rgb_sum_t *sum, uint16_t pixel)
{
    sum->red += (pixel >> 11) & 31u;
    sum->green += (pixel >> 5) & 63u;
    sum->blue += pixel & 31u;
}

static void vk_backend_subtract(vk_backend_rgb_sum_t *sum, uint16_t pixel)
{
    sum->red -= (pixel >> 11) & 31u;
    sum->green -= (pixel >> 5) & 63u;
    sum->blue -= pixel & 31u;
}

static uint16_t vk_backend_average(vk_backend_rgb_sum_t sum, uint32_t count)
{
    return (uint16_t)(((sum.red / count) << 11) | ((sum.green / count) << 5) | (sum.blue / count));
}

bool vk_backend_software_backdrop_blur(void *user, const vk_backend_blur_t *request)
{
    return vk_backend_layer_backdrop(user, request, NULL);
}

bool vk_backend_layer_backdrop(const vk_backend_blur_surface_t *surface,
                               const vk_backend_blur_t *request, vk_layer_target_t *layer)
{
    if(!request) return false;
    if(request->radius == 0) return true;
    if(surface == NULL || surface->pixels == NULL || surface->scratch == NULL ||
       request->radius > VK_BACKEND_SOFTWARE_BLUR_LIMIT ||
       surface->width <= 0 || surface->height <= 0 || surface->stride < surface->width ||
       (size_t)surface->height > SIZE_MAX / sizeof(uint16_t) / (size_t)surface->stride) return false;

    const vk_backend_rect_t frame = {0, 0, surface->width, surface->height};
    vk_backend_shape_t shape = request->shape;
    shape.corners = vk_backend_normalize_corners(shape.corners, shape.bounds.w, shape.bounds.h);
    vk_backend_rect_t area = vk_backend_intersection(vk_backend_intersection(shape.bounds, shape.clip), frame);
    if(layer) {
        if(!layer->pixels || !layer->alpha || layer->w <= 0 || layer->h <= 0 ||
           (size_t)layer->h > SIZE_MAX / sizeof(uint16_t) / (size_t)layer->w) return false;
        area = vk_backend_intersection(area, (vk_backend_rect_t){layer->ox, layer->oy, layer->w, layer->h});
    }
    if(area.w <= 0 || area.h <= 0) return true;

    int32_t radius = request->radius;
    int32_t top = vk_backend_max_i32(0, area.y - radius);
    int32_t bottom = area.y + area.h - 1;
    bottom += vk_backend_min_i32(radius, surface->height - 1 - bottom);
    if((size_t)(bottom - top + 1) > surface->scratch_pixels / (size_t)area.w) return false;
    int32_t left_edge = vk_backend_max_i32(0, area.x - radius);
    int32_t right_edge = area.x + vk_backend_min_i32(radius, surface->width - 1 - area.x);
    for(int32_t y = top; y <= bottom; y++) {
        const uint16_t *source = surface->pixels + (size_t)y * (size_t)surface->stride;
        uint16_t *out = surface->scratch + (size_t)(y - top) * (size_t)area.w;
        int32_t left = left_edge, right = right_edge;
        vk_backend_rgb_sum_t sum = {0};
        for(int32_t x = left; x <= right; x++) vk_backend_accumulate(&sum, source[x]);
        for(int32_t i = 0; i < area.w; i++) {
            out[i] = vk_backend_average(sum, (uint32_t)(right - left + 1));
            if(area.x + i >= radius) vk_backend_subtract(&sum, source[left++]);
            if(right < surface->width - 1) vk_backend_accumulate(&sum, source[++right]);
        }
    }

    /* Consume adjacent columns together. One accumulator per lane keeps
     * scratch reads and output writes sequential even on external RAM. */
    enum { LANES = 16 };
    const bool rounded = shape.corners.top_left || shape.corners.top_right ||
                         shape.corners.bottom_left || shape.corners.bottom_right;
    for(int32_t first_x = 0; first_x < area.w; ) {
        const int32_t n = vk_backend_min_i32(LANES, area.w - first_x);
        vk_backend_rgb_sum_t sums[LANES] = {0};
        int32_t first = top, last = area.y + vk_backend_min_i32(radius, bottom - area.y);
        const uint16_t *base = surface->scratch + first_x;
        for(int32_t y = first; y <= last; y++) {
            const uint16_t *row = base + (size_t)(y - top) * (size_t)area.w;
            for(int32_t i = 0; i < n; i++) vk_backend_accumulate(&sums[i], row[i]);
        }
        for(int32_t y = area.y; y < area.y + area.h; y++) {
            for(int32_t i = 0; i < n; i++) {
                uint8_t coverage = rounded ? vk_backend_rounded_coverage(shape, area.x + first_x + i, y) : 255u;
                if(coverage != 0) {
                    uint16_t *out = surface->pixels + (size_t)y * (size_t)surface->stride + area.x + first_x + i;
                    uint16_t pixel = vk_backend_average(sums[i], (uint32_t)(last - first + 1));
                    if(layer) {
                        const size_t pos = (size_t)(y - layer->oy) * (size_t)layer->w +
                                           (size_t)(area.x + first_x + i - layer->ox);
                        layer->alpha[pos] = coverage;
                        out = layer->pixels + pos;
                    } else if(coverage < 255) {
                        vk_backend_rgb_sum_t original = {0}, filtered = {0};
                        vk_backend_accumulate(&original, *out);
                        vk_backend_accumulate(&filtered, pixel);
                        uint32_t retain = 255u - coverage;
                        vk_backend_rgb_sum_t blended = {
                            original.red * retain + filtered.red * coverage,
                            original.green * retain + filtered.green * coverage,
                            original.blue * retain + filtered.blue * coverage
                        };
                        pixel = vk_backend_average(blended, 255);
                    }
                    *out = pixel;
                }
            }
            if(y - top >= radius) {
                const uint16_t *row = base + (size_t)(first++ - top) * (size_t)area.w;
                for(int32_t i = 0; i < n; i++) vk_backend_subtract(&sums[i], row[i]);
            }
            if(last < bottom) {
                const uint16_t *row = base + (size_t)(++last - top) * (size_t)area.w;
                for(int32_t i = 0; i < n; i++) vk_backend_accumulate(&sums[i], row[i]);
            }
        }
        first_x += n;
    }
    return true;
}

static uint16_t vk_layer_to565(uint32_t r8, uint32_t g8, uint32_t b8)
{
    return (uint16_t)(((r8 >> 3) << 11) | ((g8 >> 2) << 5) | (b8 >> 3));
}

static void vk_layer_from565(uint16_t px, uint32_t *r8, uint32_t *g8, uint32_t *b8)
{
    uint32_t r5 = (px >> 11) & 0x1Fu;
    uint32_t g6 = (px >> 5) & 0x3Fu;
    uint32_t b5 = px & 0x1Fu;
    *r8 = (r5 << 3) | (r5 >> 2);
    *g8 = (g6 << 2) | (g6 >> 4);
    *b8 = (b5 << 3) | (b5 >> 2);
}

static void vk_layer_blend_pixel(uint16_t *dst_px, uint8_t *dst_a,
                                 uint32_t sr, uint32_t sg, uint32_t sb, uint32_t sa)
{
    if(sa == 0u) return;
    uint32_t da = *dst_a;
    if(da == 0u || sa >= 255u) {
        *dst_px = vk_layer_to565(sr, sg, sb);
        *dst_a = (uint8_t)(sa >= 255u ? 255u : sa);
        return;
    }
    uint32_t dr, dg, db;
    vk_layer_from565(*dst_px, &dr, &dg, &db);
    uint32_t isa = 255u - sa;
    if(da == 255u) {
        /* The destination stays opaque. Cancel the common factor of 255
         * before rounding so the compiler can use constant divisors. */
        *dst_px = vk_layer_to565((sr * sa + dr * isa + 127u) / 255u,
                                 (sg * sa + dg * isa + 127u) / 255u,
                                 (sb * sa + db * isa + 127u) / 255u);
        return;
    }
    uint32_t out_a = sa + da - (sa * da + 127u) / 255u;
    if(out_a == 0u) {
        *dst_px = 0u;
        *dst_a = 0u;
        return;
    }
    uint32_t denom = out_a * 255u;
    uint32_t r = (sr * sa * 255u + dr * da * isa + denom / 2u) / denom;
    uint32_t g = (sg * sa * 255u + dg * da * isa + denom / 2u) / denom;
    uint32_t b = (sb * sa * 255u + db * da * isa + denom / 2u) / denom;
    if(r > 255u) r = 255u;
    if(g > 255u) g = 255u;
    if(b > 255u) b = 255u;
    *dst_px = vk_layer_to565(r, g, b);
    *dst_a = (uint8_t)out_a;
}

static void vk_layer_clip_reset(void *self)
{
    vk_layer_target_t *t = (vk_layer_target_t *)self;
    if(t == NULL) return;
    t->clip_x = t->ox;
    t->clip_y = t->oy;
    t->clip_w = t->w > 0 ? t->w : 0;
    t->clip_h = t->h > 0 ? t->h : 0;
    t->clip_empty = (t->clip_w <= 0 || t->clip_h <= 0);
}

static void vk_layer_set_clip(void *self, int32_t x, int32_t y, int32_t w, int32_t h)
{
    vk_layer_target_t *t = (vk_layer_target_t *)self;
    if(t == NULL) return;
    if(t->clip_empty || w <= 0 || h <= 0 || t->clip_w <= 0 || t->clip_h <= 0) {
        t->clip_x = 0; t->clip_y = 0; t->clip_w = 0; t->clip_h = 0;
        t->clip_empty = true;
        return;
    }
    vk_backend_rect_t inter = vk_backend_intersection(
        (vk_backend_rect_t){t->clip_x, t->clip_y, t->clip_w, t->clip_h},
        (vk_backend_rect_t){x, y, w, h});
    t->clip_x = inter.x;
    t->clip_y = inter.y;
    t->clip_w = inter.w;
    t->clip_h = inter.h;
    t->clip_empty = (inter.w <= 0 || inter.h <= 0);
}

static vk_backend_rect_t vk_layer_clamp(const vk_layer_target_t *t, int32_t x, int32_t y, int32_t w, int32_t h)
{
    if(t == NULL || t->pixels == NULL || t->alpha == NULL || t->clip_empty ||
       w <= 0 || h <= 0 || t->w <= 0 || t->h <= 0)
        return (vk_backend_rect_t){0};
    vk_backend_rect_t layer_rect = {t->ox, t->oy, t->w, t->h};
    vk_backend_rect_t clip_rect = {t->clip_x, t->clip_y, t->clip_w, t->clip_h};
    vk_backend_rect_t draw_rect = {x, y, w, h};
    return vk_backend_intersection(vk_backend_intersection(layer_rect, clip_rect), draw_rect);
}

static void vk_layer_fill(void *self, int32_t x, int32_t y, int32_t w, int32_t h,
                          uint32_t rgba, uint8_t opa)
{
    vk_layer_target_t *t = (vk_layer_target_t *)self;
    if(opa == 0u) return;
    vk_backend_rect_t r = vk_layer_clamp(t, x, y, w, h);
    if(r.w <= 0 || r.h <= 0) return;

    uint32_t sr = (rgba >> 24) & 0xFFu;
    uint32_t sg = (rgba >> 16) & 0xFFu;
    uint32_t sb = (rgba >>  8) & 0xFFu;
    for(int32_t py = r.y; py < r.y + r.h; py++) {
        size_t row_off = (size_t)(py - t->oy) * (size_t)t->w + (size_t)(r.x - t->ox);
        for(int32_t px = 0; px < r.w; px++) {
            vk_layer_blend_pixel(&t->pixels[row_off + (size_t)px],
                                 &t->alpha[row_off + (size_t)px], sr, sg, sb, opa);
        }
    }
}

static void vk_layer_blit_a8(void *self, int32_t dx, int32_t dy,
                             const uint8_t *mask, int32_t mw, int32_t mh, int32_t stride,
                             uint32_t rgba, uint8_t opa)
{
    vk_layer_target_t *t = (vk_layer_target_t *)self;
    if(mask == NULL || opa == 0u || stride <= 0) return;
    vk_backend_rect_t r = vk_layer_clamp(t, dx, dy, mw, mh);
    if(r.w <= 0 || r.h <= 0) return;

    uint32_t sr = (rgba >> 24) & 0xFFu;
    uint32_t sg = (rgba >> 16) & 0xFFu;
    uint32_t sb = (rgba >>  8) & 0xFFu;
    for(int32_t py = r.y; py < r.y + r.h; py++) {
        const uint8_t *srow = mask + (size_t)(py - dy) * (size_t)stride;
        size_t row_off = (size_t)(py - t->oy) * (size_t)t->w;
        for(int32_t px = r.x; px < r.x + r.w; px++) {
            uint32_t a = srow[px - dx];
            if(opa < 255u) a = a * opa / 255u;
            if(a == 0u) continue;
            size_t di = row_off + (size_t)(px - t->ox);
            vk_layer_blend_pixel(&t->pixels[di], &t->alpha[di], sr, sg, sb, a);
        }
    }
}

static void vk_layer_blit_rgba(void *self, int32_t dx, int32_t dy,
                               const uint8_t *src, int32_t w, int32_t h, int32_t stride,
                               uint8_t opa)
{
    vk_layer_target_t *t = (vk_layer_target_t *)self;
    if(src == NULL || opa == 0u || stride <= 0) return;
    vk_backend_rect_t r = vk_layer_clamp(t, dx, dy, w, h);
    if(r.w <= 0 || r.h <= 0) return;

    for(int32_t py = r.y; py < r.y + r.h; py++) {
        const uint8_t *srow = src + (size_t)(py - dy) * (size_t)stride;
        size_t row_off = (size_t)(py - t->oy) * (size_t)t->w;
        for(int32_t px = r.x; px < r.x + r.w; px++) {
            const uint8_t *p = srow + (size_t)(px - dx) * 4u;
            uint32_t a = p[3];
            if(opa < 255u) a = a * opa / 255u;
            if(a == 0u) continue;
            size_t di = row_off + (size_t)(px - t->ox);
            vk_layer_blend_pixel(&t->pixels[di], &t->alpha[di], p[2], p[1], p[0], a);
        }
    }
}

/* Keep the two source planes in their native representation. In particular
 * an empty destination needs no expansion or alpha normalization. */
static void vk_layer_blit_rgb565a8(void *self, int32_t dx, int32_t dy,
                                  const uint8_t *rgb, int32_t stride,
                                  const uint8_t *alpha, int32_t alpha_stride,
                                  int32_t w, int32_t h, uint8_t opa)
{
    vk_layer_target_t *t = self;
    if(!rgb || !opa || w <= 0 || stride / 2 < w || (alpha && alpha_stride < w)) return;
    vk_backend_rect_t r = vk_layer_clamp(t, dx, dy, w, h);
    if(r.w <= 0 || r.h <= 0) return;
    for(int32_t y = r.y; y < r.y + r.h; ++y) {
        size_t row = (size_t)(y - dy);
        const uint8_t *src = rgb + row * stride + (size_t)(r.x - dx) * 2;
        const uint8_t *mask = alpha ? alpha + row * alpha_stride + (r.x - dx) : NULL;
        size_t off = (size_t)(y - t->oy) * t->w + (r.x - t->ox);
        for(int32_t i = 0; i < r.w; ++i) {
            uint32_t a = mask ? mask[i] : 255u;
            if(opa < 255u) a = a * opa / 255u;
            if(!a) continue;
            uint16_t px = (uint16_t)(src[2*i] | ((uint16_t)src[2*i+1] << 8));
            size_t j = off + i;
            if(a == 255u || t->alpha[j] == 0) {
                t->pixels[j] = px;
                t->alpha[j] = (uint8_t)a;
            } else {
                uint32_t red, green, blue;
                vk_layer_from565(px, &red, &green, &blue);
                vk_layer_blend_pixel(t->pixels+j, t->alpha+j, red, green, blue, a);
            }
        }
    }
}

static void vk_layer_blit_rgb565(void *self, int32_t dx, int32_t dy,
                                const uint8_t *rgb, int32_t w, int32_t h,
                                int32_t stride, uint8_t opa)
{
    vk_layer_blit_rgb565a8(self, dx, dy, rgb, stride, NULL, 0, w, h, opa);
}

static const vk_draw_ops_t vk_layer_draw_ops = {
    .fill = vk_layer_fill,
    .blit_a8 = vk_layer_blit_a8,
    .blit_rgba = vk_layer_blit_rgba,
    .blit_rgb565 = vk_layer_blit_rgb565,
    .blit_rgb565a8 = vk_layer_blit_rgb565a8,
    .set_clip = vk_layer_set_clip,
    .clip_reset = vk_layer_clip_reset,
};

static bool vk_layer_init(vk_layer_target_t *layer, vk_backend_layer_surface_t *surface,
                          int32_t origin_x, int32_t origin_y, int32_t w, int32_t h,
                          bool clear)
{
    if(layer == NULL || surface == NULL || surface->pixels == NULL || surface->alpha == NULL ||
       w <= 0 || h <= 0)
        return false;
    uint64_t pixels_needed = (uint64_t)w * (uint64_t)h;
    if(pixels_needed > (uint64_t)surface->pixel_capacity || pixels_needed > (uint64_t)SIZE_MAX)
        return false;

    if(clear) memset(surface->alpha, 0, (size_t)pixels_needed);
    layer->pixels = surface->pixels;
    layer->alpha = surface->alpha;
    layer->ox = origin_x;
    layer->oy = origin_y;
    layer->w = w;
    layer->h = h;
    vk_layer_clip_reset(layer);
    return true;
}

bool vk_backend_layer_target_init(vk_layer_target_t *layer,
                                  vk_backend_layer_surface_t *surface,
                                  int32_t origin_x, int32_t origin_y,
                                  int32_t w, int32_t h)
{
    return vk_layer_init(layer, surface, origin_x, origin_y, w, h, true);
}

vk_draw_target_t vk_backend_layer_target_draw(vk_layer_target_t *layer)
{
    return (vk_draw_target_t){ .ops = layer != NULL ? &vk_layer_draw_ops : NULL, .self = layer };
}

/* While assets is set the pass is empty or holds exactly one borrowed image.
 * Any other draw permanently switches this pass to the ordinary scratch layer. */
static void vk_layer_use_surface(vk_backend_layer_pass_t *pass)
{
    vk_layer_target_t *layer = &pass->layer;
    vk_backend_layer_blit_t *b = &pass->blit;
    b->pixels = layer->pixels;
    b->alpha = layer->alpha;
    b->src_x = layer->ox;
    b->src_y = layer->oy;
    b->src_w = layer->w;
    b->src_h = layer->h;
    pass->assets = NULL;
}

static vk_layer_target_t *vk_layer_materialize(vk_backend_layer_pass_t *pass)
{
    vk_layer_target_t *layer = &pass->layer;
    if(!pass->assets) return layer;
    const vk_backend_layer_blit_t *b = &pass->blit;
    memset(layer->alpha, 0, (size_t)layer->w * layer->h);
    if(b->pixels) {
        /* The first draw was unclipped. Later clip changes apply only to
         * subsequent draws. Replay just the image, never the subtree. */
        vk_layer_target_t full = *layer;
        vk_layer_clip_reset(&full);
        vk_layer_blit_rgb565a8(&full, b->src_x, b->src_y, (const uint8_t *)b->pixels,
                              2 * b->src_w, b->alpha, b->src_w, b->src_w, b->src_h, 255);
    }
    vk_layer_use_surface(pass);
    return layer;
}

static bool vk_layer_contains(const vk_backend_layer_pass_t *pass, const uint8_t *data, size_t n)
{
    uintptr_t base = (uintptr_t)pass->assets, addr = (uintptr_t)data;
    return data && addr >= base && n <= pass->asset_bytes && addr - base <= pass->asset_bytes - n;
}

static void vk_pass_rgb565a8(void *self, int32_t x, int32_t y, const uint8_t *rgb, int32_t stride,
                            const uint8_t *alpha, int32_t alpha_stride, int32_t w, int32_t h,
                            uint8_t opa)
{
    vk_backend_layer_pass_t *pass = self;
    vk_backend_layer_blit_t *b = &pass->blit;
    if(pass->assets && !b->pixels && opa == 255 && w > 0 && h > 0 && w <= INT32_MAX / 2 &&
       stride == w * 2 && alpha_stride == w && !((uintptr_t)rgb & 1u) &&
       (size_t)h <= SIZE_MAX / (size_t)stride &&
       vk_layer_contains(pass, rgb, (size_t)stride * h) &&
       vk_layer_contains(pass, alpha, (size_t)w * h)) {
        vk_backend_rect_t r = vk_layer_clamp(&pass->layer, x, y, w, h);
        if(r.w == w && r.h == h && r.x == x && r.y == y) {
            b->pixels = (const uint16_t *)rgb;
            b->alpha = alpha;
            b->src_x = x;
            b->src_y = y;
            b->src_w = w;
            b->src_h = h;
            return;
        }
    }
    vk_layer_blit_rgb565a8(vk_layer_materialize(pass), x, y, rgb, stride, alpha, alpha_stride, w, h, opa);
}

static void vk_pass_fill(void *self, int32_t x, int32_t y, int32_t w, int32_t h,
                         uint32_t color, uint8_t opa)
{
    vk_layer_fill(vk_layer_materialize(self), x, y, w, h, color, opa);
}

static void vk_pass_a8(void *self, int32_t x, int32_t y, const uint8_t *mask,
                       int32_t w, int32_t h, int32_t stride, uint32_t color, uint8_t opa)
{
    vk_layer_blit_a8(vk_layer_materialize(self), x, y, mask, w, h, stride, color, opa);
}

static void vk_pass_rgba(void *self, int32_t x, int32_t y, const uint8_t *src,
                         int32_t w, int32_t h, int32_t stride, uint8_t opa)
{
    vk_layer_blit_rgba(vk_layer_materialize(self), x, y, src, w, h, stride, opa);
}

static void vk_pass_rgb565(void *self, int32_t x, int32_t y, const uint8_t *src,
                           int32_t w, int32_t h, int32_t stride, uint8_t opa)
{
    vk_layer_blit_rgb565(vk_layer_materialize(self), x, y, src, w, h, stride, opa);
}

static const vk_draw_ops_t vk_pass_ops = {
    .fill = vk_pass_fill, .blit_a8 = vk_pass_a8, .blit_rgba = vk_pass_rgba,
    .blit_rgb565 = vk_pass_rgb565, .blit_rgb565a8 = vk_pass_rgb565a8,
    /* layer is the first member. Clip changes alone never require pixels. */
    .set_clip = vk_layer_set_clip, .clip_reset = vk_layer_clip_reset,
};

vk_draw_target_t vk_backend_layer_pass_begin(vk_backend_layer_pass_t *pass,
                                            const vk_backend_effects_t *effects,
                                            const void *assets, size_t asset_bytes)
{
    if(!pass || !effects) return (vk_draw_target_t){0};
    vk_backend_layer_blit_t *b = &pass->blit;
    const uint16_t one = 1;
    bool defer = assets && asset_bytes && *(const uint8_t *)&one &&
                 (b->rotate_decideg || b->scale_x != 1000 || b->scale_y != 1000) &&
                 !effects->blit_layer && !effects->backdrop_blur && !effects->backdrop_surface &&
                 !effects->round_rect && !effects->shadow;
    /* Reserve the usual fallback capacity even if no pixel will be written. */
    if(!vk_layer_init(&pass->layer, effects->fast_layer_surface, b->src_x, b->src_y,
                      b->src_w, b->src_h, !defer) &&
       !vk_layer_init(&pass->layer, effects->layer_surface, b->src_x, b->src_y,
                      b->src_w, b->src_h, !defer))
        return (vk_draw_target_t){0};
    if(!defer) {
        vk_layer_use_surface(pass);
        return vk_backend_layer_target_draw(&pass->layer);
    }
    pass->assets = assets;
    pass->asset_bytes = asset_bytes;
    b->pixels = NULL;
    b->alpha = NULL;
    return (vk_draw_target_t){.ops = &vk_pass_ops, .self = pass};
}

bool vk_backend_transform_bounds(vk_backend_rect_t src, int32_t pivot_x2, int32_t pivot_y2,
                                 int16_t scale_x, int16_t scale_y, int32_t rotate_decideg,
                                 vk_backend_rect_t *out)
{
    if(out == NULL || src.w <= 0 || src.h <= 0 || scale_x <= 0 || scale_y <= 0) {
        if(out != NULL) *out = (vk_backend_rect_t){0};
        return false;
    }
    if(rotate_decideg == 0 && scale_x == 1000 && scale_y == 1000) {
        *out = src;
        return true;
    }

    int32_t sin_q15 = 0, cos_q15 = 0;
    vk_sincos_q15(rotate_decideg, &sin_q15, &cos_q15);

    const int64_t cx[2] = { src.x, (int64_t)src.x + src.w };
    const int64_t cy[2] = { src.y, (int64_t)src.y + src.h };
    int64_t min_x = INT64_MAX, max_x = INT64_MIN;
    int64_t min_y = INT64_MAX, max_y = INT64_MIN;

    for(int ix = 0; ix < 2; ix++) {
        for(int iy = 0; iy < 2; iy++) {
            int64_t dx2 = cx[ix] * 2 - pivot_x2;
            int64_t dy2 = cy[iy] * 2 - pivot_y2;
            int64_t sx2 = dx2 * (int64_t)scale_x;
            int64_t sy2 = dy2 * (int64_t)scale_y;
            int64_t num_rx = sx2 * (int64_t)cos_q15 - sy2 * (int64_t)sin_q15;
            int64_t num_ry = sx2 * (int64_t)sin_q15 + sy2 * (int64_t)cos_q15;
            int64_t den = (int64_t)2000 * 32767;
            int64_t px = ((int64_t)pivot_x2 * den / 2 + num_rx);
            int64_t py = ((int64_t)pivot_y2 * den / 2 + num_ry);
            int64_t fx = px >= 0 ? px / den : -((-px + den - 1) / den);
            int64_t cx_i = px >= 0 ? (px + den - 1) / den : -((-px) / den);
            int64_t fy = py >= 0 ? py / den : -((-py + den - 1) / den);
            int64_t cy_i = py >= 0 ? (py + den - 1) / den : -((-py) / den);
            if(fx < min_x) min_x = fx;
            if(cx_i > max_x) max_x = cx_i;
            if(fy < min_y) min_y = fy;
            if(cy_i > max_y) max_y = cy_i;
        }
    }

    min_x -= 2;
    min_y -= 2;
    max_x += 2;
    max_y += 2;
    int64_t w = max_x - min_x;
    int64_t h = max_y - min_y;
    if(min_x < INT32_MIN / 2 || min_y < INT32_MIN / 2 ||
       w <= 0 || h <= 0 || w > INT32_MAX / 2 || h > INT32_MAX / 2) {
        *out = (vk_backend_rect_t){0};
        return false;
    }
    *out = (vk_backend_rect_t){(int32_t)min_x, (int32_t)min_y, (int32_t)w, (int32_t)h};
    return true;
}

/* Borrowed planes may have byte storage. Copy the native representation
 * without a typed load or an out-of-line memcpy for every filter tap. */
static inline uint16_t vk_layer_pixel(const uint16_t *pixels, size_t index)
{
    const unsigned char *src = (const unsigned char *)pixels + index * sizeof(uint16_t);
    uint16_t pixel;
    unsigned char *dst = (unsigned char *)&pixel;
    dst[0] = src[0];
    dst[1] = src[1];
    return pixel;
}

static void vk_layer_sample_premul(const vk_backend_layer_blit_t *req, int32_t tx, int32_t ty,
                                   uint32_t *pr, uint32_t *pg, uint32_t *pb, uint32_t *pa)
{
    if(tx < 0 || ty < 0 || tx >= req->src_w || ty >= req->src_h) {
        *pr = *pg = *pb = *pa = 0u;
        return;
    }
    size_t idx = (size_t)ty * (size_t)req->src_w + (size_t)tx;
    uint32_t a = req->alpha[idx];
    if(a == 0u) {
        *pr = *pg = *pb = *pa = 0u;
        return;
    }
    uint32_t r, g, b;
    vk_layer_from565(vk_layer_pixel(req->pixels, idx), &r, &g, &b);
    *pr = r * a;
    *pg = g * a;
    *pb = b * a;
    *pa = a;
}

static int64_t vk_layer_floor_div(int64_t num, int64_t den)
{
    if(den < 0) { num = -num; den = -den; }
    return num >= 0 ? num / den : -((-num + den - 1) / den);
}

static int64_t vk_layer_floor_shift16(int64_t v)
{
    return v >= 0 ? (v >> 16) : -(((-v - 1) >> 16) + 1);
}

static int64_t vk_layer_round_div(int64_t num, int64_t den)
{
    if(den < 0) { num = -num; den = -den; }
    return num >= 0 ? (num + den / 2) / den : -((-num + den / 2) / den);
}

bool vk_backend_transform_inv_point(int32_t x, int32_t y, int32_t pivot_x2, int32_t pivot_y2,
                                    int16_t scale_x, int16_t scale_y, int32_t rotate_decideg,
                                    int32_t *out_x, int32_t *out_y)
{
    if(out_x == NULL || out_y == NULL || scale_x <= 0 || scale_y <= 0)
        return false;
    if(rotate_decideg == 0 && scale_x == 1000 && scale_y == 1000) {
        *out_x = x;
        *out_y = y;
        return true;
    }

    int32_t sin_q15 = 0, cos_q15 = 0;
    vk_sincos_q15(rotate_decideg, &sin_q15, &cos_q15);

    int64_t x2 = (int64_t)x * 2 - (int64_t)pivot_x2;
    int64_t y2 = (int64_t)y * 2 - (int64_t)pivot_y2;
    int64_t rx2 = x2 * (int64_t)cos_q15 + y2 * (int64_t)sin_q15;
    int64_t ry2 = -x2 * (int64_t)sin_q15 + y2 * (int64_t)cos_q15;

    int64_t den_x = (int64_t)32767 * (int64_t)scale_x;
    int64_t den_y = (int64_t)32767 * (int64_t)scale_y;
    int64_t ux = vk_layer_round_div((int64_t)pivot_x2 * den_x + rx2 * 1000, den_x * 2);
    int64_t uy = vk_layer_round_div((int64_t)pivot_y2 * den_y + ry2 * 1000, den_y * 2);
    if(ux < INT32_MIN || ux > INT32_MAX || uy < INT32_MIN || uy > INT32_MAX)
        return false;

    *out_x = (int32_t)ux;
    *out_y = (int32_t)uy;
    return true;
}

void vk_backend_layer_apply_round_clip(vk_layer_target_t *layer, vk_backend_rect_t clip_rect,
                                       vk_backend_corners_t corners)
{
    if(layer == NULL || layer->alpha == NULL || layer->w <= 0 || layer->h <= 0 ||
       clip_rect.w <= 0 || clip_rect.h <= 0)
        return;

    int64_t clip_r = (int64_t)clip_rect.x + clip_rect.w;
    int64_t clip_b = (int64_t)clip_rect.y + clip_rect.h;
    bool has_corners = corners.top_left != 0u || corners.top_right != 0u ||
                       corners.bottom_right != 0u || corners.bottom_left != 0u;
    if(!has_corners) {
        if(layer->ox >= clip_rect.x && layer->oy >= clip_rect.y &&
           (int64_t)layer->ox + layer->w <= clip_r && (int64_t)layer->oy + layer->h <= clip_b)
            return;
        for(int32_t ly = 0; ly < layer->h; ly++) {
            int64_t sy = (int64_t)layer->oy + ly;
            size_t row = (size_t)ly * (size_t)layer->w;
            if(sy < clip_rect.y || sy >= clip_b) {
                memset(layer->alpha + row, 0, (size_t)layer->w);
                continue;
            }
            for(int32_t lx = 0; lx < layer->w; lx++) {
                int64_t sx = (int64_t)layer->ox + lx;
                if(sx < clip_rect.x || sx >= clip_r) layer->alpha[row + (size_t)lx] = 0u;
            }
        }
        return;
    }

    const vk_backend_shape_t shape = {
        .bounds = clip_rect,
        .clip = clip_rect,
        .corners = vk_backend_normalize_corners(corners, clip_rect.w, clip_rect.h),
    };
    for(int32_t ly = 0; ly < layer->h; ly++) {
        int64_t sy = (int64_t)layer->oy + ly;
        size_t row = (size_t)ly * (size_t)layer->w;
        if(sy < clip_rect.y || sy >= clip_b || sy < INT32_MIN || sy > INT32_MAX) {
            memset(layer->alpha + row, 0, (size_t)layer->w);
            continue;
        }
        for(int32_t lx = 0; lx < layer->w; lx++) {
            int64_t sx = (int64_t)layer->ox + lx;
            if(sx < clip_rect.x || sx >= clip_r || sx < INT32_MIN || sx > INT32_MAX) {
                layer->alpha[row + (size_t)lx] = 0u;
                continue;
            }
            uint8_t cov = vk_backend_rounded_coverage(shape, (int32_t)sx, (int32_t)sy);
            if(cov == 0u) layer->alpha[row + (size_t)lx] = 0u;
            else if(cov < 255u) {
                size_t idx = row + (size_t)lx;
                layer->alpha[idx] = (uint8_t)((uint32_t)layer->alpha[idx] * cov / 255u);
            }
        }
    }
}

/* A bilinear footprint can touch the source only for -1 <= u < width
 * and -1 <= v < height. Intersect the two intervals in the same Q20
 * coordinates as the sampler, retaining fractional coverage at both edges. */
static bool layer_row_interval(int64_t q, int64_t step, int32_t size,
                               int32_t *first, int32_t *end)
{
    const int64_t one = 1048576;
    const int64_t limit = ((int64_t)size + 1) * one;
    q += one;
    if(step < 0) {
        q = limit - 1 - q;
        step = -step;
    }
    if(q >= limit) return false;
    if(step == 0) return q >= 0;
    const int64_t last = q + (*end - 1) * step;
    if(last < 0) return false;
    if(q < 0) {
        int64_t start = 1 + (-q - 1) / step;
        if(start > *first) *first = (int32_t)start;
    }
    if(last >= limit) *end = (int32_t)(1 + (limit - 1 - q) / step);
    return *first < *end;
}

static void vk_layer_composite(const vk_draw_target_t *target, const vk_backend_effects_t *effects,
                               const vk_backend_layer_blit_t *request, vk_backend_rect_t logical)
{
    if(request == NULL || request->pixels == NULL || request->alpha == NULL ||
       request->src_w <= 0 || request->src_h <= 0 ||
       request->opacity == 0u || request->scale_x <= 0 || request->scale_y <= 0)
        return;

    if(effects != NULL && effects->blit_layer != NULL &&
       effects->blit_layer(effects->user, request))
        return;

    vk_backend_rect_t dst_bounds;
    if(!vk_backend_transform_bounds(
           logical,
           request->pivot_x2, request->pivot_y2,
           request->scale_x, request->scale_y, request->rotate_decideg, &dst_bounds))
        return;

    vk_backend_rect_t area = vk_backend_intersection(dst_bounds, request->clip);
    if(area.w <= 0 || area.h <= 0) return;

    if(target == NULL || target->ops == NULL) return;
    vk_draw_target_t resolved = *target;
    uint8_t bgra[VK_BACKEND_MASK_CHUNK * 4];

    if(request->rotate_decideg == 0 && request->scale_x == 1000 && request->scale_y == 1000) {
        for(int32_t y = area.y; y < area.y + area.h; y++) {
            size_t srow = (size_t)(y - request->src_y) * (size_t)request->src_w;
            for(int32_t x = area.x; x < area.x + area.w; ) {
                int32_t count = vk_backend_min_i32(VK_BACKEND_MASK_CHUNK, area.x + area.w - x);
                for(int32_t i = 0; i < count; i++) {
                    size_t si = srow + (size_t)(x + i - request->src_x);
                    uint8_t *p = bgra + (size_t)i * 4u;
                    uint8_t sa = request->alpha[si];
                    if(sa == 0u) {
                        p[0] = p[1] = p[2] = p[3] = 0u;
                        continue;
                    }
                    uint32_t r, g, b;
                    vk_layer_from565(request->pixels[si], &r, &g, &b);
                    p[0] = (uint8_t)b;
                    p[1] = (uint8_t)g;
                    p[2] = (uint8_t)r;
                    p[3] = sa;
                }
                vk_draw_blit_rgba(&resolved, x, y, bgra, count, 1, count * 4, request->opacity);
                x += count;
            }
        }
        return;
    }

    int32_t sin_q15 = 0, cos_q15 = 0;
    vk_sincos_q15(request->rotate_decideg, &sin_q15, &cos_q15);
    int64_t den_u = (int64_t)32767 * (int64_t)request->scale_x;
    int64_t den_v = (int64_t)32767 * (int64_t)request->scale_y;
    int64_t base_u_q20 = ((int64_t)request->pivot_x2 - 2 * (int64_t)request->src_x - 1) * 524288;
    int64_t base_v_q20 = ((int64_t)request->pivot_y2 - 2 * (int64_t)request->src_y - 1) * 524288;
    int64_t du_dx_q20 = vk_layer_floor_div((int64_t)cos_q15 * 2 * 1000 * 524288, den_u);
    int64_t dv_dx_q20 = vk_layer_floor_div(-(int64_t)sin_q15 * 2 * 1000 * 524288, den_v);

    /* Start each row at the same phase as an unclipped draw. Rounding the
     * inverse map again at the clip edge changes some bilinear weights. */
    const int64_t vx2 = (int64_t)dst_bounds.x * 2 + 1 - request->pivot_x2;
    const int64_t skipped = (int64_t)area.x - dst_bounds.x;
    base_u_q20 += skipped * du_dx_q20;
    base_v_q20 += skipped * dv_dx_q20;

    const uint16_t *src_px = request->pixels;
    const uint8_t  *src_al = request->alpha;
    const int32_t src_w = request->src_w;
    const int32_t src_h = request->src_h;
    const int32_t src_w_m1 = src_w - 1;
    const int32_t src_h_m1 = src_h - 1;

    for(int32_t y = area.y; y < area.y + area.h; y++) {
        int64_t vy2 = (int64_t)y * 2 + 1 - request->pivot_y2;
        int64_t u_q20 = base_u_q20 + vk_layer_floor_div((vx2 * cos_q15 + vy2 * sin_q15) * 1000 * 524288, den_u);
        int64_t v_q20 = base_v_q20 + vk_layer_floor_div((-vx2 * sin_q15 + vy2 * cos_q15) * 1000 * 524288, den_v);

        int32_t first = 0, end = area.w;
        if(!layer_row_interval(u_q20, du_dx_q20, src_w, &first, &end) ||
           !layer_row_interval(v_q20, dv_dx_q20, src_h, &first, &end)) continue;
        u_q20 += first * du_dx_q20;
        v_q20 += first * dv_dx_q20;
        for(int32_t x = area.x + first; x < area.x + end; ) {
            int32_t count = vk_backend_min_i32(VK_BACKEND_MASK_CHUNK, area.x + end - x);
            for(int32_t i = 0; i < count; i++) {
                int64_t u = u_q20 >> 4;
                int64_t v = v_q20 >> 4;
                u_q20 += du_dx_q20;
                v_q20 += dv_dx_q20;

                int64_t tx0 = vk_layer_floor_shift16(u);
                int64_t ty0 = vk_layer_floor_shift16(v);
                uint8_t *p = bgra + (size_t)i * 4u;
                uint32_t fx = (uint32_t)((u - tx0 * 65536) >> 8);
                uint32_t fy = (uint32_t)((v - ty0 * 65536) >> 8);
                uint32_t ifx = 256u - fx;
                uint32_t ify = 256u - fy;
                uint32_t w00 = ifx * ify;
                uint32_t w10 = fx * ify;
                uint32_t w01 = ifx * fy;
                uint32_t w11 = fx * fy;

                int32_t sx0 = (int32_t)tx0, sy0 = (int32_t)ty0;

                /* Fast interior path: all 4 texels in-bounds -> zero bounds checks & 32-bit math */
                if(sx0 >= 0 && sy0 >= 0 && sx0 < src_w_m1 && sy0 < src_h_m1) {
                    size_t row0 = (size_t)sy0 * (size_t)src_w + (size_t)sx0;
                    size_t row1 = row0 + (size_t)src_w;
                    uint32_t a00 = src_al[row0];
                    uint32_t a10 = src_al[row0 + 1u];
                    uint32_t a01 = src_al[row1];
                    uint32_t a11 = src_al[row1 + 1u];
                    if((a00 | a10 | a01 | a11) == 0u) {
                        p[0] = p[1] = p[2] = p[3] = 0u;
                        continue;
                    }
                    if((a00 & a10 & a01 & a11) == 255u) {
                        /* Fully opaque 2x2 neighborhood: bit-exact zero-division fast path */
                        uint32_t r00, g00, b00, r10, g10, b10, r01, g01, b01, r11, g11, b11;
                        vk_layer_from565(vk_layer_pixel(src_px, row0),      &r00, &g00, &b00);
                        vk_layer_from565(vk_layer_pixel(src_px, row0 + 1u), &r10, &g10, &b10);
                        vk_layer_from565(vk_layer_pixel(src_px, row1),      &r01, &g01, &b01);
                        vk_layer_from565(vk_layer_pixel(src_px, row1 + 1u), &r11, &g11, &b11);
                        uint32_t r = (r00 * w00 + r10 * w10 + r01 * w01 + r11 * w11 + 32768u) >> 16;
                        uint32_t g = (g00 * w00 + g10 * w10 + g01 * w01 + g11 * w11 + 32768u) >> 16;
                        uint32_t b = (b00 * w00 + b10 * w10 + b01 * w01 + b11 * w11 + 32768u) >> 16;
                        p[0] = (uint8_t)(b > 255u ? 255u : b);
                        p[1] = (uint8_t)(g > 255u ? 255u : g);
                        p[2] = (uint8_t)(r > 255u ? 255u : r);
                        p[3] = 255u;
                        continue;
                    }
                    uint32_t pa_sum = a00 * w00 + a10 * w10 + a01 * w01 + a11 * w11;
                    uint32_t a = (pa_sum + 32768u) >> 16;
                    if(a == 0u || pa_sum == 0u) {
                        p[0] = p[1] = p[2] = p[3] = 0u;
                        continue;
                    }
                    if(a > 255u) a = 255u;
                    uint32_t pr_sum = 0u, pg_sum = 0u, pb_sum = 0u;
                    if(a00 != 0u) {
                        uint32_t r, g, b, aw = a00 * w00;
                        vk_layer_from565(vk_layer_pixel(src_px, row0), &r, &g, &b);
                        pr_sum += r * aw; pg_sum += g * aw; pb_sum += b * aw;
                    }
                    if(a10 != 0u) {
                        uint32_t r, g, b, aw = a10 * w10;
                        vk_layer_from565(vk_layer_pixel(src_px, row0 + 1u), &r, &g, &b);
                        pr_sum += r * aw; pg_sum += g * aw; pb_sum += b * aw;
                    }
                    if(a01 != 0u) {
                        uint32_t r, g, b, aw = a01 * w01;
                        vk_layer_from565(vk_layer_pixel(src_px, row1), &r, &g, &b);
                        pr_sum += r * aw; pg_sum += g * aw; pb_sum += b * aw;
                    }
                    if(a11 != 0u) {
                        uint32_t r, g, b, aw = a11 * w11;
                        vk_layer_from565(vk_layer_pixel(src_px, row1 + 1u), &r, &g, &b);
                        pr_sum += r * aw; pg_sum += g * aw; pb_sum += b * aw;
                    }
                    uint32_t half = pa_sum >> 1;
                    uint32_t r = (pr_sum + half) / pa_sum;
                    uint32_t g = (pg_sum + half) / pa_sum;
                    uint32_t b = (pb_sum + half) / pa_sum;
                    p[0] = (uint8_t)(b > 255u ? 255u : b);
                    p[1] = (uint8_t)(g > 255u ? 255u : g);
                    p[2] = (uint8_t)(r > 255u ? 255u : r);
                    p[3] = (uint8_t)a;
                    continue;
                }

                uint32_t r00, g00, b00, a00, r10, g10, b10, a10;
                uint32_t r01, g01, b01, a01, r11, g11, b11, a11;
                vk_layer_sample_premul(request, sx0,     sy0,     &r00, &g00, &b00, &a00);
                vk_layer_sample_premul(request, sx0 + 1, sy0,     &r10, &g10, &b10, &a10);
                vk_layer_sample_premul(request, sx0,     sy0 + 1, &r01, &g01, &b01, &a01);
                vk_layer_sample_premul(request, sx0 + 1, sy0 + 1, &r11, &g11, &b11, &a11);

                uint32_t pa_sum = a00 * w00 + a10 * w10 + a01 * w01 + a11 * w11;
                uint32_t a = (pa_sum + 32768u) >> 16;
                if(a == 0u || pa_sum == 0u) {
                    p[0] = p[1] = p[2] = p[3] = 0u;
                    continue;
                }
                if(a > 255u) a = 255u;
                uint32_t pr_sum = r00 * w00 + r10 * w10 + r01 * w01 + r11 * w11;
                uint32_t pg_sum = g00 * w00 + g10 * w10 + g01 * w01 + g11 * w11;
                uint32_t pb_sum = b00 * w00 + b10 * w10 + b01 * w01 + b11 * w11;

                uint32_t half = pa_sum >> 1;
                uint32_t r = (pr_sum + half) / pa_sum;
                uint32_t g = (pg_sum + half) / pa_sum;
                uint32_t b = (pb_sum + half) / pa_sum;
                p[0] = (uint8_t)(b > 255u ? 255u : b);
                p[1] = (uint8_t)(g > 255u ? 255u : g);
                p[2] = (uint8_t)(r > 255u ? 255u : r);
                p[3] = (uint8_t)a;
            }
            vk_draw_blit_rgba(&resolved, x, y, bgra, count, 1, count * 4, request->opacity);
            x += count;
        }
    }
}

void vk_backend_draw_layer_to(const vk_draw_target_t *target,
                              const vk_backend_effects_t *effects,
                              const vk_backend_layer_blit_t *request)
{
    if(!request) return;
    vk_backend_rect_t src = {request->src_x, request->src_y, request->src_w, request->src_h};
    vk_layer_composite(target, effects, request, src);
}

void vk_backend_layer_pass_end(vk_backend_layer_pass_t *pass, const vk_draw_target_t *target,
                               const vk_backend_effects_t *effects)
{
    if(!pass || !pass->blit.pixels) return;
    /* Preserve the projection origin (and Q20 sampling phase) of the whole
     * layer, even when the actual image covers just a subrectangle. */
    const vk_layer_target_t *l = &pass->layer;
    vk_backend_rect_t logical = {l->ox, l->oy, l->w, l->h};
    vk_layer_composite(target, effects, &pass->blit, logical);
}
