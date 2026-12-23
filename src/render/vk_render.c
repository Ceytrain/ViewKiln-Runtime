#include <stddef.h>
#include "vk_geom3d_internal.h"
#include "../asset/vk_blob_internal.h"
#include "../scene/vk_scene_internal.h"
#if VK_ENABLE_FRAME_PLAN
#include "viewkiln/render/vk_frame.h"
#endif
#include "viewkiln/backend/vk_backend_draw.h"

#ifndef VK_GUI_RENDER_STACK_CAP
#define VK_GUI_RENDER_STACK_CAP 32
#endif
#if VK_GUI_RENDER_STACK_CAP < 1
#error "VK_GUI_RENDER_STACK_CAP must be positive"
#endif

typedef struct {
    uint32_t end;
    int64_t ox, oy;
    vk_gui_rect_t clip;
    bool hidden;
    bool hit_disabled;
} vk_gui_render_anc_t;

typedef struct {
    uint32_t node_idx;
    uint32_t end;
    int64_t child_ox, child_oy;
    vk_gui_rect_t child_clip;
    bool hidden;
    bool hit_disabled;
} vk_gui_render_dyn_anc_t;

typedef struct {
    uint32_t cur_dyn;
    int64_t anc_ox, anc_oy;
    vk_gui_rect_t anc_clip;
    bool anc_hidden;
    bool anc_hit_dis;
} vk_gui_dyn_frame_t;

static inline uint8_t vk_gui_mix_opa(uint8_t opa, uint32_t rgba)
{
    uint32_t ca = rgba & 0xFFu;
    if(ca >= 255u) return opa;
    return (uint8_t)(((uint32_t)opa * ca + 127u) / 255u);
}

static int32_t vk_gui_render_coord(int64_t value)
{
    if(value < INT32_MIN / 2) return INT32_MIN / 2;
    if(value > INT32_MAX / 2) return INT32_MAX / 2;
    return (int32_t)value;
}

static void vk_gui_render_intersect(vk_gui_rect_t *rect, const vk_gui_rect_t *other)
{
    int64_t right = (int64_t)rect->x + rect->w;
    int64_t bottom = (int64_t)rect->y + rect->h;
    int64_t other_right = (int64_t)other->x + other->w;
    int64_t other_bottom = (int64_t)other->y + other->h;
    if(other_right < right) right = other_right;
    if(other_bottom < bottom) bottom = other_bottom;
    if(other->x > rect->x) rect->x = other->x;
    if(other->y > rect->y) rect->y = other->y;
    rect->w = right > rect->x ? (int32_t)(right - rect->x) : 0;
    rect->h = bottom > rect->y ? (int32_t)(bottom - rect->y) : 0;
}

static const int16_t vk_gui_sin_q15[91] = {
        0,   572,  1144,  1715,  2286,  2856,  3425,  3993,  4560,  5126,
     5690,  6252,  6813,  7371,  7927,  8481,  9032,  9580, 10126, 10668,
    11207, 11743, 12275, 12803, 13328, 13848, 14364, 14876, 15383, 15886,
    16383, 16876, 17364, 17846, 18323, 18794, 19260, 19720, 20173, 20621,
    21062, 21497, 21925, 22347, 22762, 23170, 23571, 23964, 24351, 24730,
    25101, 25465, 25821, 26169, 26509, 26841, 27165, 27481, 27788, 28087,
    28377, 28659, 28932, 29196, 29451, 29697, 29934, 30162, 30381, 30591,
    30791, 30982, 31163, 31335, 31498, 31650, 31794, 31927, 32051, 32165,
    32269, 32364, 32448, 32523, 32587, 32642, 32687, 32722, 32747, 32762,
    32767
};

static int32_t vk_gui_sin_q15_norm(int32_t d)
{
    if(d >= 1800) return -vk_gui_sin_q15_norm(d - 1800);
    if(d > 900) d = 1800 - d;
    int32_t idx = d / 10;
    int32_t rem = d % 10;
    if(rem == 0) return vk_gui_sin_q15[idx];
    return vk_gui_sin_q15[idx] + ((vk_gui_sin_q15[idx + 1] - vk_gui_sin_q15[idx]) * rem + 5) / 10;
}

static void vk_gui_grad_sincos_q15(int32_t decideg, int32_t *out_sin, int32_t *out_cos)
{
    int32_t d = decideg % 3600;
    if(d < 0) d += 3600;
    *out_sin = vk_gui_sin_q15_norm(d);
    *out_cos = vk_gui_sin_q15_norm((d + 900) % 3600);
}

static bool vk_gui_read_grad_asset(const vk_gui_ctx_t *ctx, uint32_t asset_idx,
                                   uint32_t *c0, uint32_t *c1, int32_t *angle,
                                   uint32_t *mask_asset)
{
    if(ctx == NULL || ctx->h == NULL || asset_idx >= ctx->h->asset_count) return false;
    const vk_gui_asset_t *a = &ctx->assets[asset_idx];
    if(a->type != VK_GUI_ASSET_GRADIENT) return false;
    uint32_t sz = 0u;
    const uint8_t *p = vk_gui_asset_data(ctx, asset_idx, &sz);
    if(p == NULL || sz < 12u) return false;
    *c0 = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    *c1 = (uint32_t)p[4] | ((uint32_t)p[5] << 8) | ((uint32_t)p[6] << 16) | ((uint32_t)p[7] << 24);
    *angle = (int32_t)((uint32_t)p[8] | ((uint32_t)p[9] << 8) | ((uint32_t)p[10] << 16) | ((uint32_t)p[11] << 24));
    *mask_asset = a->aux_off;
    return true;
}

static inline uint32_t vk_gui_grad_lerp_ch(int32_t a, int32_t b, int32_t t_q16)
{
    int64_t diff = (int64_t)(b - a) * (int64_t)t_q16;
    int32_t v = a + (int32_t)((diff + (diff >= 0 ? 32768 : -32768)) / 65536);
    if(v < 0) v = 0;
    if(v > 255) v = 255;
    return (uint32_t)v;
}

static void vk_gui_draw_grad_span(vk_draw_target_t *target,
                                  int32_t y, int32_t x0, int32_t x1,
                                  int32_t bx, int32_t by, int32_t W, int32_t H,
                                  int32_t dx, int32_t dy, int64_t len_q15,
                                  const int32_t c0[4], const int32_t c1[4], uint8_t opa,
                                  uint32_t mask_type, const uint8_t *mdata,
                                  int32_t mw, int32_t mh, int32_t mstride,
                                  bool is_border, int32_t bw)
{
    if(x0 >= x1) return;
    int32_t ly = y - by;
    int32_t ly2 = 2 * ly + 1 - H;
    int64_t base_y = (int64_t)ly2 * (int64_t)dy + len_q15;
    int32_t r = (mask_type == VK_GUI_ASSET_NINEPATCH || mask_type == VK_GUI_ASSET_NINEPATCH_RING) ? mw : 0;
    bool use_np = (r > 0 && W >= 2 * r && H >= 2 * r && mdata != NULL);
    size_t cs = use_np ? (size_t)r * (size_t)r : 0u;

    /* Fast path: pure vertical full-coverage strip -> single fill_rect per scanline */
    if(dx == 0 && !is_border &&
       (mask_type == VK_GUI_NONE32 || (mask_type == VK_GUI_ASSET_NINEPATCH && (!use_np || (ly >= r && ly < H - r))))) {
        int64_t t64 = (base_y * 32768) / len_q15;
        if(t64 < 0) t64 = 0;
        if(t64 > 65536) t64 = 65536;
        int32_t t = (int32_t)t64;
        uint32_t rr = vk_gui_grad_lerp_ch(c0[0], c1[0], t);
        uint32_t gg = vk_gui_grad_lerp_ch(c0[1], c1[1], t);
        uint32_t bb = vk_gui_grad_lerp_ch(c0[2], c1[2], t);
        uint32_t aa = vk_gui_grad_lerp_ch(c0[3], c1[3], t);
        uint32_t rgba = (rr << 24) | (gg << 16) | (bb << 8) | aa;
        vk_draw_fill(target, x0, y, x1 - x0, 1, rgba, vk_gui_mix_opa(opa, rgba));
        return;
    }

    uint8_t strip[64 * 4];
    int32_t x = x0;
    while(x < x1) {
        int32_t count = x1 - x;
        if(count > 64) count = 64;
        for(int32_t k = 0; k < count; k++) {
            int32_t lx = (x + k) - bx;
            uint32_t cov = 255u;
            if(is_border) {
                if(mask_type == VK_GUI_ASSET_NINEPATCH_RING && use_np) {
                    if(lx < r && ly < r)
                        cov = mdata[0u * cs + (size_t)ly * (size_t)r + (size_t)lx];
                    else if(lx >= W - r && ly < r)
                        cov = mdata[1u * cs + (size_t)ly * (size_t)r + (size_t)(lx - (W - r))];
                    else if(lx < r && ly >= H - r)
                        cov = mdata[2u * cs + (size_t)(ly - (H - r)) * (size_t)r + (size_t)lx];
                    else if(lx >= W - r && ly >= H - r)
                        cov = mdata[3u * cs + (size_t)(ly - (H - r)) * (size_t)r + (size_t)(lx - (W - r))];
                    else if(!(ly < bw || ly >= H - bw || lx < bw || lx >= W - bw))
                        cov = 0u;
                } else {
                    if(!(ly < bw || ly >= H - bw || lx < bw || lx >= W - bw)) cov = 0u;
                }
            } else if(mask_type == VK_GUI_ASSET_NINEPATCH && use_np) {
                if(lx < r && ly < r)
                    cov = mdata[0u * cs + (size_t)ly * (size_t)r + (size_t)lx];
                else if(lx >= W - r && ly < r)
                    cov = mdata[1u * cs + (size_t)ly * (size_t)r + (size_t)(lx - (W - r))];
                else if(lx < r && ly >= H - r)
                    cov = mdata[2u * cs + (size_t)(ly - (H - r)) * (size_t)r + (size_t)lx];
                else if(lx >= W - r && ly >= H - r)
                    cov = mdata[3u * cs + (size_t)(ly - (H - r)) * (size_t)r + (size_t)(lx - (W - r))];
            } else if(mask_type == VK_GUI_ASSET_MASK_A8 && mdata != NULL) {
                if(lx >= 0 && lx < mw && ly >= 0 && ly < mh)
                    cov = mdata[(size_t)ly * (size_t)mstride + (size_t)lx];
                else
                    cov = 0u;
            }

            if(cov == 0u) {
                strip[k * 4 + 0] = 0u;
                strip[k * 4 + 1] = 0u;
                strip[k * 4 + 2] = 0u;
                strip[k * 4 + 3] = 0u;
                continue;
            }

            int32_t lx2 = 2 * lx + 1 - W;
            int64_t num = (int64_t)lx2 * (int64_t)dx + base_y;
            int64_t t64 = (num * 32768) / len_q15;
            if(t64 < 0) t64 = 0;
            if(t64 > 65536) t64 = 65536;
            int32_t t = (int32_t)t64;
            uint32_t rr = vk_gui_grad_lerp_ch(c0[0], c1[0], t);
            uint32_t gg = vk_gui_grad_lerp_ch(c0[1], c1[1], t);
            uint32_t bb = vk_gui_grad_lerp_ch(c0[2], c1[2], t);
            uint32_t aa = vk_gui_grad_lerp_ch(c0[3], c1[3], t);
            if(cov < 255u) aa = (aa * cov + 127u) / 255u;
            strip[k * 4 + 0] = (uint8_t)bb;
            strip[k * 4 + 1] = (uint8_t)gg;
            strip[k * 4 + 2] = (uint8_t)rr;
            strip[k * 4 + 3] = (uint8_t)aa;
        }
        vk_draw_blit_rgba(target, x, y, strip, count, 1, count * 4, opa);
        x += count;
    }
}

static void vk_gui_draw_linear_gradient(const vk_gui_ctx_t *ctx, vk_draw_target_t *target,
                                        int32_t bx, int32_t by, int32_t W, int32_t H,
                                        const vk_gui_rect_t *clip,
                                        uint32_t col0, uint32_t col1, int32_t angle_decideg,
                                        uint8_t opa, uint32_t mask_asset,
                                        bool is_border, int32_t bw)
{
    if(W <= 0 || H <= 0 || opa == 0u || clip == NULL || clip->w <= 0 || clip->h <= 0) return;
    if(is_border && bw <= 0) return;

    vk_gui_rect_t vis = {bx, by, W, H};
    vk_gui_render_intersect(&vis, clip);
    if(vis.w <= 0 || vis.h <= 0) return;

    int32_t sin_q15 = 0, cos_q15 = 32767;
    vk_gui_grad_sincos_q15(angle_decideg, &sin_q15, &cos_q15);
    int32_t dx = sin_q15;
    int32_t dy = -cos_q15;
    int64_t adx = dx < 0 ? -(int64_t)dx : (int64_t)dx;
    int64_t ady = dy < 0 ? -(int64_t)dy : (int64_t)dy;
    int64_t len_q15 = adx * (int64_t)W + ady * (int64_t)H;
    if(len_q15 <= 0) len_q15 = 1;

    const int32_t c0[4] = {
        (int32_t)((col0 >> 24) & 0xFFu), (int32_t)((col0 >> 16) & 0xFFu),
        (int32_t)((col0 >> 8) & 0xFFu),  (int32_t)(col0 & 0xFFu)
    };
    const int32_t c1[4] = {
        (int32_t)((col1 >> 24) & 0xFFu), (int32_t)((col1 >> 16) & 0xFFu),
        (int32_t)((col1 >> 8) & 0xFFu),  (int32_t)(col1 & 0xFFu)
    };

    uint32_t mask_type = VK_GUI_NONE32;
    const uint8_t *mdata = NULL;
    int32_t mw = 0, mh = 0, mstride = 0;
    if(mask_asset < ctx->h->asset_count) {
        const vk_gui_asset_t *ma = &ctx->assets[mask_asset];
        mask_type = ma->type;
        mdata = vk_gui_asset_data(ctx, mask_asset, NULL);
        mw = (int32_t)ma->w;
        mh = (int32_t)ma->h;
        mstride = (int32_t)ma->stride;
    }

    int32_t vx0 = vis.x, vx1 = vis.x + vis.w;
    int32_t vy0 = vis.y, vy1 = vis.y + vis.h;
    int32_t r = (mask_type == VK_GUI_ASSET_NINEPATCH_RING && mw > 0 && W >= 2 * mw && H >= 2 * mw) ? mw : 0;
    int32_t edge_band = bw > r ? bw : r;

    for(int32_t y = vy0; y < vy1; y++) {
        int32_t ly = y - by;
        if(is_border && ly >= edge_band && ly < H - edge_band) {
            /* Hollow interior row: draw only left [0, bw) and right [W - bw, W) border strips */
            int32_t lx0 = vx0 > bx ? vx0 : bx;
            int32_t lx1 = vx1 < bx + bw ? vx1 : bx + bw;
            if(lx0 < lx1) {
                vk_gui_draw_grad_span(target, y, lx0, lx1, bx, by, W, H,
                                      dx, dy, len_q15, c0, c1, opa,
                                      mask_type, mdata, mw, mh, mstride, true, bw);
            }
            int32_t rx0 = vx0 > bx + W - bw ? vx0 : bx + W - bw;
            int32_t rx1 = vx1 < bx + W ? vx1 : bx + W;
            if(rx0 < lx1) rx0 = lx1;
            if(rx0 < rx1) {
                vk_gui_draw_grad_span(target, y, rx0, rx1, bx, by, W, H,
                                      dx, dy, len_q15, c0, c1, opa,
                                      mask_type, mdata, mw, mh, mstride, true, bw);
            }
        } else {
            vk_gui_draw_grad_span(target, y, vx0, vx1, bx, by, W, H,
                                  dx, dy, len_q15, c0, c1, opa,
                                  mask_type, mdata, mw, mh, mstride, is_border, bw);
        }
    }
}

static bool vk_gui_make_dyn_anc(uint32_t node_idx, uint32_t end,
                                const vk_gui_node_geometry_t *geometry,
                                const vk_gui_children_geometry_t *cg,
                                vk_gui_render_dyn_anc_t *out)
{
    vk_gui_rect_t dclip = geometry->clip;
    if(cg->clip_to_parent) vk_gui_render_intersect(&dclip, &geometry->bounds);
    if(dclip.w <= 0 || dclip.h <= 0) return false;
    *out = (vk_gui_render_dyn_anc_t){
        .node_idx = node_idx,
        .end = end,
        .child_ox = (int64_t)geometry->bounds.x + cg->offset_x,
        .child_oy = (int64_t)geometry->bounds.y + cg->offset_y,
        .child_clip = dclip,
        .hidden = !geometry->visible,
        .hit_disabled = geometry->hit_disabled,
    };
    return true;
}

/* Separable foreground box filter for static text over a solid rectangle.
 * Keep only a sliding strip of glyph coverage, independent of tile boundaries. */
enum { BLUR_STRIP = 128, BLUR_SPAN = BLUR_STRIP + 2 * VK_GUI_GEOM3D_MAX_BLUR };

static void coverage_row(const vk_gui_ctx_t *ctx, const vk_gui_node_t *n,
                         int32_t left, int32_t count, int32_t y, int32_t sign,
                         uint16_t *columns)
{
    uint8_t row[BLUR_SPAN] = {0};
    for(uint32_t i = 0; i < n->glyph_count; i++) {
        const vk_gui_glyph_run_t *run = ctx->runs + n->glyph_run + i;
        if(run->glyph >= ctx->glyph_count) continue;
        const vk_gui_glyph_t *gl = ctx->glyphs + run->glyph;
        int32_t dy = y - run->y, x = run->x - left;
        if(dy < 0 || dy >= (int32_t)gl->h || x >= count) continue;
        const uint8_t *src = (const uint8_t *)ctx->glyphs + gl->bitmap_off + (uint32_t)dy * gl->w;
        for(int32_t j = x < 0 ? -x : 0; j < (int32_t)gl->w && x+j < count; j++)
            if(src[j] > row[x+j]) row[x+j] = src[j];
    }
    for(int32_t j = 0; j < count; ++j)
        columns[j] = (uint16_t)(columns[j] + sign * row[j]);
}

static int32_t covered(int32_t x, int32_t length, int32_t r)
{
    int32_t lo = x > r ? x-r : 0, hi = x+r+1 < length ? x+r+1 : length;
    return hi - lo;
}

static void filtered_text(const vk_gui_ctx_t *ctx, vk_draw_target_t *target,
                          const vk_gui_node_t *n, const vk_gui_visual_t *v,
                          const vk_gui_rect_t *box, const vk_gui_rect_t *clip, int32_t r)
{
    int32_t w = box->w, h = box->h, span = 2*r+1, area = span*span;
    uint8_t fg = vk_gui_mix_opa((uint8_t)v->opa, v->text_color);
    uint8_t bg = (v->flags & VK_GUI_VIS_FLAG_NO_BG) ? 0 :
                 vk_gui_mix_opa((uint8_t)v->opa, v->bg_color);
    int32_t top = -r, bottom = h+r;
    if(clip->y > box->y-r) top = clip->y - box->y;
    if((int64_t)clip->y+clip->h < (int64_t)box->y+bottom)
        bottom = clip->y - box->y + clip->h;
    for(int32_t x = -r; x < w+r; x += BLUR_STRIP) {
        int32_t len = w+r-x < BLUR_STRIP ? w+r-x : BLUR_STRIP;
        uint16_t columns[BLUR_SPAN] = {0};
        uint8_t ink[BLUR_STRIP], paper[BLUR_STRIP];
        for(int32_t y = top-r; y < bottom+r; ++y) {
            if(y >= span && y-span >= top-r) coverage_row(ctx, n, x-r, len+2*r, y-span, -1, columns);
            if(y >= 0 && y < h) coverage_row(ctx, n, x-r, len+2*r, y, 1, columns);
            if(y < top+r) continue;
            int32_t rows = covered(y-r, h, r), sum = 0;
            for(int32_t j = 0; j < span-1; ++j) sum += columns[j];
            for(int32_t j = 0; j < len; ++j) {
                sum += columns[j+span-1];
                ink[j] = (uint8_t)((sum + area/2) / area);
                paper[j] = (uint8_t)((255 * rows * covered(x+j, w, r) + area/2) / area);
                sum -= columns[j];
            }
            int32_t py = box->y+y-r;
            if(bg) vk_draw_blit_a8(target, box->x+x, py, paper, len, 1, len, v->bg_color, bg);
            if(fg) vk_draw_blit_a8(target, box->x+x, py, ink, len, 1, len, v->text_color, fg);
        }
    }
}

static void vk_gui_render_single_node(const vk_gui_ctx_t *ctx, vk_draw_target_t *target,
                                      uint32_t i, const vk_gui_node_t *n,
                                      const vk_gui_node_geometry_t *geometry,
                                      const vk_gui_render_options_t *options, void *user,
                                      vk_projector_t *anchors)
{
    vk_gui_node_geometry_t projected;
    uint8_t visibility = 255, blur = 0;
    if(anchors && anchors->next != anchors->limit) {
        projected = *geometry;
        visibility = vk_geom_anchor(anchors, i, &projected.bounds);
        if(!visibility) return;
        blur = anchors->blur;
        geometry = &projected;
    }
    int32_t nx = geometry->bounds.x;
    int32_t ny = geometry->bounds.y;
    vk_gui_rect_t eff_clip = geometry->clip;
    bool in_clip = !((int64_t)nx + geometry->bounds.w + blur <= eff_clip.x ||
                     (int64_t)ny + geometry->bounds.h + blur <= eff_clip.y ||
                     nx >= (int64_t)eff_clip.x + eff_clip.w + blur ||
                     ny >= (int64_t)eff_clip.y + eff_clip.h + blur);
    if(!in_clip && ((n->flags & VK_GUI_NODE_FLAG_DYNAMIC) != 0u || n->glyph_count > 0u)) {
        vk_gui_rect_t ink = geometry->bounds;
        vk_gui_scene_expand_text_bounds(ctx, i, &ink);
        in_clip = !((int64_t)ink.x + ink.w + blur <= eff_clip.x ||
                    (int64_t)ink.y + ink.h + blur <= eff_clip.y ||
                    ink.x >= (int64_t)eff_clip.x + eff_clip.w + blur ||
                    ink.y >= (int64_t)eff_clip.y + eff_clip.h + blur);
    }
    if(!in_clip && options->paint == NULL && n->subtree == 1) return;

    uint32_t visual = options->select_visual(ctx, i, user);
    if(visual >= ctx->h->visual_count) return;
    const vk_gui_visual_t *v = &ctx->visuals[visual];

    vk_gui_visual_t patched;
    vk_gui_node_patch_t patch = {0};
    if(options->patch != NULL) {
        if(options->patch(ctx, i, &patch, options->patch_user)) {
            patched = *v;
            if(patch.flags & VK_GUI_PATCH_BG_COLOR) patched.bg_color = patch.bg_color;
            if(patch.flags & VK_GUI_PATCH_BORDER_COLOR) patched.border_color = patch.border_color;
            if(patch.flags & VK_GUI_PATCH_TEXT_COLOR) patched.text_color = patch.text_color;
            if(patch.flags & VK_GUI_PATCH_OPACITY)
                patched.opa = (uint32_t)((uint32_t)patched.opa * patch.opacity / 255u);
            v = &patched;
        }
    }
    if(visibility != 255) {
        if(v != &patched) patched = *v;
        patched.opa = patched.opa * visibility / 255u;
        v = &patched;
    }
    vk_geom_view_t model;
    vk_projector_t projector;
    if(v->type == VK_GUI_VIS_GEOM3D) {
        uint32_t bytes;
        if(v->bg_asset >= ctx->h->asset_count || ctx->assets[v->bg_asset].type != VK_GUI_ASSET_GEOM3D) return;
        const uint8_t *data = vk_gui_asset_data(ctx, v->bg_asset, &bytes);
        if(!vk_geom_view(data, bytes, &model)) return;
        vk_geom_projector(&projector, &model, i, n->subtree, &geometry->bounds, &patch);
        if(anchors && model.header->anchor_count) *anchors = projector;
    }
    const vk_gui_rect_t *clip = &eff_clip;
    vk_draw_clip_reset(target);
    vk_draw_set_clip(target, clip->x, clip->y, clip->w, clip->h);

    uint8_t painted = options->paint ?
        options->paint(ctx, i, geometry, v, options->paint_user) : 0;

    if(!in_clip) return;

    if(geometry->width_overridden || geometry->height_overridden) {
        if(geometry->bounds.w == 0 || geometry->bounds.h == 0) return;
        if(geometry->width_overridden) {
            int32_t left = nx > eff_clip.x ? nx : eff_clip.x;
            int64_t edge = (int64_t)eff_clip.x + eff_clip.w;
            int64_t right = (int64_t)nx + geometry->bounds.w;
            if(edge < right) right = edge;
            if(right <= left) return;
            eff_clip.x = left;
            eff_clip.w = (int32_t)(right - left);
        }
        if(geometry->height_overridden) {
            int32_t top = ny > eff_clip.y ? ny : eff_clip.y;
            int64_t edge = (int64_t)eff_clip.y + eff_clip.h;
            int64_t bottom = (int64_t)ny + geometry->bounds.h;
            if(edge < bottom) bottom = edge;
            if(bottom <= top) return;
            eff_clip.y = top;
            eff_clip.h = (int32_t)(bottom - top);
        }
        vk_draw_set_clip(target, eff_clip.x, eff_clip.y, eff_clip.w, eff_clip.h);
    }

    const vk_gui_asset_override_t *ao = vk_gui_asset_get_override(ctx, i);
    if(blur && blur <= VK_GUI_GEOM3D_MAX_BLUR && !painted && !ao &&
       !(n->flags & VK_GUI_NODE_FLAG_DYNAMIC) && n->glyph_count &&
       v->type == VK_GUI_VIS_SOLID && !v->border_w &&
       geometry->bounds.w > 0 && geometry->bounds.w <= 4096 &&
       geometry->bounds.h > 0 && geometry->bounds.h <= 4096) {
        filtered_text(ctx, target, n, v, &geometry->bounds, &eff_clip, blur);
        return;
    }
    if(!(painted & VK_GUI_PAINT_BACKGROUND) && (ao != NULL || !(v->flags & VK_GUI_VIS_FLAG_NO_BG))) {
        uint8_t opa = (uint8_t)v->opa;
        uint8_t bg_opa = vk_gui_mix_opa(opa, v->bg_color);
        if(ao != NULL) {
            int32_t nw = geometry->bounds.w;
            int32_t nh = geometry->bounds.h;
            int32_t aw = ao->w <= (uint32_t)INT32_MAX ? (int32_t)ao->w : INT32_MAX;
            int32_t ah = ao->h <= (uint32_t)INT32_MAX ? (int32_t)ao->h : INT32_MAX;
            int32_t dw = aw < nw ? aw : nw;
            int32_t dh = ah < nh ? ah : nh;
            if(dw > 0 && dh > 0 && ao->pixels != NULL && ao->stride <= (uint32_t)INT32_MAX) {
                if(ao->type == VK_GUI_ASSET_MASK_A8) {
                    uint32_t rgba = ao->rgba ? ao->rgba : (v->bg_color ? v->bg_color : v->text_color);
                    uint8_t mopa = vk_gui_mix_opa(opa, rgba);
                    vk_draw_blit_a8(target, nx, ny, ao->pixels,
                                    dw, dh, (int32_t)ao->stride, rgba, mopa);
                }
                else if(ao->type == VK_GUI_ASSET_IMAGE_BGRA8888) {
                    if(ao->fmt == VK_GUI_IMG_FMT_RGB565) {
                        vk_draw_blit_rgb565(target, nx, ny, ao->pixels,
                                            dw, dh, (int32_t)ao->stride, opa);
                    } else if(ao->fmt == VK_GUI_IMG_FMT_RGB565A8 && ao->alpha != NULL) {
                        vk_draw_blit_rgb565a8(target, nx, ny, ao->pixels, (int32_t)ao->stride,
                                              ao->alpha, (int32_t)ao->w, dw, dh, opa);
                    } else {
                        vk_draw_blit_rgba(target, nx, ny, ao->pixels,
                                          dw, dh, (int32_t)ao->stride, opa);
                    }
                }
            }
        }
        else if(v->type == VK_GUI_VIS_GEOM3D) {
            vk_gui_rect_t region = eff_clip;
            vk_gui_render_intersect(&region, &geometry->bounds);
            vk_draw_set_clip(target, region.x, region.y, region.w, region.h);
            vk_geom_draw(target, &model, &projector, &geometry->bounds, &region, opa);
            vk_draw_set_clip(target, eff_clip.x, eff_clip.y, eff_clip.w, eff_clip.h);
        }
        else if(v->type == VK_GUI_VIS_GRADIENT ||
                ((patch.flags & VK_GUI_PATCH_BG_COLOR_2) != 0u && v->type != VK_GUI_VIS_IMAGE)) {
            uint32_t c0 = v->bg_color, c1 = v->bg_color, mask_asset = VK_GUI_NONE32;
            int32_t angle = 900;
            if(v->type == VK_GUI_VIS_GRADIENT) {
                (void)vk_gui_read_grad_asset(ctx, v->bg_asset, &c0, &c1, &angle, &mask_asset);
                if(patch.flags & VK_GUI_PATCH_BG_COLOR) c0 = patch.bg_color;
            } else if(v->type == VK_GUI_VIS_NINEPATCH || v->type == VK_GUI_VIS_MASK) {
                mask_asset = v->bg_asset;
            }
            if(patch.flags & VK_GUI_PATCH_BG_COLOR_2) c1 = patch.bg_color_2;
            if(patch.flags & VK_GUI_PATCH_GRAD_ANGLE) angle = patch.grad_angle;
            vk_gui_draw_linear_gradient(ctx, target, nx, ny, geometry->bounds.w, geometry->bounds.h,
                                        clip, c0, c1, angle, opa, mask_asset, false, 0);
        }
        else if(v->type == VK_GUI_VIS_SOLID) {
            vk_draw_fill(target, nx, ny, geometry->bounds.w, geometry->bounds.h, v->bg_color, bg_opa);
        }
        else if(v->type == VK_GUI_VIS_MASK) {
            const vk_gui_asset_t *a = &ctx->assets[v->bg_asset];
            const uint8_t *mdata = vk_gui_asset_data(ctx, v->bg_asset, NULL);
            if(mdata != NULL) {
                vk_draw_blit_a8(target, nx, ny, mdata,
                                (int32_t)a->w, (int32_t)a->h, (int32_t)a->stride,
                                v->bg_color, bg_opa);
            }
        }
        else if(v->type == VK_GUI_VIS_IMAGE) {
            const vk_gui_asset_t *a = &ctx->assets[v->bg_asset];
            const uint8_t *data = vk_gui_asset_data(ctx, v->bg_asset, NULL);
            if(data != NULL) {
                uint32_t fmt = a->flags & VK_GUI_ASSET_FMT_MASK;
                if(fmt == VK_GUI_IMG_FMT_RGB565) {
                    vk_draw_blit_rgb565(target, nx, ny, data,
                                        (int32_t)a->w, (int32_t)a->h, (int32_t)a->stride, opa);
                } else if(fmt == VK_GUI_IMG_FMT_RGB565A8) {
                    vk_draw_blit_rgb565a8(target, nx, ny, data, (int32_t)a->stride,
                                          data + a->aux_off, (int32_t)a->w,
                                          (int32_t)a->w, (int32_t)a->h, opa);
                } else {
                    vk_draw_blit_rgba(target, nx, ny, data,
                                      (int32_t)a->w, (int32_t)a->h, (int32_t)a->stride, opa);
                }
            }
        }
        else if(v->type == VK_GUI_VIS_NINEPATCH) {

            const vk_gui_asset_t *a = &ctx->assets[v->bg_asset];
            int32_t r = (int32_t)a->w;
            int32_t X = nx, Y = ny;
            int32_t W = geometry->bounds.w, H = geometry->bounds.h;

            if(r > 0 && W >= 2 * r && H >= 2 * r) {
                const uint8_t *cm = vk_gui_asset_data(ctx, v->bg_asset, NULL);
                if(cm != NULL) {
                    size_t cs = (size_t)r * (size_t)r;

                    vk_draw_fill(target, X + r, Y, W - 2 * r, H, v->bg_color, bg_opa);
                    vk_draw_fill(target, X, Y + r, r, H - 2 * r, v->bg_color, bg_opa);
                    vk_draw_fill(target, X + W - r, Y + r, r, H - 2 * r, v->bg_color, bg_opa);

                    vk_draw_blit_a8(target, X,         Y,         cm + 0 * cs, r, r, r, v->bg_color, bg_opa);
                    vk_draw_blit_a8(target, X + W - r, Y,         cm + 1 * cs, r, r, r, v->bg_color, bg_opa);
                    vk_draw_blit_a8(target, X,         Y + H - r, cm + 2 * cs, r, r, r, v->bg_color, bg_opa);
                    vk_draw_blit_a8(target, X + W - r, Y + H - r, cm + 3 * cs, r, r, r, v->bg_color, bg_opa);
                }
            }
            else {

                vk_draw_fill(target, X, Y, W, H, v->bg_color, bg_opa);
            }
        }
    }

    if(!(painted & VK_GUI_PAINT_BORDER) && v->border_w > 0) {
        uint32_t bc = v->border_color;
        uint8_t bopa = vk_gui_mix_opa((uint8_t)v->opa, bc);
        int32_t bw = (int32_t)v->border_w;
        int32_t W = geometry->bounds.w, H = geometry->bounds.h;

        bool border_is_grad =
            (v->border_asset != VK_GUI_NONE32 &&
             ctx->assets[v->border_asset].type == VK_GUI_ASSET_GRADIENT) ||
            (patch.flags & VK_GUI_PATCH_BORDER_COLOR_2) != 0u;
        if(border_is_grad) {
            uint32_t bc0 = bc, bc1 = bc, ring_asset = VK_GUI_NONE32;
            int32_t bang = 900;
            if(v->border_asset != VK_GUI_NONE32 &&
               ctx->assets[v->border_asset].type == VK_GUI_ASSET_GRADIENT) {
                (void)vk_gui_read_grad_asset(ctx, v->border_asset, &bc0, &bc1, &bang, &ring_asset);
                if(patch.flags & VK_GUI_PATCH_BORDER_COLOR) bc0 = patch.border_color;
            } else {
                ring_asset = v->border_asset;
            }
            if(patch.flags & VK_GUI_PATCH_BORDER_COLOR_2) bc1 = patch.border_color_2;
            if(patch.flags & VK_GUI_PATCH_BORDER_GRAD_ANGLE) bang = patch.border_grad_angle;
            vk_gui_draw_linear_gradient(ctx, target, nx, ny, W, H, clip,
                                        bc0, bc1, bang, (uint8_t)v->opa, ring_asset, true, bw);
        }
        else if(v->border_asset != VK_GUI_NONE32) {
            const vk_gui_asset_t *a = &ctx->assets[v->border_asset];
            int32_t r = (int32_t)a->w;
            const uint8_t *cm = vk_gui_asset_data(ctx, v->border_asset, NULL);
            size_t cs = (size_t)r * (size_t)r;

            if(W - 2 * r > 0) {
                vk_draw_fill(target, nx + r, ny, W - 2 * r, bw, bc, bopa);
                vk_draw_fill(target, nx + r, ny + H - bw, W - 2 * r, bw, bc, bopa);
            }
            if(H - 2 * r > 0) {
                vk_draw_fill(target, nx, ny + r, bw, H - 2 * r, bc, bopa);
                vk_draw_fill(target, nx + W - bw, ny + r, bw, H - 2 * r, bc, bopa);
            }

            vk_draw_blit_a8(target, nx,         ny,         cm + 0 * cs, r, r, r, bc, bopa);
            vk_draw_blit_a8(target, nx + W - r, ny,         cm + 1 * cs, r, r, r, bc, bopa);
            vk_draw_blit_a8(target, nx,         ny + H - r, cm + 2 * cs, r, r, r, bc, bopa);
            vk_draw_blit_a8(target, nx + W - r, ny + H - r, cm + 3 * cs, r, r, r, bc, bopa);
        }
        else {
            vk_draw_fill(target, nx, ny, W, bw, bc, bopa);
            vk_draw_fill(target, nx, ny + H - bw, W, bw, bc, bopa);
            if(H - 2 * bw > 0) {
                vk_draw_fill(target, nx, ny + bw, bw, H - 2 * bw, bc, bopa);
                vk_draw_fill(target, nx + W - bw, ny + bw, bw, H - 2 * bw, bc, bopa);
            }
        }
    }

    {
        uint8_t topa = vk_gui_mix_opa((uint8_t)v->opa, v->text_color);
        const vk_gui_dyn_t *d = NULL;
        if(n->flags & VK_GUI_NODE_FLAG_DYNAMIC) d = vk_gui_scene_text(ctx, n->text);

        if(d != NULL && d->font_asset < ctx->h->asset_count) {

            const vk_gui_asset_t *fa = &ctx->assets[d->font_asset];
            int32_t lh = (int32_t)fa->w;                       /* line_height */
            int32_t sx = nx;
            uint32_t alignment = options->select_text_align ?
                options->select_text_align(ctx, i, v->text_align, user) : v->text_align;
            if(alignment == VK_GUI_TEXT_ALIGN_CENTER) sx += (geometry->bounds.w - d->width) / 2;
            if(alignment == VK_GUI_TEXT_ALIGN_RIGHT) sx += geometry->bounds.w - d->width;
            int32_t sy = (n->flags & VK_GUI_NODE_FLAG_MULTILINE) ? ny : ny + (geometry->bounds.h - lh) / 2;

            if(d->count > 0 && ctx->storage.dyn_glyphs != NULL &&
               d->glyph_offset <= ctx->storage.dyn_glyph_capacity &&
               d->count <= ctx->storage.dyn_glyph_capacity - d->glyph_offset) {
                const vk_gui_dyn_glyph_t *dg_base = &ctx->storage.dyn_glyphs[d->glyph_offset];
                for(uint32_t g = 0; g < d->count; g++) {
                    const vk_gui_dyn_glyph_t *dg = &dg_base[g];
                    if(dg->glyph >= ctx->glyph_count) continue;
                    const vk_gui_glyph_t *gl = &ctx->glyphs[dg->glyph];
                    vk_draw_blit_a8(target, sx + dg->x, sy + dg->y,
                                    (const uint8_t *)ctx->glyphs + gl->bitmap_off,
                                    (int32_t)gl->w, (int32_t)gl->h, (int32_t)gl->w,
                                    v->text_color, topa);
                }
            }
        }
        else if(n->glyph_count > 0 &&
                n->glyph_run <= ctx->h->glyph_run_count &&
                n->glyph_count <= ctx->h->glyph_run_count - n->glyph_run) {

            for(uint32_t g = 0; g < n->glyph_count; g++) {
                const vk_gui_glyph_run_t *r = &ctx->runs[n->glyph_run + g];
                if(r->glyph >= ctx->glyph_count) continue;
                const vk_gui_glyph_t *gl = &ctx->glyphs[r->glyph];
                vk_draw_blit_a8(target, nx + r->x, ny + r->y,
                                (const uint8_t *)ctx->glyphs + gl->bitmap_off,
                                (int32_t)gl->w, (int32_t)gl->h, (int32_t)gl->w,
                                v->text_color, topa);
            }
        }
    }
}

static void vk_gui_render_dyn_children(const vk_gui_ctx_t *ctx, vk_draw_target_t *target,
                                       uint32_t root_parent,
                                       const vk_gui_render_dyn_anc_t *root_anc,
                                       const vk_gui_render_options_t *options, void *user)
{
    uint32_t first = vk_gui_node_first_child(ctx, root_parent);
    if(first == VK_GUI_NONE32) return;

    vk_gui_dyn_frame_t frame[VK_GUI_DYN_MAX_DEPTH];
    uint32_t sp = 0;
    frame[sp++] = (vk_gui_dyn_frame_t){
        .cur_dyn = first,
        .anc_ox = root_anc->child_ox,
        .anc_oy = root_anc->child_oy,
        .anc_clip = root_anc->child_clip,
        .anc_hidden = root_anc->hidden,
        .anc_hit_dis = root_anc->hit_disabled,
    };

    while(sp > 0) {
        vk_gui_dyn_frame_t *f = &frame[sp - 1];
        uint32_t cur = f->cur_dyn;
        if(cur == VK_GUI_NONE32) {
            sp--;
            continue;
        }
        f->cur_dyn = vk_gui_node_next_sibling(ctx, cur);

        const vk_gui_node_t *cn = vk_gui_node_get(ctx, cur);
        if(cn == NULL) continue;

        vk_gui_node_geometry_t geometry;
        vk_gui_children_geometry_t cg = {0};
        if(ctx->override_count == 0) {
            geometry.bounds = (vk_gui_rect_t){
                vk_gui_render_coord(f->anc_ox + cn->x),
                vk_gui_render_coord(f->anc_oy + cn->y),
                (int32_t)cn->w,
                (int32_t)cn->h,
            };
            geometry.clip = f->anc_clip;
            geometry.visible = !f->anc_hidden;
            geometry.width_overridden = false;
            geometry.height_overridden = false;
            geometry.hit_disabled = f->anc_hit_dis;
        }
        else {
            vk_gui_node_properties_t props = {0};
            (void)vk_gui_node_get_properties(ctx, cur, &props);
            (void)vk_gui_scene_children_geometry(ctx, cur, &cg);
            geometry.bounds = (vk_gui_rect_t){
                vk_gui_render_coord(f->anc_ox + cn->x + props.offset_x),
                vk_gui_render_coord(f->anc_oy + cn->y + props.offset_y),
                props.width_enabled ? props.width : (int32_t)cn->w,
                props.height_enabled ? props.height : (int32_t)cn->h,
            };
            geometry.clip = f->anc_clip;
            if(props.clip_enabled) {
                vk_gui_rect_t lclip = {
                    vk_gui_render_coord((int64_t)geometry.bounds.x + props.clip_x),
                    vk_gui_render_coord((int64_t)geometry.bounds.y + props.clip_y),
                    props.clip_width, props.clip_height,
                };
                vk_gui_render_intersect(&geometry.clip, &lclip);
            }
            geometry.visible = !f->anc_hidden && !props.hidden;
            geometry.width_overridden = props.width_enabled;
            geometry.height_overridden = props.height_enabled;
            geometry.hit_disabled = f->anc_hit_dis || props.hit_disabled;
        }

        if(!geometry.visible || geometry.clip.w <= 0 || geometry.clip.h <= 0) continue;
        if(options->render_subtree != NULL &&
           options->render_subtree(ctx, cur, &geometry, options, options->subtree_user)) {
            continue;
        }

        vk_gui_render_single_node(ctx, target, cur, cn, &geometry, options, user, NULL);

        uint32_t child = vk_gui_node_first_child(ctx, cur);
        if(child != VK_GUI_NONE32 && sp < VK_GUI_DYN_MAX_DEPTH) {
            vk_gui_render_dyn_anc_t next_anc;
            if(vk_gui_make_dyn_anc(cur, 0, &geometry, &cg, &next_anc)) {
                frame[sp++] = (vk_gui_dyn_frame_t){
                    .cur_dyn = child,
                    .anc_ox = next_anc.child_ox,
                    .anc_oy = next_anc.child_oy,
                    .anc_clip = next_anc.child_clip,
                    .anc_hidden = next_anc.hidden,
                    .anc_hit_dis = next_anc.hit_disabled,
                };
            }
        }
    }
}

bool vk_gui_render_view_with_options(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view,
                                     const vk_gui_render_options_t *options)
{
    if(!vk_gui_scene_view_valid(ctx, view) || options == NULL || options->select_visual == NULL ||
       options->target == NULL || options->target->ops == NULL)
        return false;
    void *user = options->visual_user;
    if(view->count == 0 || view->viewport.w == 0 || view->viewport.h == 0) return true;

    vk_draw_target_t target = *options->target;

    if(vk_gui_node_is_dynamic(ctx, view->first)) {
        const vk_gui_node_t *rn = vk_gui_node_get(ctx, view->first);
        vk_gui_node_geometry_t geometry;
        if(rn != NULL && vk_gui_node_get_geometry_in(ctx, view->first, &view->viewport, &geometry) &&
           geometry.visible && geometry.clip.w > 0 && geometry.clip.h > 0 &&
           (options->render_subtree == NULL ||
            !options->render_subtree(ctx, view->first, &geometry, options, options->subtree_user))) {
            vk_gui_render_single_node(ctx, &target, view->first, rn, &geometry, options, user, NULL);
            if(ctx->dyn_node_count > 0 &&
               vk_gui_node_first_child(ctx, view->first) != VK_GUI_NONE32) {
                vk_gui_children_geometry_t cg = {0};
                if(ctx->override_count > 0) (void)vk_gui_scene_children_geometry(ctx, view->first, &cg);
                vk_gui_render_dyn_anc_t root_anc;
                if(vk_gui_make_dyn_anc(view->first, 0, &geometry, &cg, &root_anc))
                    vk_gui_render_dyn_children(ctx, &target, view->first, &root_anc, options, user);
            }
        }
        vk_draw_clip_reset(&target);
        return true;
    }

    vk_gui_render_anc_t stack[VK_GUI_RENDER_STACK_CAP];
    vk_gui_render_dyn_anc_t dstack[VK_GUI_RENDER_STACK_CAP];
    uint32_t depth = 0;
    uint32_t ddepth = 0;
    uint32_t ov_idx = 0;
    bool stack_overflow = false;

    if(ctx->override_count > 0) {
        while(ov_idx < ctx->override_count && ctx->storage.overrides[ov_idx].node < view->first) {
            const vk_gui_node_override_t *entry = &ctx->storage.overrides[ov_idx++];
            uint32_t end = entry->node + ctx->nodes[entry->node].subtree;
            if(end <= view->first) continue;
            while(depth > 0 && stack[depth - 1].end <= entry->node) depth--;
            if(depth >= VK_GUI_RENDER_STACK_CAP) { stack_overflow = true; break; }

            int64_t base_ox = depth ? stack[depth - 1].ox : 0;
            int64_t base_oy = depth ? stack[depth - 1].oy : 0;
            vk_gui_rect_t base_clip = depth ? stack[depth - 1].clip : view->viewport;
            bool base_hidden = depth ? stack[depth - 1].hidden : false;
            bool base_hit_dis = depth ? stack[depth - 1].hit_disabled : false;

            const vk_gui_node_properties_t *p = &entry->properties;
            vk_gui_node_t en_layout;
            const vk_gui_node_t *en = vk_gui_node_layout(ctx, entry->node, &en_layout);
            vk_gui_rect_t ebounds = {
                vk_gui_render_coord((int64_t)en->x + base_ox + p->offset_x),
                vk_gui_render_coord((int64_t)en->y + base_oy + p->offset_y),
                p->width_enabled ? p->width : (int32_t)en->w,
                p->height_enabled ? p->height : (int32_t)en->h
            };
            vk_gui_rect_t dclip = base_clip;
            if(entry->children.clip_to_parent) vk_gui_render_intersect(&dclip, &ebounds);
            if(p->clip_enabled) {
                vk_gui_rect_t lclip = {
                    vk_gui_render_coord((int64_t)ebounds.x + p->clip_x),
                    vk_gui_render_coord((int64_t)ebounds.y + p->clip_y),
                    p->clip_width, p->clip_height
                };
                vk_gui_render_intersect(&dclip, &lclip);
            }
            stack[depth++] = (vk_gui_render_anc_t){
                .end = end,
                .ox = base_ox + p->offset_x + entry->children.offset_x,
                .oy = base_oy + p->offset_y + entry->children.offset_y,
                .clip = dclip,
                .hidden = base_hidden || p->hidden,
                .hit_disabled = base_hit_dis || p->hit_disabled,
            };
        }
    }

#if VK_ENABLE_FRAME_PLAN
    vk_render_frame_t *frame = ctx->frame;
    if(frame && frame->preparing && (view->first || view->count != ctx->h->node_count)) {
        frame->indexed = false;
        return true;
    }
    bool indexed = frame && frame->indexed && !frame->preparing &&
        view->viewport.x >= 0 && view->viewport.y >= 0 &&
        (int64_t)view->viewport.x + view->viewport.w <= frame->width &&
        (int64_t)view->viewport.y + view->viewport.h <= frame->height;
    unsigned key = indexed ? vk_frame_key(frame, view->viewport) : 0;
#endif
    vk_projector_t anchors = {0};
    for(uint32_t k = 0; k < view->count; k++) {
        uint32_t i = view->first + k;
        while(ddepth > 0 && dstack[ddepth - 1].end <= i) {
            vk_gui_render_dyn_anc_t closed = dstack[--ddepth];
            vk_gui_render_dyn_children(ctx, &target, closed.node_idx, &closed, options, user);
        }

#if VK_ENABLE_FRAME_PLAN
        if(indexed && vk_frame_misses(frame->coverage[i], key)) {
            uint32_t jump = vk_gui_static_span(ctx, i);
            k += jump - 1u;
            while(ov_idx < ctx->override_count && ctx->storage.overrides[ov_idx].node < i + jump)
                ov_idx++;
            continue;
        }
#endif
        vk_gui_node_t n_layout;
        const vk_gui_node_t *n = vk_gui_node_layout(ctx, i, &n_layout);
        const vk_gui_node_override_t *self_ov = NULL;
        vk_gui_node_geometry_t geometry;

        if(ctx->override_count == 0) {
            geometry.bounds = (vk_gui_rect_t){
                vk_gui_render_coord(n->x), vk_gui_render_coord(n->y),
                (int32_t)n->w, (int32_t)n->h
            };
            geometry.clip = view->viewport;
            geometry.visible = true;
            geometry.width_overridden = false;
            geometry.height_overridden = false;
            geometry.hit_disabled = false;
        }
        else if(!stack_overflow) {
            while(depth > 0 && stack[depth - 1].end <= i) depth--;
            int64_t base_ox = depth ? stack[depth - 1].ox : 0;
            int64_t base_oy = depth ? stack[depth - 1].oy : 0;
            vk_gui_rect_t base_clip = depth ? stack[depth - 1].clip : view->viewport;
            bool base_hidden = depth ? stack[depth - 1].hidden : false;
            bool base_hit_dis = depth ? stack[depth - 1].hit_disabled : false;

            if(ov_idx < ctx->override_count && ctx->storage.overrides[ov_idx].node == i)
                self_ov = &ctx->storage.overrides[ov_idx++];

            if(self_ov == NULL) {
                geometry.bounds = (vk_gui_rect_t){
                    vk_gui_render_coord((int64_t)n->x + base_ox),
                    vk_gui_render_coord((int64_t)n->y + base_oy),
                    (int32_t)n->w, (int32_t)n->h
                };
                geometry.clip = base_clip;
                geometry.visible = !base_hidden;
                geometry.width_overridden = false;
                geometry.height_overridden = false;
                geometry.hit_disabled = base_hit_dis;
            }
            else {
                const vk_gui_node_properties_t *p = &self_ov->properties;
                geometry.bounds = (vk_gui_rect_t){
                    vk_gui_render_coord((int64_t)n->x + base_ox + p->offset_x),
                    vk_gui_render_coord((int64_t)n->y + base_oy + p->offset_y),
                    p->width_enabled ? p->width : (int32_t)n->w,
                    p->height_enabled ? p->height : (int32_t)n->h
                };
                geometry.clip = base_clip;
                if(p->clip_enabled) {
                    vk_gui_rect_t lclip = {
                        vk_gui_render_coord((int64_t)geometry.bounds.x + p->clip_x),
                        vk_gui_render_coord((int64_t)geometry.bounds.y + p->clip_y),
                        p->clip_width, p->clip_height
                    };
                    vk_gui_render_intersect(&geometry.clip, &lclip);
                }
                geometry.visible = !base_hidden && !p->hidden;
                geometry.width_overridden = p->width_enabled;
                geometry.height_overridden = p->height_enabled;
                geometry.hit_disabled = base_hit_dis || p->hit_disabled;

                if(n->subtree > 1) {
                    if(depth < VK_GUI_RENDER_STACK_CAP) {
                        vk_gui_rect_t dclip = base_clip;
                        if(self_ov->children.clip_to_parent)
                            vk_gui_render_intersect(&dclip, &geometry.bounds);
                        if(p->clip_enabled) {
                            vk_gui_rect_t lclip = {
                                vk_gui_render_coord((int64_t)geometry.bounds.x + p->clip_x),
                                vk_gui_render_coord((int64_t)geometry.bounds.y + p->clip_y),
                                p->clip_width, p->clip_height
                            };
                            vk_gui_render_intersect(&dclip, &lclip);
                        }
                        stack[depth++] = (vk_gui_render_anc_t){
                            .end = i + n->subtree,
                            .ox = base_ox + p->offset_x + self_ov->children.offset_x,
                            .oy = base_oy + p->offset_y + self_ov->children.offset_y,
                            .clip = dclip,
                            .hidden = !geometry.visible,
                            .hit_disabled = geometry.hit_disabled,
                        };
                    }
                    else {
                        stack_overflow = true;
                    }
                }
            }
        }
        else {
            if(!vk_gui_node_get_geometry_in(ctx, i, &view->viewport, &geometry)) {
#if VK_ENABLE_FRAME_PLAN
                if(frame && frame->preparing) frame->indexed = false;
#endif
                continue;
            }
        }

        if(!geometry.visible || geometry.clip.w <= 0 || geometry.clip.h <= 0) {
            if(n->subtree > 1u && !stack_overflow) {
                uint32_t skip_end = i + n->subtree;
                if(depth > 0u && stack[depth - 1u].end == skip_end) depth--;
                k += n->subtree - 1u;
                while(ov_idx < ctx->override_count &&
                      ctx->storage.overrides[ov_idx].node < skip_end) {
                    ov_idx++;
                }
            }
            continue;
        }
#if VK_ENABLE_FRAME_PLAN
        if(frame && frame->preparing) {
            if(frame->indexed) {
                uint32_t visual = options->select_visual(ctx, i, user);
                if(visual < ctx->h->visual_count && ctx->visuals[visual].type == VK_GUI_VIS_GEOM3D)
                    frame->indexed = false; /* Projected anchors can escape layout boxes. */
                vk_gui_rect_t b = geometry.bounds;
                if(n->glyph_count || (n->flags & VK_GUI_NODE_FLAG_DYNAMIC))
                    vk_gui_scene_expand_text_bounds(ctx, i, &b);
                frame->coverage[i] = vk_frame_key(frame, b);
            }
            if(options->render_subtree)
                options->render_subtree(ctx, i, &geometry, options, options->subtree_user);
            continue;
        }
#endif
        if(options->render_subtree != NULL &&
           options->render_subtree(ctx, i, &geometry, options, options->subtree_user)) {
            if(n->subtree > 1u) {
                uint32_t skip_end = i + n->subtree;
                k += n->subtree - 1u;
                while(ov_idx < ctx->override_count &&
                      ctx->storage.overrides[ov_idx].node < skip_end) {
                    ov_idx++;
                }
            }
            continue;
        }

        vk_gui_render_dyn_anc_t dyn_anc;
        bool has_dyn_children = false;
        if(ctx->dyn_node_count > 0 && vk_gui_node_first_child(ctx, i) != VK_GUI_NONE32) {
            vk_gui_children_geometry_t cg = {0};
            if(ctx->override_count > 0) {
                if(!stack_overflow) {
                    if(self_ov != NULL) cg = self_ov->children;
                }
                else {
                    (void)vk_gui_scene_children_geometry(ctx, i, &cg);
                }
            }
            has_dyn_children = vk_gui_make_dyn_anc(i, i + n->subtree, &geometry, &cg, &dyn_anc);
        }

        vk_gui_render_single_node(ctx, &target, i, n, &geometry, options, user, &anchors);

        if(n->subtree > 1u && !stack_overflow && depth > 0u &&
           stack[depth - 1u].end == i + n->subtree &&
           (stack[depth - 1u].clip.w <= 0 || stack[depth - 1u].clip.h <= 0)) {
            uint32_t skip_end = i + n->subtree;
            depth--;
            k += n->subtree - 1u;
            while(ov_idx < ctx->override_count &&
                  ctx->storage.overrides[ov_idx].node < skip_end) {
                ov_idx++;
            }
            continue;
        }

        if(has_dyn_children) {
            if(n->subtree == 1u)
                vk_gui_render_dyn_children(ctx, &target, i, &dyn_anc, options, user);
            else if(ddepth < VK_GUI_RENDER_STACK_CAP)
                dstack[ddepth++] = dyn_anc;
        }
    }

    while(ddepth > 0) {
        vk_gui_render_dyn_anc_t closed = dstack[--ddepth];
        vk_gui_render_dyn_children(ctx, &target, closed.node_idx, &closed, options, user);
    }

    vk_draw_clip_reset(&target);
    return true;
}

bool vk_gui_render_layers_with_options(const vk_gui_ctx_t *ctx, const vk_gui_layer_t *layers,
                                       uint32_t layer_count, const vk_gui_render_options_t *options)
{
    if(ctx == NULL || ctx->h == NULL || (layer_count != 0 && layers == NULL) || options == NULL)
        return false;
    for(uint32_t i = 0; i < layer_count; i++) {
        vk_draw_clip_reset(options->target);
        if(!vk_gui_render_view_with_options(ctx, &layers[i].view, options)) {
            vk_draw_clip_reset(options->target);
            return false;
        }
    }
    vk_draw_clip_reset(options->target);
    return true;
}

bool vk_gui_render_view_with_text_alignment(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view,
                    const vk_draw_target_t *target,
                    vk_gui_visual_selector_t select_visual, vk_gui_text_align_selector_t select_align,
                    void *user)
{
    const vk_gui_render_options_t options = {
        .select_visual = select_visual, .select_text_align = select_align,
        .visual_user = user, .target = target,
    };
    return vk_gui_render_view_with_options(ctx, view, &options);
}

bool vk_gui_render_view(const vk_gui_ctx_t *ctx, const vk_gui_view_t *view,
                    const vk_draw_target_t *target,
                    vk_gui_visual_selector_t select_visual, void *user)
{
    return vk_gui_render_view_with_text_alignment(ctx, view, target, select_visual, NULL, user);
}
