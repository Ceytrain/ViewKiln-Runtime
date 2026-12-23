#include <string.h>
#include "viewkiln/asset/vk_controls_blob.h"
#include "viewkiln/interaction/vk_chart.h"

static vk_component_chart_t *vk_chart_find_uid(vk_component_chart_pool_t *pool, uint32_t uid)
{
    if(pool == NULL || pool->items == NULL || uid == 0u) return NULL;
    for(uint32_t i = 0u; i < pool->count; i++) {
        if(pool->items[i].uid == uid) return &pool->items[i];
    }
    return NULL;
}

static const vk_component_chart_t *vk_chart_find_node(const vk_component_chart_pool_t *pool, uint32_t node)
{
    if(pool == NULL || pool->items == NULL) return NULL;
    for(uint32_t i = 0u; i < pool->count; i++) {
        if(pool->items[i].node == node) return &pool->items[i];
    }
    return NULL;
}

bool vk_component_chart_pool_init(vk_component_chart_pool_t *pool,
                                  vk_gui_ctx_t *gui,
                                  vk_component_chart_t *items, uint32_t item_capacity,
                                  int16_t *sample_buf, uint32_t sample_capacity,
                                  const uint8_t *vkc, uint32_t vkc_size)
{
    if(pool == NULL) return false;
    memset(pool, 0, sizeof(*pool));
    pool->gui = gui;
    pool->items = items;
    pool->capacity = item_capacity;
    if(gui == NULL || gui->h == NULL || vkc == NULL || vkc_size == 0u) return true;
    if(!vk_controls_blob_validate(vkc, vkc_size, gui->h->node_count)) return false;

    uint32_t rec_count = vk_wire_read_u32(vkc + 8u);
    uint32_t sample_cursor = 0u;
    for(uint32_t i = 0u; i < rec_count; i++) {
        vk_ctrl_record_t rec;
        if(!vk_controls_blob_get(vkc, vkc_size, i, &rec)) return false;
        if(rec.kind != VK_CTRL_KIND_CHART) continue;
        if(pool->count >= item_capacity || items == NULL) return false;
        uint32_t cap = (uint32_t)rec.step;
        if(cap > sample_capacity - sample_cursor || sample_buf == NULL) return false;

        vk_component_chart_t *c = &items[pool->count++];
        memset(c, 0, sizeof(*c));
        c->node = rec.track_node;
        c->uid = gui->nodes[rec.track_node].user_id;
        c->samples = sample_buf + sample_cursor;
        c->capacity = cap;
        c->min_val = rec.min_val;
        c->max_val = rec.max_val;
        c->mode = (uint8_t)(rec.flags & VK_CHART_MODE_MASK);
        c->autoscale = (rec.flags & VK_CHART_FLAG_AUTOSCALE) != 0u;
        c->line_w = (rec.init_val >= 1 && rec.init_val <= 16) ? (uint8_t)rec.init_val : 2u;
        sample_cursor += cap;
    }
    return true;
}

void vk_component_chart_pool_deinit(vk_component_chart_pool_t *pool)
{
    if(pool != NULL) memset(pool, 0, sizeof(*pool));
}

bool vk_component_chart_push(vk_component_chart_pool_t *pool, uint32_t uid, int16_t sample)
{
    vk_component_chart_t *c = vk_chart_find_uid(pool, uid);
    if(c == NULL || c->samples == NULL || c->capacity == 0u) return false;
    c->samples[c->head] = sample;
    c->head = (c->head + 1u) % c->capacity;
    if(c->count < c->capacity) c->count++;
    if(pool->gui != NULL) {
        vk_gui_repaint_node(pool->gui, c->node);
    }
    return true;
}

bool vk_component_chart_set_samples(vk_component_chart_pool_t *pool, uint32_t uid,
                                    const int16_t *samples, uint32_t count)
{
    vk_component_chart_t *c = vk_chart_find_uid(pool, uid);
    if(c == NULL || c->samples == NULL || c->capacity == 0u) return false;
    if(samples == NULL || count == 0u) {
        c->count = 0u;
        c->head = 0u;
    } else {
        uint32_t start = count > c->capacity ? (count - c->capacity) : 0u;
        uint32_t n = count - start;
        for(uint32_t i = 0u; i < n; i++) {
            c->samples[i] = samples[start + i];
        }
        c->count = n;
        c->head = n % c->capacity;
    }
    if(pool->gui != NULL) {
        vk_gui_repaint_node(pool->gui, c->node);
    }
    return true;
}

static int32_t vk_chart_sample_at(const vk_component_chart_t *c, uint32_t idx)
{
#if VK_ENABLE_SERIES
    if(c->series) return vk_series_at(c->series, idx)->value;
#endif
    if(c->count < c->capacity) return c->samples[idx];
    return c->samples[(c->head + idx) % c->capacity];
}

static void vk_chart_draw_segment(const vk_draw_target_t *target,
                                  int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                                  int32_t lw, uint32_t rgba, uint8_t opa)
{
    int32_t dx = x1 - x0;
    int32_t dy = y1 - y0;
    int32_t sx = dx >= 0 ? 1 : -1;
    int32_t sy = dy >= 0 ? 1 : -1;
    if(dx < 0) dx = -dx;
    if(dy < 0) dy = -dy;
    int32_t half = lw / 2;

    /* Fast-path: merge consecutive Bresenham pixels sharing Y (shallow) or X (steep) */
    if(dx >= dy) {
        int32_t err = dx - dy;
        int32_t run_x0 = x0;
        int32_t run_y = y0;
        for(;;) {
            int32_t cx = x0;
            bool done = (x0 == x1 && y0 == y1);
            if(!done) {
                int32_t e2 = err * 2;
                if(e2 > -dy) { err -= dy; x0 += sx; }
                if(e2 < dx)  { err += dx; y0 += sy; }
            }
            if(done || y0 != run_y) {
                int32_t rx = run_x0 < cx ? run_x0 : cx;
                int32_t rw = (run_x0 < cx ? (cx - run_x0) : (run_x0 - cx)) + lw;
                vk_draw_fill(target, rx - half, run_y - half, rw, lw, rgba, opa);
                run_x0 = x0;
                run_y = y0;
            }
            if(done) break;
        }
    } else {
        int32_t err = dx - dy;
        int32_t run_x = x0;
        int32_t run_y0 = y0;
        for(;;) {
            int32_t cy = y0;
            bool done = (x0 == x1 && y0 == y1);
            if(!done) {
                int32_t e2 = err * 2;
                if(e2 > -dy) { err -= dy; x0 += sx; }
                if(e2 < dx)  { err += dx; y0 += sy; }
            }
            if(done || x0 != run_x) {
                int32_t ry = run_y0 < cy ? run_y0 : cy;
                int32_t rh = (run_y0 < cy ? (cy - run_y0) : (run_y0 - cy)) + lw;
                vk_draw_fill(target, run_x - half, ry - half, lw, rh, rgba, opa);
                run_x = x0;
                run_y0 = y0;
            }
            if(done) break;
        }
    }
}

uint8_t vk_component_chart_paint_node(const vk_component_chart_pool_t *pool, uint32_t node,
                                      const vk_gui_node_geometry_t *geom,
                                      const vk_gui_visual_t *visual,
                                      const vk_draw_target_t *target)
{
    const vk_component_chart_t *c = vk_chart_find_node(pool, node);
    if(!c) return 0u;
    uint32_t count = c->count;
#if VK_ENABLE_SERIES
    if(c->series) count = c->series->count;
#endif
    if(count == 0u || geom == NULL || visual == NULL || target == NULL) return 0u;
    if(geom->bounds.w <= 2 || geom->bounds.h <= 2) return 0u;
    if((int64_t)geom->bounds.x + geom->bounds.w <= geom->clip.x ||
       (int64_t)geom->bounds.y + geom->bounds.h <= geom->clip.y ||
       geom->bounds.x >= (int64_t)geom->clip.x + geom->clip.w ||
       geom->bounds.y >= (int64_t)geom->clip.y + geom->clip.h)
        return 0u;

    int32_t min_v = c->min_val;
    int32_t max_v = c->max_val;
    if(c->autoscale || max_v <= min_v) {
        min_v = vk_chart_sample_at(c, 0u);
        max_v = min_v;
        for(uint32_t i = 1u; i < count; i++) {
            int32_t v = vk_chart_sample_at(c, i);
            if(v < min_v) min_v = v;
            if(v > max_v) max_v = v;
        }
        if(max_v == min_v) {
            if(max_v == INT32_MAX) --min_v;
            else ++max_v;
        }
    }

    int32_t bx = geom->bounds.x;
    int32_t by = geom->bounds.y;
    int32_t bw = geom->bounds.w;
    int32_t bh = geom->bounds.h;
    int32_t lw = c->line_w > 0u ? (int32_t)c->line_w : 2;
    uint32_t color = visual->text_color != 0u ? visual->text_color : 0x3B82F6FFu;
    uint8_t opa = visual->opa > 0u ? visual->opa : 255u;
    int64_t range = (int64_t)max_v - (int64_t)min_v;

    if((visual->flags & VK_GUI_VIS_FLAG_NO_BG) == 0u) {
        vk_draw_fill(target, bx, by, bw, bh, visual->bg_color, opa);
    }

    if(c->mode == VK_CHART_MODE_BAR) {
        int32_t pad = (visual->border_w > 0 ? (int32_t)visual->border_w : 0) + 2;
        int32_t ix = bx + pad;
        int32_t iy = by + pad;
        int32_t iw = bw - pad * 2;
        int32_t ih = bh - pad * 2;
        if(iw <= 0 || ih <= 0) return VK_GUI_PAINT_BACKGROUND;
        /* Strictly clip bar series inside chart inner bounds */
        int32_t cx0 = ix > geom->clip.x ? ix : geom->clip.x;
        int32_t cy0 = iy > geom->clip.y ? iy : geom->clip.y;
        int32_t cx1 = (ix + iw) < (geom->clip.x + geom->clip.w) ? (ix + iw) : (geom->clip.x + geom->clip.w);
        int32_t cy1 = (iy + ih) < (geom->clip.y + geom->clip.h) ? (iy + ih) : (geom->clip.y + geom->clip.h);
        if(cx1 <= cx0 || cy1 <= cy0) return VK_GUI_PAINT_BACKGROUND;
        vk_draw_set_clip(target, cx0, cy0, cx1 - cx0, cy1 - cy0);

        uint32_t n = count;
        int32_t slot_w = iw / (int32_t)n;
        if(slot_w < 1) slot_w = 1;
        int32_t gap = slot_w >= 4 ? 2 : (slot_w >= 2 ? 1 : 0);
        int32_t bar_w = slot_w - gap;
        if(bar_w < 1) bar_w = 1;
        for(uint32_t i = 0u; i < n; i++) {
            int32_t v = vk_chart_sample_at(c, i);
            if(v < min_v) v = min_v;
            if(v > max_v) v = max_v;
            int32_t bar_h = (int32_t)((((int64_t)v - min_v) * (int64_t)ih) / range);
            if(bar_h < 1 && v > min_v) bar_h = 1;
            if(bar_h > ih) bar_h = ih;
            int32_t rx = ix + (int32_t)i * slot_w + gap / 2;
            int32_t ry = iy + ih - bar_h;
            if(bar_h > 0 && rx < ix + iw) {
                int32_t rw = (rx + bar_w > ix + iw) ? (ix + iw - rx) : bar_w;
                if(rw > 0) vk_draw_fill(target, rx, ry, rw, bar_h, color, opa);
            }
        }
        return VK_GUI_PAINT_BACKGROUND;
    }

    int32_t prev_x = 0, prev_y = 0;
    uint8_t area_opa = (uint8_t)((uint32_t)opa / 4u);
    for(uint32_t i = 0u; i < count; i++) {
        int32_t v = vk_chart_sample_at(c, i);
        if(v < min_v) v = min_v;
        if(v > max_v) v = max_v;
        int32_t px = count > 1u
            ? bx + 1 + (int32_t)(((int64_t)i * (int64_t)(bw - 3)) / (int64_t)(count - 1u))
            : bx + bw / 2;
        int32_t py = by + bh - 2 - (int32_t)((((int64_t)v - min_v) * (int64_t)(bh - 4)) / range);
        if(i > 0u) {
            if(c->mode == VK_CHART_MODE_AREA && area_opa > 0u) {
                int32_t steps = px - prev_x;
                if(steps < 1) steps = 1;
                for(int32_t sx = prev_x; sx <= px; sx++) {
                    int32_t iy = prev_y + (int32_t)(((int64_t)(py - prev_y) * (int64_t)(sx - prev_x)) / steps);
                    int32_t fill_h = (by + bh - 1) - iy;
                    if(fill_h > 0) vk_draw_fill(target, sx, iy, 1, fill_h, color, area_opa);
                }
            }
            vk_chart_draw_segment(target, prev_x, prev_y, px, py, lw, color, opa);
        } else {
            vk_draw_fill(target, px - lw / 2, py - lw / 2, lw, lw, color, opa);
        }
        prev_x = px;
        prev_y = py;
    }
    return VK_GUI_PAINT_BACKGROUND;
}
