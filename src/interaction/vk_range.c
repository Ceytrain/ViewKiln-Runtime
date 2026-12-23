#include <stddef.h>
#include <string.h>
#include "viewkiln/asset/vk_policy_blob.h"
#include "viewkiln/interaction/vk_range.h"
#include "vk_state_internal.h"

static vk_gui_view_t vk_range_screen_view(const vk_component_policy_t *policy)
{
    vk_gui_view_t v = {0, 0, {0, 0, 0, 0}};
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return v;
    const vk_gui_ctx_t *ctx = policy->gui;
    v.first = 0u;
    v.count = ctx->h->node_count;
    v.viewport = (vk_gui_rect_t){0, 0, (int32_t)vk_gui_width(ctx), (int32_t)vk_gui_height(ctx)};
    uint32_t count = ctx->h->sec[VK_COMPONENT_SEC_SCREENS].size / sizeof(vk_component_screen_t);
    if(count > 0u) {
        uint32_t cur = policy->screen < count ? policy->screen : 0u;
        const vk_component_screen_t *screens =
            (const vk_component_screen_t *)vk_gui_blob_section(ctx->h, VK_COMPONENT_SEC_SCREENS);
        v.first = screens[cur].first;
        v.count = screens[cur].count;
    }
    return v;
}

static bool vk_range_get_geometry(const vk_component_policy_t *policy, uint32_t node,
                                  vk_gui_node_geometry_t *out)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL || out == NULL)
        return false;
    vk_gui_view_t view = vk_range_screen_view(policy);
    return vk_gui_node_get_geometry_in(policy->gui, node, &view.viewport, out);
}

static bool vk_range_node_in_view(const vk_component_policy_t *policy, uint32_t node)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return false;
    vk_gui_view_t view = vk_range_screen_view(policy);
    return node >= view.first && node - view.first < view.count;
}

static bool vk_range_is_disabled(const vk_component_policy_t *policy, uint32_t node)
{
    return (vk_component_policy_state_get(policy, node) & VK_COMPONENT_STF_DISABLED) != 0u;
}

static void vk_range_set_pressed(vk_component_range_set_t *set,
                                 const vk_component_range_t *r, bool pressed)
{
    if(set == NULL || set->policy == NULL || r == NULL) return;
    uint8_t set_mask = pressed ? VK_COMPONENT_STF_PRESSED : VK_COMPONENT_STF_NONE;
    uint8_t clr_mask = pressed ? VK_COMPONENT_STF_NONE : VK_COMPONENT_STF_PRESSED;
    (void)vk_component_policy_state_update(set->policy, r->track_node, set_mask, clr_mask, false);
    if(r->thumb_node != VK_GUI_NONE32) {
        (void)vk_component_policy_state_update(set->policy, r->thumb_node, set_mask, clr_mask, false);
    }
}

static int32_t vk_range_clamp_i64(int64_t val, int32_t min_val, int32_t max_val)
{
    if(val < (int64_t)min_val) return min_val;
    if(val > (int64_t)max_val) return max_val;
    return (int32_t)val;
}

static int32_t vk_range_snap_value(int64_t raw, int32_t min_val, int32_t max_val,
                                   int32_t step, bool at_max_edge)
{
    if(raw <= (int64_t)min_val) return min_val;
    if(raw >= (int64_t)max_val || at_max_edge) return max_val;
    if(step <= 1) return vk_range_clamp_i64(raw, min_val, max_val);

    int64_t offset = raw - (int64_t)min_val;
    int64_t st = (int64_t)step;
    int64_t steps = (offset + st / 2) / st;
    int64_t snapped = (int64_t)min_val + steps * st;
    if(snapped > (int64_t)max_val) snapped = (int64_t)max_val;
    /* If snapping leaves a partial tail shorter than half a step and raw is closer to max_val, pick max_val. */
    if(snapped < (int64_t)max_val && snapped + st > (int64_t)max_val) {
        int64_t dist_snapped = raw > snapped ? raw - snapped : snapped - raw;
        int64_t dist_max = (int64_t)max_val - raw;
        if(dist_max < dist_snapped) snapped = (int64_t)max_val;
    }
    return vk_range_clamp_i64(snapped, min_val, max_val);
}

/* All path coordinates are layout pixels. Mount validates segment counts,
 * coordinate bounds, continuity and target nodes before this code runs. */
static vk_ctrl_record_t map_record(const vk_component_range_set_t *set, uint32_t i)
{
    vk_ctrl_record_t m = {0};
    (void)vk_controls_blob_get(set->controls, set->controls_size, i, &m);
    return m;
}

/* Round ties toward increasing coordinates, including negative offsets. */
static int32_t interpolate(int32_t a, int32_t b, int64_t t, int64_t span)
{
    int64_t v = ((int64_t)b - a) * t + span / 2;
    return a + (int32_t)((v < 0 ? v - span + 1 : v) / span);
}

static void sample_path(const vk_component_range_set_t *set, uint32_t first,
                        int64_t pos, int64_t span, int32_t *x, int32_t *y)
{
    vk_ctrl_record_t m = map_record(set, first);
    int64_t scaled = pos * m.value_slot;
    uint32_t k = pos == span ? m.value_slot - 1 : (uint32_t)(scaled / span);
    if(k) m = map_record(set, first + k);
    int64_t t = scaled - k * span;
    *x = interpolate(m.min_val, m.step, t, span);
    *y = interpolate(m.max_val, m.init_val, t, span);
}

static void apply_mappings(const vk_component_range_set_t *set, const vk_component_range_t *r)
{
    vk_gui_ctx_t *ctx = set->policy->gui;
    int64_t span = (int64_t)r->max_val - r->min_val;
    int64_t pos = (int64_t)r->value - r->min_val;
    uint32_t i = r->first_map;
    uint32_t end = i + r->map_count;
    int32_t shared_x, shared_y;
    sample_path(set, i, pos, span, &shared_x, &shared_y);
    i += map_record(set, i).value_slot;
    while(i < end) {
        vk_ctrl_record_t m = map_record(set, i);
        uint32_t node = m.fill_node;
        vk_gui_node_properties_t p;
        if(!vk_gui_node_get_properties(ctx, node, &p)) memset(&p, 0, sizeof(p));
        int32_t x, y;
        if(m.kind == VK_CTRL_KIND_VALUE_FOLLOW) {
            x = shared_x + m.min_val;
            y = shared_y + m.max_val;
        } else {
            sample_path(set, i, pos, span, &x, &y);
        }
        if(m.kind == VK_CTRL_KIND_VALUE_SIZE) {
            p.width_enabled = p.height_enabled = true;
            p.width = x;
            p.height = y;
        } else {
            p.offset_x = x;
            p.offset_y = y;
        }
        (void)vk_gui_node_set_properties(ctx, node, &p);
        i += m.value_slot;
    }
}

/* Closest point on the bounded inverse path. Q16 parameter, Q8 distances.
 * Clamp before multiplying so even extreme captured pointer events are safe. */
static int32_t project_value(const vk_component_range_set_t *set, const vk_component_range_t *r,
                             int64_t x, int64_t y)
{
    x = vk_range_clamp_i64(x, -65535, 65535);
    y = vk_range_clamp_i64(y, -65535, 65535);
    int64_t best = INT64_MAX, u = 0;
    vk_ctrl_record_t first = map_record(set, r->first_map);
    uint32_t n = first.value_slot;
    for(uint32_t i = 0; i < n; ++i) {
        vk_ctrl_record_t m = map_record(set, r->first_map + i);
        int64_t dx = m.step - m.min_val, dy = m.init_val - m.max_val;
        int64_t ax = x - m.min_val, ay = y - m.max_val;
        int64_t len = dx * dx + dy * dy;
        int64_t dot = ax * dx + ay * dy;
        int64_t t = dot <= 0 ? 0 : dot >= len ? 65536 : (dot * 65536 + len / 2) / len;
        int64_t ex = ax * 256 - dx * t / 256, ey = ay * 256 - dy * t / 256;
        int64_t distance = ex * ex + ey * ey;
        if(distance < best) {
            best = distance;
            u = i * 65536 + t;
        }
    }
    /* Outside the active band, keep capture without jumping to an unrelated
     * segment. Re-entering the band continues the same drag. */
    if(first.flags && best > (int64_t)first.flags * first.flags * 65536) return r->value;
    int64_t scale = n * 65536;
    int64_t span = (int64_t)r->max_val - r->min_val;
    if(span % r->step == 0) {
        int64_t steps = ((span / r->step) * u + scale / 2) / scale;
        return (int32_t)(r->min_val + steps * r->step);
    }
    int64_t raw = r->min_val + (span * u + scale / 2) / scale;
    return vk_range_snap_value(raw, r->min_val, r->max_val, r->step, u == scale);
}

/* Compatibility for already shipped records and the manual registration API. */
static void vk_range_legacy_visuals(vk_component_range_set_t *set, const vk_component_range_t *r)
{
    if(set == NULL || set->policy == NULL || set->policy->gui == NULL ||
       set->policy->gui->h == NULL || r == NULL || !r->used)
        return;

    vk_gui_ctx_t *ctx = set->policy->gui;
    vk_gui_node_t track_n_layout;
    const vk_gui_node_t *track_n = vk_gui_node_layout(ctx, r->track_node, &track_n_layout);
    if(track_n == NULL) return;

    int64_t span = (int64_t)r->max_val - (int64_t)r->min_val;
    if(span <= 0) return;

    int64_t pos = (int64_t)r->value - (int64_t)r->min_val;
    if(pos < 0) pos = 0;
    if(pos > span) pos = span;

    bool vertical = (r->flags & VK_RANGE_FLAG_VERTICAL) != 0u;
    bool inverted = (r->flags & VK_RANGE_FLAG_INVERTED) != 0u;

    if(r->fill_node != VK_GUI_NONE32) {
        vk_gui_node_t fill_n_layout;
        const vk_gui_node_t *fill_n = vk_gui_node_layout(ctx, r->fill_node, &fill_n_layout);
        if(fill_n != NULL) {
            vk_gui_node_properties_t props;
            if(!vk_gui_node_get_properties(ctx, r->fill_node, &props)) {
                memset(&props, 0, sizeof(props));
            }
            if(!vertical) {
                int32_t full_w = fill_n->w > 0u ? (int32_t)fill_n->w : (int32_t)track_n->w;
                if(full_w < 0) full_w = 0;
                int32_t fill_w = (int32_t)((pos * (int64_t)full_w + span / 2) / span);
                if(fill_w < 0) fill_w = 0;
                if(fill_w > full_w) fill_w = full_w;
                props.width_enabled = true;
                props.width = fill_w;
                props.offset_x = inverted ? (full_w - fill_w) : 0;
            }
            else {
                int32_t full_h = fill_n->h > 0u ? (int32_t)fill_n->h : (int32_t)track_n->h;
                if(full_h < 0) full_h = 0;
                int32_t fill_h = (int32_t)((pos * (int64_t)full_h + span / 2) / span);
                if(fill_h < 0) fill_h = 0;
                if(fill_h > full_h) fill_h = full_h;
                props.height_enabled = true;
                props.height = fill_h;
                /* Default vertical grows bottom->top (pin bottom edge); inverted grows top->bottom. */
                props.offset_y = inverted ? 0 : (full_h - fill_h);
            }
            (void)vk_gui_node_set_properties(ctx, r->fill_node, &props);
        }
    }

    if(r->thumb_node != VK_GUI_NONE32) {
        vk_gui_node_t thumb_n_layout;
        const vk_gui_node_t *thumb_n = vk_gui_node_layout(ctx, r->thumb_node, &thumb_n_layout);
        if(thumb_n != NULL) {
            vk_gui_node_properties_t props;
            if(!vk_gui_node_get_properties(ctx, r->thumb_node, &props)) {
                memset(&props, 0, sizeof(props));
            }
            if(!vertical) {
                int32_t travel = (int32_t)track_n->w - (int32_t)thumb_n->w;
                if(travel < 0) travel = 0;
                int64_t p = inverted ? (span - pos) : pos;
                int32_t target_x = (int32_t)track_n->x + (int32_t)((p * (int64_t)travel + span / 2) / span);
                int32_t target_y = (int32_t)track_n->y + ((int32_t)track_n->h - (int32_t)thumb_n->h) / 2;
                props.offset_x = target_x - (int32_t)thumb_n->x;
                props.offset_y = target_y - (int32_t)thumb_n->y;
            }
            else {
                int32_t travel = (int32_t)track_n->h - (int32_t)thumb_n->h;
                if(travel < 0) travel = 0;
                /* Default vertical: pos=0 -> bottom (track.y + travel), pos=span -> top (track.y). */
                int64_t p = inverted ? pos : (span - pos);
                int32_t target_x = (int32_t)track_n->x + ((int32_t)track_n->w - (int32_t)thumb_n->w) / 2;
                int32_t target_y = (int32_t)track_n->y + (int32_t)((p * (int64_t)travel + span / 2) / span);
                props.offset_x = target_x - (int32_t)thumb_n->x;
                props.offset_y = target_y - (int32_t)thumb_n->y;
            }
            (void)vk_gui_node_set_properties(ctx, r->thumb_node, &props);
        }
    }
}

static void vk_range_sync_visuals(vk_component_range_set_t *set, const vk_component_range_t *r)
{
    if(r->map_count) apply_mappings(set, r);
    else vk_range_legacy_visuals(set, r);
    if(r->value_slot != VK_GUI_NONE32) {
        (void)vk_component_policy_set_value(set->policy, r->value_slot, r->value);
    }
}

static bool vk_range_apply_value(vk_component_range_set_t *set, uint32_t idx,
                                 int32_t new_val, bool notify)
{
    if(set == NULL || idx >= set->count || !set->entries[idx].used) return false;
    vk_component_range_t *r = &set->entries[idx];
    new_val = vk_range_clamp_i64((int64_t)new_val, r->min_val, r->max_val);
    bool changed = (new_val != r->value);
    if(!changed && notify) return false;
    r->value = new_val;
    vk_range_sync_visuals(set, r);

    if(changed && notify && set->on_change != NULL &&
       set->policy != NULL && set->policy->gui != NULL) {
        vk_gui_node_t track_n_layout;
        const vk_gui_node_t *track_n = vk_gui_node_layout(set->policy->gui, r->track_node, &track_n_layout);
        uint32_t uid = track_n != NULL ? track_n->user_id : 0u;
        set->on_change(set->user, uid, r->value);
    }
    return changed;
}

static int32_t vk_range_value_from_point(const vk_component_range_set_t *set,
                                         const vk_component_range_t *r,
                                         int32_t x, int32_t y)
{
    vk_gui_node_geometry_t geom;
    if(!vk_range_get_geometry(set->policy, r->track_node, &geom)) {
        return r->value;
    }

    if(r->map_count)
        return project_value(set, r, (int64_t)x - geom.bounds.x, (int64_t)y - geom.bounds.y);

    /* Legacy pointer geometry for records without an inverse path. */
    bool vertical = (r->flags & VK_RANGE_FLAG_VERTICAL) != 0u;
    bool inverted = (r->flags & VK_RANGE_FLAG_INVERTED) != 0u;
    int64_t span = (int64_t)r->max_val - (int64_t)r->min_val;
    if(span <= 0) return r->min_val;

    vk_gui_node_t thumb_n_layout;
    const vk_gui_node_t *thumb_n = (r->thumb_node != VK_GUI_NONE32 && set->policy->gui != NULL)
        ? vk_gui_node_layout(set->policy->gui, r->thumb_node, &thumb_n_layout) : NULL;

    int64_t rel = 0;
    int64_t usable = 0;

    if(!vertical) {
        int32_t track_w = geom.bounds.w;
        if(track_w <= 0) return r->value;
        int32_t pad = (thumb_n != NULL && (int32_t)thumb_n->w > 0 && (int32_t)thumb_n->w < track_w)
            ? ((int32_t)thumb_n->w / 2) : 0;
        usable = (int64_t)track_w - (int64_t)pad * 2;
        if(usable <= 0) {
            pad = 0;
            usable = (int64_t)track_w;
        }
        rel = (int64_t)x - ((int64_t)geom.bounds.x + (int64_t)pad);
        if(inverted) rel = usable - rel;
    }
    else {
        int32_t track_h = geom.bounds.h;
        if(track_h <= 0) return r->value;
        int32_t pad = (thumb_n != NULL && (int32_t)thumb_n->h > 0 && (int32_t)thumb_n->h < track_h)
            ? ((int32_t)thumb_n->h / 2) : 0;
        usable = (int64_t)track_h - (int64_t)pad * 2;
        if(usable <= 0) {
            pad = 0;
            usable = (int64_t)track_h;
        }
        /* Default vertical: bottom->top; inverted: top->bottom. */
        if(!inverted) {
            rel = ((int64_t)geom.bounds.y + (int64_t)track_h - (int64_t)pad) - (int64_t)y;
        }
        else {
            rel = (int64_t)y - ((int64_t)geom.bounds.y + (int64_t)pad);
        }
    }

    if(rel <= 0) return r->min_val;
    if(rel >= usable) return r->max_val;

    int64_t raw = (int64_t)r->min_val + (rel * span + usable / 2) / usable;
    return vk_range_snap_value(raw, r->min_val, r->max_val, r->step, false);
}

static bool vk_range_hit_test_entry(const vk_component_range_set_t *set,
                                    const vk_component_range_t *r,
                                    int32_t x, int32_t y)
{
    if(!r->used || !vk_range_node_in_view(set->policy, r->track_node)) return false;
    if(vk_range_is_disabled(set->policy, r->track_node)) return false;

    vk_gui_node_geometry_t geom;
    if(vk_range_get_geometry(set->policy, r->track_node, &geom) &&
       geom.visible &&
       vk_gui_rect_contains(&geom.bounds, x, y) &&
       vk_gui_rect_contains(&geom.clip, x, y)) {
        return true;
    }

    /* Also allow grabbing a thumb that visually protrudes slightly outside the track box. */
    if(r->thumb_node != VK_GUI_NONE32 &&
       vk_range_get_geometry(set->policy, r->thumb_node, &geom) &&
       geom.visible &&
       vk_gui_rect_contains(&geom.bounds, x, y) &&
       vk_gui_rect_contains(&geom.clip, x, y)) {
        return true;
    }

    return false;
}

static void vk_range_nodes_leaving(vk_gui_ctx_t *ctx, uint32_t first, uint32_t count, void *user)
{
    (void)ctx;
    vk_component_range_set_t *set = (vk_component_range_set_t *)user;
    if(set == NULL || set->active_idx == VK_GUI_NONE32 || set->active_idx >= set->count) return;
    uint32_t track = set->entries[set->active_idx].track_node;
    if(track >= first && track - first < count) {
        vk_component_range_cancel(set);
    }
}

void vk_component_range_init(vk_component_range_set_t *set,
                             vk_component_policy_t *policy,
                             vk_component_range_t *entries,
                             uint32_t capacity,
                             vk_component_range_change_fn on_change,
                             void *user)
{
    if(set == NULL) return;
    memset(set, 0, sizeof(*set));
    set->policy = policy;
    set->entries = entries;
    set->capacity = capacity;
    set->count = 0u;
    set->active_idx = VK_GUI_NONE32;
    set->on_change = on_change;
    set->user = user;
    if(entries != NULL && capacity > 0u) {
        memset(entries, 0, (size_t)capacity * sizeof(*entries));
    }
    if(policy != NULL && policy->gui != NULL) {
        set->lifecycle.leaving = vk_range_nodes_leaving;
        set->lifecycle.user = set;
        vk_gui_hook_subscribe(policy->gui, &set->lifecycle);
    }
}

void vk_component_range_deinit(vk_component_range_set_t *set)
{
    if(set == NULL) return;
    vk_component_range_cancel(set);
    if(set->policy != NULL && set->policy->gui != NULL && set->lifecycle.leaving != NULL) {
        vk_gui_hook_unsubscribe(set->policy->gui, &set->lifecycle);
    }
    if(set->entries != NULL && set->capacity > 0u) {
        memset(set->entries, 0, (size_t)set->capacity * sizeof(*set->entries));
    }
    memset(set, 0, sizeof(*set));
    set->active_idx = VK_GUI_NONE32;
}

static bool range_add(vk_component_range_set_t *set, const vk_ctrl_record_t *rec,
                      uint16_t first, uint16_t count)
{
    if(set == NULL || set->policy == NULL || set->policy->gui == NULL ||
       set->policy->gui->h == NULL || rec == NULL)
        return false;
    if(rec->kind != VK_CTRL_KIND_RANGE) return false;
    if((rec->flags & ~VK_RANGE_FLAG_MASK) != 0u) return false;
    if(rec->min_val >= rec->max_val || rec->step < 1) return false;
    if(rec->init_val < rec->min_val || rec->init_val > rec->max_val) return false;

    uint32_t node_count = set->policy->gui->h->node_count;
    if(rec->track_node >= node_count) return false;
    if(rec->fill_node != VK_GUI_NONE32 && rec->fill_node >= node_count) return false;
    if(rec->thumb_node != VK_GUI_NONE32 && rec->thumb_node >= node_count) return false;
    if(set->entries == NULL || set->count >= set->capacity) return false;

    uint32_t idx = set->count++;
    vk_component_range_t *dst = &set->entries[idx];
    dst->track_node = rec->track_node;
    dst->fill_node  = rec->fill_node;
    dst->thumb_node = rec->thumb_node;
    dst->value_slot = rec->value_slot;
    dst->min_val    = rec->min_val;
    dst->max_val    = rec->max_val;
    dst->step       = rec->step;
    dst->value      = rec->init_val;
    dst->flags      = rec->flags;
    dst->used       = 1u;
    dst->first_map  = first;
    dst->map_count  = count;

    vk_range_sync_visuals(set, dst);
    return true;
}

bool vk_component_range_add(vk_component_range_set_t *set, const vk_ctrl_record_t *rec)
{
    return range_add(set, rec, 0, 0);
}

bool vk_component_range_load(vk_component_range_set_t *set,
                             const uint8_t *vkc, uint32_t vkc_size)
{
    if(set == NULL || set->policy == NULL || set->policy->gui == NULL ||
       set->policy->gui->h == NULL)
        return false;

    uint32_t node_count = set->policy->gui->h->node_count;
    if(!vk_controls_blob_validate(vkc, vkc_size, node_count)) return false;

    uint32_t range_count = vk_controls_blob_count_kind(vkc, vkc_size, VK_CTRL_KIND_RANGE);
    if(range_count > set->capacity) return false;

    vk_component_range_cancel(set);
    set->count = 0u;
    if(set->entries != NULL && set->capacity > 0u) {
        memset(set->entries, 0, (size_t)set->capacity * sizeof(*set->entries));
    }

    set->controls = vkc;
    set->controls_size = vkc_size;
    uint32_t total = vk_wire_read_u32(vkc + 8u);
    for(uint32_t i = 0u; i < total; i++) {
        vk_ctrl_record_t rec;
        if(!vk_controls_blob_get(vkc, vkc_size, i, &rec)) return false;
        if(rec.kind == VK_CTRL_KIND_SCROLL_SNAP) {
            (void)vk_component_policy_scroll_set_snap(set->policy, rec.track_node,
                                                      rec.min_val, rec.max_val);
            continue;
        }
        if(rec.kind != VK_CTRL_KIND_RANGE) continue;
        uint32_t first = i + 1;
        while(i + 1 < total && vk_ctrl_is_mapping(map_record(set, i + 1).kind)) ++i;
        if(!range_add(set, &rec, (uint16_t)first, (uint16_t)(i + 1 - first))) return false;
    }
    return true;
}

void vk_component_range_cancel(vk_component_range_set_t *set)
{
    if(set == NULL) return;
    if(set->active_idx != VK_GUI_NONE32 && set->active_idx < set->count) {
        vk_range_set_pressed(set, &set->entries[set->active_idx], false);
    }
    set->active_idx = VK_GUI_NONE32;
}

bool vk_component_range_pointer_down(vk_component_range_set_t *set, int32_t x, int32_t y)
{
    if(set == NULL || set->policy == NULL || set->entries == NULL || set->count == 0u)
        return false;

    vk_component_range_cancel(set);

    /* Prefer highest preorder node index (topmost visually). */
    uint32_t best = VK_GUI_NONE32;
    for(uint32_t i = 0u; i < set->count; i++) {
        if(!vk_range_hit_test_entry(set, &set->entries[i], x, y)) continue;
        if(best == VK_GUI_NONE32 || set->entries[i].track_node >= set->entries[best].track_node) {
            best = i;
        }
    }
    if(best == VK_GUI_NONE32) return false;

    set->active_idx = best;
    const vk_component_range_t *r = &set->entries[best];
    if(set->policy->focused_node != r->track_node) {
        if(set->policy->focused_node != VK_GUI_NONE32) {
            (void)vk_component_policy_set_focus(set->policy, set->policy->focused_node, false);
        }
        set->policy->focused_node = r->track_node;
    }
    (void)vk_component_policy_set_focus(set->policy, r->track_node, true);
    vk_range_set_pressed(set, r, true);

    int32_t next_val = vk_range_value_from_point(set, r, x, y);
    (void)vk_range_apply_value(set, best, next_val, true);
    return true;
}

bool vk_component_range_pointer_move(vk_component_range_set_t *set, int32_t x, int32_t y)
{
    if(set == NULL || set->active_idx == VK_GUI_NONE32 || set->active_idx >= set->count)
        return false;

    const vk_component_range_t *r = &set->entries[set->active_idx];
    if(!r->used || vk_range_is_disabled(set->policy, r->track_node)) {
        vk_component_range_cancel(set);
        return false;
    }

    int32_t next_val = vk_range_value_from_point(set, r, x, y);
    (void)vk_range_apply_value(set, set->active_idx, next_val, true);
    return true;
}

bool vk_component_range_pointer_up(vk_component_range_set_t *set, int32_t x, int32_t y)
{
    if(set == NULL || set->active_idx == VK_GUI_NONE32 || set->active_idx >= set->count)
        return false;

    uint32_t idx = set->active_idx;
    const vk_component_range_t *r = &set->entries[idx];
    if(r->used && !vk_range_is_disabled(set->policy, r->track_node)) {
        int32_t next_val = vk_range_value_from_point(set, r, x, y);
        (void)vk_range_apply_value(set, idx, next_val, true);
    }
    vk_component_range_cancel(set);
    return true;
}

static uint32_t find_node(const vk_component_range_set_t *set, uint32_t node)
{
    for(uint32_t i = 0; i < set->count; ++i)
        if(set->entries[i].used && set->entries[i].track_node == node) return i;
    return VK_GUI_NONE32;
}

bool vk_component_range_write_node(vk_component_range_set_t *set, uint32_t node, int32_t value)
{
    if(!set || !set->entries) return false;
    uint32_t idx = find_node(set, node);
    if(idx == VK_GUI_NONE32) return false;
    const vk_component_range_t *r = &set->entries[idx];
    if(value < r->min_val || value > r->max_val || ((int64_t)value - r->min_val) % r->step) return false;
    if(value != r->value) (void)vk_range_apply_value(set, idx, value, false);
    return true;
}

bool vk_component_range_handle_key(vk_component_range_set_t *set, const vk_backend_event_t *ev)
{
    if(set == NULL || set->policy == NULL || set->entries == NULL ||
       set->count == 0u || ev == NULL)
        return false;

    uint32_t focused = vk_component_policy_focused_node(set->policy);
    if(focused == VK_GUI_NONE32) return false;

    uint32_t idx = find_node(set, focused);
    if(idx == VK_GUI_NONE32) return false;

    const vk_component_range_t *r = &set->entries[idx];
    vk_gui_node_geometry_t geom;
    if(!vk_range_node_in_view(set->policy, r->track_node) ||
       vk_range_is_disabled(set->policy, r->track_node) ||
       !vk_range_get_geometry(set->policy, r->track_node, &geom) || !geom.visible)
        return false;

    int64_t delta_steps = 0;
    if(ev->type == VK_BACKEND_EV_ENCODER) {
        if(ev->dy == 0) return false;
        delta_steps = (int64_t)ev->dy;
    }
    else if(ev->type == VK_BACKEND_EV_KEY_DOWN) {
        switch(ev->key) {
            case VK_KEY_HOME:
            case VK_KEY_END:
                (void)vk_range_apply_value(set, idx, ev->key == VK_KEY_HOME ? r->min_val : r->max_val, true);
                return true;
            case VK_KEY_RIGHT:
            case VK_KEY_UP:
                delta_steps = 1;
                break;
            case VK_KEY_LEFT:
            case VK_KEY_DOWN:
                delta_steps = -1;
                break;
            default:
                return false;
        }
    }
    else {
        return false;
    }

    if((r->flags & VK_RANGE_FLAG_INVERTED) != 0u) {
        delta_steps = -delta_steps;
    }

    int64_t target = (int64_t)r->value + delta_steps * (int64_t)r->step;
    int32_t next_val = vk_range_clamp_i64(target, r->min_val, r->max_val);
    (void)vk_range_apply_value(set, idx, next_val, true);
    return true;
}

static uint32_t vk_range_find_by_uid(const vk_component_range_set_t *set, uint32_t uid)
{
    if(set == NULL || set->policy == NULL || set->policy->gui == NULL ||
       set->entries == NULL || uid == 0u)
        return VK_GUI_NONE32;
    for(uint32_t i = 0u; i < set->count; i++) {
        if(!set->entries[i].used) continue;
        const vk_gui_node_t *n = vk_gui_node_get(set->policy->gui, set->entries[i].track_node);
        if(n != NULL && n->user_id == uid) return i;
    }
    return VK_GUI_NONE32;
}

bool vk_component_range_set(vk_component_range_set_t *set, uint32_t uid, int32_t value)
{
    uint32_t idx = vk_range_find_by_uid(set, uid);
    if(idx == VK_GUI_NONE32) return false;
    (void)vk_range_apply_value(set, idx, value, false);
    return true;
}

bool vk_component_range_get(const vk_component_range_set_t *set, uint32_t uid, int32_t *out_value)
{
    if(out_value == NULL) return false;
    uint32_t idx = vk_range_find_by_uid(set, uid);
    if(idx == VK_GUI_NONE32) return false;
    *out_value = set->entries[idx].value;
    return true;
}

bool vk_component_range_active(const vk_component_range_set_t *set)
{
    return set != NULL && set->active_idx != VK_GUI_NONE32 && set->active_idx < set->count;
}
