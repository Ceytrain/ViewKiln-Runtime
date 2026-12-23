#include <stddef.h>
#include <string.h>
#include "viewkiln/asset/vk_policy_blob.h"
#include "viewkiln/interaction/vk_text_edit.h"
#include "vk_state_internal.h"

static vk_gui_view_t vk_text_edit_screen_view(const vk_component_policy_t *policy)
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

static bool vk_text_edit_node_in_view(const vk_component_policy_t *policy, uint32_t node)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return false;
    vk_gui_view_t view = vk_text_edit_screen_view(policy);
    return node >= view.first && node - view.first < view.count;
}

static bool vk_text_edit_get_geometry(const vk_component_policy_t *policy, uint32_t node,
                                      vk_gui_node_geometry_t *out)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL || out == NULL)
        return false;
    vk_gui_view_t view = vk_text_edit_screen_view(policy);
    return vk_gui_node_get_geometry_in(policy->gui, node, &view.viewport, out);
}

static bool vk_text_edit_is_disabled(const vk_component_policy_t *policy, uint32_t node)
{
    return (vk_component_policy_state_get(policy, node) & VK_COMPONENT_STF_DISABLED) != 0u;
}

static uint32_t vk_text_edit_encode_utf8(uint32_t cp, char out[4])
{
    if(cp == 0u || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) return 0u;
    if(cp < 0x80u) {
        out[0] = (char)cp;
        return 1u;
    }
    if(cp < 0x800u) {
        out[0] = (char)(0xC0u | (cp >> 6));
        out[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2u;
    }
    if(cp < 0x10000u) {
        out[0] = (char)(0xE0u | (cp >> 12));
        out[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[2] = (char)(0x80u | (cp & 0x3Fu));
        return 3u;
    }
    out[0] = (char)(0xF0u | (cp >> 18));
    out[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
    out[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
    out[3] = (char)(0x80u | (cp & 0x3Fu));
    return 4u;
}

static uint32_t vk_text_edit_prev_cp(const char *buf, uint32_t pos)
{
    if(pos == 0u) return 0u;
    uint32_t p = pos - 1u;
    while(p > 0u && (((uint8_t)buf[p] & 0xC0u) == 0x80u)) {
        p--;
    }
    return p;
}

static uint32_t vk_text_edit_next_cp(const char *buf, uint32_t len, uint32_t pos)
{
    if(pos >= len) return len;
    uint32_t p = pos + 1u;
    while(p < len && (((uint8_t)buf[p] & 0xC0u) == 0x80u)) {
        p++;
    }
    return p;
}

/** Build display text (masks with '*' for PASSWORD) and map caret byte offset to display byte offset. */
static const char *vk_text_edit_build_display(const vk_component_text_edit_t *e,
                                       char *out,
                                       uint32_t *out_caret_byte)
{
    if((e->flags & VK_TEXT_EDIT_FLAG_PASSWORD) == 0u) {
        if(out_caret_byte != NULL) *out_caret_byte = e->caret;
        return e->text;
    }

    uint32_t di = 0u;
    uint32_t caret_di = 0u;
    uint32_t i = 0u;
    while(i < e->len) {
        if(i == e->caret) caret_di = di;
        out[di++] = '*';
        i = vk_text_edit_next_cp(e->text, e->len, i);
    }
    if(e->caret >= e->len) caret_di = di;
    out[di] = '\0';
    if(out_caret_byte != NULL) *out_caret_byte = caret_di;
    return out;
}

static uint32_t vk_text_edit_font_asset(const vk_gui_ctx_t *ctx, uint32_t value_node)
{
    const vk_gui_node_t *n = vk_gui_node_get(ctx, value_node);
    if(n == NULL || n->visual == VK_GUI_NONE32 || ctx->h == NULL || n->visual >= ctx->h->visual_count)
        return VK_GUI_NONE32;
    return ctx->visuals[n->visual].font;
}

typedef struct {
    uint32_t *starts;
    uint32_t font, count, row;
    int32_t height, visible;
} text_rows_t;

static bool multiline(const vk_gui_ctx_t *ctx, const vk_component_text_edit_t *e)
{
    const vk_gui_node_t *v=vk_gui_node_get(ctx,e->value_node);
    return v && (v->flags & VK_GUI_NODE_FLAG_MULTILINE);
}

static bool rows_for(const vk_component_text_edit_set_t *set, const vk_component_text_edit_t *e, text_rows_t *m)
{
    const vk_gui_ctx_t *ctx=set->policy->gui;
    vk_gui_node_t v_layout;
    const vk_gui_node_t *v=vk_gui_node_layout(ctx,e->value_node, &v_layout);
    if(!multiline(ctx,e)) return false;
    m->starts=(uint32_t *)(void *)set->policy->storage.text_scratch;
    m->font=vk_text_edit_font_asset(ctx,e->value_node);
    m->count=vk_gui_text_rows(ctx,m->font,e->text,(int32_t)v->w,m->starts,set->policy->storage.text_scratch_bytes/sizeof(*m->starts));
    if(!m->count) return false;
    m->row=0;
    while(m->row+1<m->count && m->starts[m->row+1]<=e->caret) m->row++;
    m->height=(int32_t)ctx->assets[m->font].w;
    if(m->height<=0) m->height=16;
    m->visible=(int32_t)v->h/m->height;
    if(m->visible<1) m->visible=1;
    return true;
}

static uint32_t row_end(const text_rows_t *m,const vk_component_text_edit_t *e,uint32_t row)
{
    if(row+1>=m->count) return e->len;
    uint32_t end=m->starts[row+1];
    return end && e->text[end-1]=='\n' ? end-1 : end;
}

static uint32_t row_hit(const vk_gui_ctx_t *ctx, const text_rows_t *m,
                        const vk_component_text_edit_t *e,uint32_t row,int32_t x)
{
    if(row>=m->count) return e->len;
    uint32_t start=m->starts[row], n=row_end(m,e,row)-start;
    uint32_t offset=vk_gui_text_hit_index(ctx,m->font,e->text+start,x);
    return start+(offset<n ? offset : n);
}

static void vk_text_edit_sync_caret(vk_component_text_edit_set_t *set,
                                    vk_component_text_edit_t *e,
                                    const char *display_buf,
                                    uint32_t display_caret)
{
    if(set == NULL || set->policy == NULL || set->policy->gui == NULL || e == NULL)
        return;

    vk_gui_ctx_t *ctx = set->policy->gui;
    bool focused = (vk_component_policy_focused_node(set->policy) == e->track_node) &&
                   !vk_text_edit_is_disabled(set->policy, e->track_node);
    e->last_focused = focused ? 1u : 0u;

    int32_t caret_x = 0;
    int32_t total_w = 0;
    uint32_t font = vk_text_edit_font_asset(ctx, e->value_node);
    if(font != VK_GUI_NONE32 && !multiline(ctx,e)) {
        /* sync_visuals just populated the glyph run. Only an interior caret
         * needs a second walk over the UTF-8 prefix. */
        int32_t tw=vk_gui_text_slot_width(ctx,e->value_slot);
        if(tw<0) tw=vk_gui_text_caret_x(ctx,font,display_buf,UINT32_MAX);
        if(tw>=0) total_w=tw;
        int32_t cx=display_buf[display_caret] ?
            vk_gui_text_caret_x(ctx,font,display_buf,display_caret) : tw;
        if(cx>=0) caret_x=cx;
    }

    /* Horizontal scroll-to-caret so long text keeps the active caret inside the visible viewport */
    vk_gui_node_t vn_layout;
    const vk_gui_node_t *vn = vk_gui_node_layout(ctx, e->value_node, &vn_layout);
    vk_gui_node_t cn_layout;
    const vk_gui_node_t *cn = (e->caret_node != VK_GUI_NONE32) ? vk_gui_node_layout(ctx, e->caret_node, &cn_layout) : NULL;
    int32_t view_w = (vn != NULL && vn->w > 0u) ? (int32_t)vn->w : 0;
    int32_t caret_w = (cn != NULL && cn->w > 0u) ? (int32_t)cn->w : 2;
    int32_t caret_y=0, shift_x=0;
    text_rows_t rows;
    if(rows_for(set,e,&rows)) {
        int32_t row=(int32_t)rows.row;
        if(e->scroll_x>row) e->scroll_x=row;
        if(e->scroll_x+rows.visible<=row) e->scroll_x=row-rows.visible+1;
        if(e->scroll_x+rows.visible>(int32_t)rows.count)
            e->scroll_x=rows.count>(uint32_t)rows.visible ? (int32_t)rows.count-rows.visible : 0;
        uint32_t start=rows.starts[row];
        caret_x=vk_gui_text_caret_x(ctx,font,e->text+start,e->caret-start);
        if(caret_x+caret_w>view_w) caret_x=view_w>caret_w ? view_w-caret_w : 0;
        caret_y=(row-e->scroll_x)*rows.height;
        (void)vk_gui_set_text_multiline(ctx,e->value_slot,e->text+rows.starts[e->scroll_x],
                                         view_w,rows.visible*rows.height);
    } else if(view_w <= caret_w || total_w <= view_w - caret_w) {
        e->scroll_x = 0;
    } else {
        int32_t max_vis = view_w - caret_w;
        if(caret_x - e->scroll_x > max_vis) e->scroll_x = caret_x - max_vis;
        if(caret_x < e->scroll_x) e->scroll_x = caret_x;
        int32_t max_scroll = total_w - max_vis;
        if(e->scroll_x > max_scroll) e->scroll_x = max_scroll;
        if(e->scroll_x < 0) e->scroll_x = 0;
        shift_x=e->scroll_x;
    }

    if(e->value_node != VK_GUI_NONE32 && e->value_node != e->track_node) {
        vk_gui_node_properties_t vprops;
        if(!vk_gui_node_get_properties(ctx, e->value_node, &vprops)) {
            memset(&vprops, 0, sizeof(vprops));
        }
        vprops.offset_x = -shift_x;
        (void)vk_gui_node_set_properties(ctx, e->value_node, &vprops);
    }

    if(e->caret_node != VK_GUI_NONE32) {
        vk_gui_node_properties_t props;
        if(!vk_gui_node_get_properties(ctx, e->caret_node, &props)) {
            memset(&props, 0, sizeof(props));
        }
        props.hidden = !(focused && e->caret_visible);
        props.offset_x = caret_x - shift_x;
        props.offset_y = caret_y;
        (void)vk_gui_node_set_properties(ctx, e->caret_node, &props);
    }
}

static void vk_text_edit_sync_visuals(vk_component_text_edit_set_t *set,
                                      vk_component_text_edit_t *e)
{
    if(set == NULL || set->policy == NULL || set->policy->gui == NULL ||
       set->policy->gui->h == NULL || e == NULL || !e->used)
        return;

    vk_gui_ctx_t *ctx = set->policy->gui;
    uint32_t display_caret = 0u;
    const char *display_buf=vk_text_edit_build_display(e,set->policy->storage.text_scratch,&display_caret);

    if(e->value_slot != VK_GUI_NONE32) {
        if(!multiline(ctx,e)) (void)vk_gui_set_text(ctx, e->value_slot, display_buf);
        if(e->mirror) (void)vk_gui_set_text(ctx, e->mirror - 1u, display_buf);
    }

    if(e->placeholder_node != VK_GUI_NONE32) {
        vk_gui_node_properties_t props;
        if(!vk_gui_node_get_properties(ctx, e->placeholder_node, &props)) {
            memset(&props, 0, sizeof(props));
        }
        props.hidden = (e->len > 0u);
        (void)vk_gui_node_set_properties(ctx, e->placeholder_node, &props);
    }

    vk_text_edit_sync_caret(set, e, display_buf, display_caret);
}

static void vk_text_edit_notify(vk_component_text_edit_set_t *set,
                                const vk_component_text_edit_t *e,
                                bool submitted)
{
    if(set == NULL || set->on_change == NULL || set->policy == NULL ||
       set->policy->gui == NULL || e == NULL)
        return;
    const vk_gui_node_t *tn = vk_gui_node_get(set->policy->gui, e->track_node);
    uint32_t uid = tn != NULL ? tn->user_id : 0u;
    set->on_change(set->user, uid, e->text, e->len, submitted);
}

static void vk_text_edit_nodes_leaving(vk_gui_ctx_t *ctx, uint32_t first, uint32_t count, void *user)
{
    (void)ctx;
    vk_component_text_edit_set_t *set = (vk_component_text_edit_set_t *)user;
    if(set == NULL || set->entries == NULL) return;
    for(uint32_t i = 0u; i < set->count; i++) {
        vk_component_text_edit_t *e = &set->entries[i];
        if(e->used && e->track_node >= first && e->track_node - first < count) {
            e->caret_visible = 0u;
            e->last_focused = 0u;
        }
    }
}

void vk_component_text_edit_init(vk_component_text_edit_set_t *set,
                                 vk_component_policy_t *policy,
                                 vk_component_text_edit_t *entries,
                                 uint32_t capacity,
                                 vk_component_text_change_fn on_change,
                                 void *user)
{
    if(set == NULL) return;
    memset(set, 0, sizeof(*set));
    set->policy = policy;
    set->entries = entries;
    set->capacity = entries != NULL ? capacity : 0u;
    set->on_change = on_change;
    set->user = user;
    if(set->entries != NULL && set->capacity > 0u) {
        memset(set->entries, 0, (size_t)set->capacity * sizeof(set->entries[0]));
    }
    if(policy != NULL && policy->gui != NULL) {
        set->lifecycle.leaving = vk_text_edit_nodes_leaving;
        set->lifecycle.user = set;
        vk_gui_hook_subscribe(policy->gui, &set->lifecycle);
    }
}

void vk_component_text_edit_deinit(vk_component_text_edit_set_t *set)
{
    if(set == NULL) return;
    if(set->policy != NULL && set->policy->gui != NULL && set->lifecycle.leaving != NULL) {
        vk_gui_hook_unsubscribe(set->policy->gui, &set->lifecycle);
    }
    memset(set, 0, sizeof(*set));
}

/* A string table entry is a span, never assume a trailing NUL. */
static uint32_t text_units(const char *s, uint32_t len)
{
    uint32_t units = 0;
    for(uint32_t i = 0; i < len; i++) {
        uint8_t b = (uint8_t)s[i];
        if((b & 0xc0u) != 0x80u) units += b >= 0xf0u ? 2u : 1u;
    }
    return units;
}

static bool assign_text(vk_component_text_edit_t *e, const char *src, size_t n)
{
    if(!src || n > e->max_bytes || memchr(src,0,n) ||
       (e->constant_count && text_units(src,(uint32_t)n) > e->max_units)) return false;
    memmove(e->text, src, n);
    e->text[n] = 0;
    e->caret = e->len = (uint32_t)n;
    e->anchor = (uint32_t)n;
    e->blink_ms = 0u;
    return true;
}

static bool assign_constant(const vk_gui_ctx_t *ctx, vk_component_text_edit_t *e, uint32_t i)
{
    const char *src = vk_gui_string(ctx,i);
    return src && assign_text(e,src,vk_gui_strings(ctx)[i].len);
}

bool vk_component_text_edit_add(vk_component_text_edit_set_t *set, const vk_ctrl_record_t *rec)
{
    if(set == NULL || set->policy == NULL || set->policy->gui == NULL ||
       set->policy->gui->h == NULL || rec == NULL)
        return false;
    if(rec->kind != VK_CTRL_KIND_TEXT_EDIT) return false;
    if((rec->flags & ~VK_TEXT_EDIT_FLAG_MASK) != 0u) return false;
    if(set->count >= set->capacity || set->entries == NULL) return false;

    uint32_t nc = set->policy->gui->h->node_count;
    if(rec->track_node >= nc) return false;
    if(rec->fill_node != VK_GUI_NONE32 && rec->fill_node >= nc) return false;
    if(rec->thumb_node != VK_GUI_NONE32 && rec->thumb_node >= nc) return false;
    if(rec->step >= 0 && (uint32_t)rec->step >= nc) return false;

    vk_component_text_edit_t *e = &set->entries[set->count];
    memset(e, 0, sizeof(*e));
    e->track_node = rec->track_node;
    e->value_node = rec->fill_node != VK_GUI_NONE32 ? rec->fill_node : rec->track_node;
    e->caret_node = rec->thumb_node;
    e->placeholder_node = rec->step >= 0 ? (uint32_t)rec->step : VK_GUI_NONE32;
    uint32_t slot = rec->value_slot;
    if(slot == VK_GUI_NONE32) {
        const vk_gui_node_t *vn = vk_gui_node_get(set->policy->gui, e->value_node);
        if(vn != NULL && (vn->flags & VK_GUI_NODE_FLAG_DYNAMIC) != 0u) {
            slot = vn->text;
        }
    }
    e->value_slot = slot;
    e->flags = rec->flags;
    const vk_component_policy_storage_t *pool=&set->policy->storage;
    if(rec->max_val<0 || rec->init_val<0 || !pool->text_pool || !pool->text_scratch) return false;
    uint32_t units=(uint32_t)rec->max_val;
    uint64_t bytes=(uint64_t)units*(rec->init_val ? 3u : 1u)+1u;
    if(bytes>pool->text_scratch_bytes) return false;
    if(multiline(set->policy->gui,e) &&
       (((uint64_t)units+1)*sizeof(uint32_t)>pool->text_scratch_bytes ||
        ((uintptr_t)pool->text_scratch & 3u) || (e->flags & VK_TEXT_EDIT_FLAG_PASSWORD))) return false;
    const vk_gui_text_plan_t *plan=vk_gui_text_plan(set->policy->gui->h);
    const vk_gui_text_span_t *span=vk_gui_text_span(plan,slot);
    if(!span || span->capacity<units || plan->glyphs>pool->dyn_glyph_capacity) return false;
    const vk_component_text_edit_t *prev=set->count ? e-1 : NULL;
    size_t at=prev ? (size_t)(prev->text-pool->text_pool)+prev->max_bytes+1u : 0;
    if(at>pool->text_bytes || bytes>pool->text_bytes-at) return false;
    e->text=pool->text_pool+at;
    e->text[0]=0;
    e->max_bytes=(uint32_t)bytes-1u;
    e->max_units=units;
    e->caret_visible = 1u;
    e->used = 1u;

    if(rec->init_val != 0) {
        if(rec->min_val < 0) return false;
        e->constant_count = (uint16_t)rec->init_val;
        e->constants = (uint32_t)rec->min_val;
        if(!e->constant_count || !vk_gui_string(set->policy->gui,e->constants + e->constant_count - 1u))
            return false;
        e->mirror = (uint16_t)((uint32_t)rec->init_val >> 16);
        if(e->mirror) {
            span=vk_gui_text_span(plan,e->mirror-1u);
            if(!span || span->capacity<units || (e->flags & VK_TEXT_EDIT_FLAG_PASSWORD)) return false;
            uint32_t j=0;
            for(; j<nc; j++) {
                const vk_gui_node_t *v=&set->policy->gui->nodes[j];
                if((v->flags & VK_GUI_NODE_FLAG_DYNAMIC) && v->text==e->mirror-1u) break;
            }
            if(j==nc) return false;
        }
    }
    if(rec->min_val >= 0 && !assign_constant(set->policy->gui,e,(uint32_t)rec->min_val))
        return false;

    set->count++;
    vk_text_edit_sync_visuals(set, e);
    return true;
}

bool vk_component_text_edit_load(vk_component_text_edit_set_t *set,
                                 const uint8_t *vkc, uint32_t vkc_size)
{
    if(set == NULL || set->policy == NULL || set->policy->gui == NULL ||
       set->policy->gui->h == NULL)
        return false;
    if(vkc == NULL || vkc_size == 0u) return true;
    if(!vk_controls_blob_validate(vkc, vkc_size, set->policy->gui->h->node_count))
        return false;

    uint32_t needed = vk_controls_blob_count_kind(vkc, vkc_size, VK_CTRL_KIND_TEXT_EDIT);
    if(needed == 0u) return true;
    if(needed > set->capacity) return false;

    set->count = 0u;
    uint32_t total = vk_wire_read_u32(vkc + 8u);
    for(uint32_t i = 0u; i < total; i++) {
        vk_ctrl_record_t rec;
        if(!vk_controls_blob_get(vkc, vkc_size, i, &rec)) return false;
        if(rec.kind != VK_CTRL_KIND_TEXT_EDIT) continue;
        if(!vk_component_text_edit_add(set, &rec)) return false;
    }
    return true;
}

static vk_component_text_edit_t *vk_text_edit_focused(vk_component_text_edit_set_t *set)
{
    if(set == NULL || set->policy == NULL || set->entries == NULL) return NULL;
    uint32_t focused = vk_component_policy_focused_node(set->policy);
    if(focused == VK_GUI_NONE32) return NULL;
    for(uint32_t i = 0u; i < set->count; i++) {
        vk_component_text_edit_t *e = &set->entries[i];
        if(e->used && e->track_node == focused) return e;
    }
    return NULL;
}

bool vk_component_text_edit_pointer_down(vk_component_text_edit_set_t *set, int32_t x, int32_t y)
{
    if(set == NULL || set->policy == NULL || set->policy->gui == NULL ||
       set->entries == NULL || set->count == 0u)
        return false;

    vk_component_text_edit_t *hit = NULL;
    for(uint32_t i = set->count; i > 0u; i--) {
        vk_component_text_edit_t *e = &set->entries[i - 1u];
        if(!e->used || !vk_text_edit_node_in_view(set->policy, e->track_node)) continue;
        if(vk_text_edit_is_disabled(set->policy, e->track_node)) continue;
        vk_gui_node_geometry_t geom;
        if(!vk_text_edit_get_geometry(set->policy, e->track_node, &geom)) continue;
        if(!geom.visible || geom.hit_disabled) continue;
        if(vk_gui_rect_contains(&geom.bounds, x, y) &&
           vk_gui_rect_contains(&geom.clip, x, y)) {
            hit = e;
            break;
        }
    }

    if(hit == NULL) {
        /* If a text input was focused and user clicked outside it, blur it cleanly */
        vk_component_text_edit_t *prev = vk_text_edit_focused(set);
        if(prev != NULL) {
            (void)vk_component_policy_set_focus(set->policy, prev->track_node, false);
            prev->caret_visible = 0u;
            vk_text_edit_sync_visuals(set, prev);
        }
        return false;
    }

    /* Blur any other focused text edit */
    vk_component_text_edit_t *prev = vk_text_edit_focused(set);
    if(prev != NULL && prev != hit) {
        prev->caret_visible = 0u;
        vk_text_edit_sync_visuals(set, prev);
    }

    (void)vk_component_policy_set_focus(set->policy, hit->track_node, true);

    /* Compute caret index from tap X relative to value_node */
    vk_gui_node_geometry_t vgeom;
    if(vk_text_edit_get_geometry(set->policy, hit->value_node, &vgeom)) {
        uint32_t font = vk_text_edit_font_asset(set->policy->gui, hit->value_node);
        if(font != VK_GUI_NONE32) {
            const char *display_buf=vk_text_edit_build_display(hit,set->policy->storage.text_scratch,NULL);
            int32_t local_x = x - vgeom.bounds.x;
            uint32_t hit_disp = vk_gui_text_hit_index(set->policy->gui, font, display_buf, local_x);
            text_rows_t rows;
            if(rows_for(set,hit,&rows)) {
                int32_t local_y=y-vgeom.bounds.y;
                uint32_t row=(uint32_t)(hit->scroll_x+(local_y>0 ? local_y/rows.height : 0));
                hit->caret=row_hit(set->policy->gui,&rows,hit,row,local_x);
            } else if((hit->flags & VK_TEXT_EDIT_FLAG_PASSWORD) == 0u) {
                hit->caret = hit_disp <= hit->len ? hit_disp : hit->len;
            } else {
                /* Map display char index back to UTF-8 byte offset */
                uint32_t pos = 0u;
                for(uint32_t k = 0u; k < hit_disp && pos < hit->len; k++) {
                    pos = vk_text_edit_next_cp(hit->text, hit->len, pos);
                }
                hit->caret = pos;
            }
        }
    }

    hit->anchor=hit->caret;
    hit->blink_ms = 0u;
    hit->caret_visible = 1u;
    vk_text_edit_sync_visuals(set, hit);
    return true;
}

static bool vk_text_edit_accept_codepoint(const vk_component_text_edit_t *e, uint32_t cp)
{
    if(cp < 0x20u || cp == 0x7Fu) return false;
    if((e->flags & VK_TEXT_EDIT_FLAG_NUMERIC) != 0u) {
        bool is_digit = (cp >= '0' && cp <= '9');
        bool is_sign = (cp == '-' && e->caret == 0u && (e->len == 0u || e->text[0] != '-'));
        bool is_dot = (cp == '.' && strchr(e->text, '.') == NULL);
        return is_digit || is_sign || is_dot;
    }
    return true;
}

/* Edit and paste share one bounded replacement. Validate the entire change
 * before touching the selected text. The host never sees a partial paste. */
static bool replace_span(vk_component_text_edit_set_t *set, vk_component_text_edit_t *e,
                         uint32_t lo, uint32_t hi, const char *s, uint32_t n)
{
    if((e->flags & VK_TEXT_EDIT_FLAG_READONLY) || lo>hi || hi>e->len ||
       n>e->max_bytes-(e->len-(hi-lo)) || (lo==hi && !n)) return false;
    if(e->constant_count && text_units(e->text,lo)+text_units(s,n)+
       text_units(e->text+hi,e->len-hi)>e->max_units) return false;
    memmove(e->text+lo+n,e->text+hi,e->len-hi+1u);
    memcpy(e->text+lo,s,n);
    e->len=e->len-(hi-lo)+n;
    e->caret=lo+n;
    e->anchor=e->caret;
    e->blink_ms=0;
    e->caret_visible=1;
    vk_text_edit_sync_visuals(set,e);
    vk_text_edit_notify(set,e,false);
    return true;
}

static bool valid_run(vk_gui_ctx_t *ctx, const vk_component_text_edit_t *e, const char *s)
{
    if(!e->constant_count || (e->flags & VK_TEXT_EDIT_FLAG_PASSWORD)) return vk_gui_utf8_valid(s);
    vk_gui_text_metrics_t metrics;
    if(!vk_gui_text_measure(ctx,vk_text_edit_font_asset(ctx,e->value_node),s,&metrics) ||
       metrics.dropped) {
        vk_gui_report_error(ctx,VK_GUI_E_TRUNCATED,e->value_slot,1);
        return false;
    }
    return true;
}

bool vk_component_text_edit_paste(vk_component_text_edit_set_t *set, const char *utf8)
{
    if(!set || !set->policy || !utf8 || !*utf8) return false;
    vk_component_text_edit_t *e=vk_text_edit_focused(set);
    if(!e || vk_text_edit_is_disabled(set->policy,e->track_node) ||
       (e->flags & VK_TEXT_EDIT_FLAG_NUMERIC)) return false;
    char *buf=set->policy->storage.text_scratch;
    uint32_t n=0, start=0;
    bool lines=multiline(set->policy->gui,e);
    for(const char *p=utf8; *p; p++) {
        if(*p=='\r' || *p=='\n') {
            if(*p=='\r' && p[1]=='\n') p++;
            if(!lines) continue;
            buf[n]=0;
            if(!valid_run(set->policy->gui,e,buf+start)) return false;
            if(n==e->max_bytes) return false;
            buf[n++]='\n';
            start=n;
        } else {
            if((uint8_t)*p<32u || *p==127 || n==e->max_bytes) return false;
            buf[n++]=*p;
        }
    }
    buf[n]=0;
    if(!n || !valid_run(set->policy->gui,e,buf+start)) return false;
    uint32_t a=e->anchor,b=e->caret;
    return replace_span(set,e,a<b?a:b,a<b?b:a,buf,n);
}

bool vk_component_text_edit_handle_event(vk_component_text_edit_set_t *set,
                                         const vk_backend_event_t *ev)
{
    if(!set || !ev || !set->count) return false;
    vk_component_text_edit_t *e=vk_text_edit_focused(set);
    if(!e || vk_text_edit_is_disabled(set->policy,e->track_node)) return false;
    vk_gui_ctx_t *ctx=set->policy->gui;
    uint32_t a=e->anchor, b=e->caret, lo=a<b?a:b, hi=a<b?b:a;
    bool shift=(ev->mods & VK_KEY_MOD_SHIFT)!=0;
    if(ev->type==VK_BACKEND_EV_TEXT_INPUT ||
       (ev->type==VK_BACKEND_EV_KEY_DOWN && (ev->key==VK_KEY_ENTER || ev->key==VK_KEY_SPACE))) {
        uint32_t cp=ev->type==VK_BACKEND_EV_TEXT_INPUT ? ev->codepoint :
            ev->key==VK_KEY_SPACE ? ' ' : '\n';
        if(cp=='\n') {
            if(!multiline(ctx,e)) {
                if(ev->type==VK_BACKEND_EV_KEY_DOWN) vk_text_edit_notify(set,e,true);
                return true;
            }
        } else if(!vk_text_edit_accept_codepoint(e,cp)) return true;
        char bytes[5]={0};
        uint32_t n=vk_text_edit_encode_utf8(cp,bytes);
        if(n && (cp=='\n' || valid_run(ctx,e,bytes))) (void)replace_span(set,e,lo,hi,bytes,n);
        return true;
    }
    if(ev->type!=VK_BACKEND_EV_KEY_DOWN) return false;
    switch(ev->key) {
        case VK_KEY_BACKSPACE:
        case VK_KEY_DELETE:
            if(lo==hi) {
                if(ev->key==VK_KEY_BACKSPACE) lo=vk_text_edit_prev_cp(e->text,lo);
                else hi=vk_text_edit_next_cp(e->text,e->len,hi);
            }
            (void)replace_span(set,e,lo,hi,"",0);
            return true;
        case VK_KEY_LEFT:
            e->caret=!shift && lo!=hi ? lo : vk_text_edit_prev_cp(e->text,b);
            break;
        case VK_KEY_RIGHT:
            e->caret=!shift && lo!=hi ? hi : vk_text_edit_next_cp(e->text,e->len,b);
            break;
        case VK_KEY_UP:
        case VK_KEY_DOWN:
        case VK_KEY_HOME:
        case VK_KEY_END: {
            text_rows_t m;
            bool up=ev->key==VK_KEY_UP, home=ev->key==VK_KEY_HOME;
            if(!rows_for(set,e,&m) || (ev->mods & VK_KEY_MOD_CTRL)) {
                if(up || ev->key==VK_KEY_DOWN) return false;
                e->caret=home ? 0 : e->len;
            } else if(home) e->caret=m.starts[m.row];
            else if(ev->key==VK_KEY_END) e->caret=row_end(&m,e,m.row);
            else if(up && !m.row) e->caret=0;
            else {
                uint32_t start=m.starts[m.row];
                int32_t x=vk_gui_text_caret_x(ctx,m.font,e->text+start,e->caret-start);
                e->caret=row_hit(ctx,&m,e,up ? m.row-1 : m.row+1,x);
            }
            break;
        }
        case VK_KEY_ESCAPE: {
            (void)vk_component_policy_set_focus(set->policy, e->track_node, false);
            e->caret_visible = 0u;
            vk_text_edit_sync_visuals(set, e);
            return true;
        }
        default:
            return false;
    }
    if(!shift) e->anchor=e->caret;
    e->blink_ms=0;
    e->caret_visible=1;
    vk_text_edit_sync_visuals(set,e);
    return true;
}

bool vk_component_text_edit_tick(vk_component_text_edit_set_t *set, uint32_t dt_ms)
{
    if(set == NULL || set->policy == NULL || set->entries == NULL || set->count == 0u)
        return false;

    uint32_t focused = vk_component_policy_focused_node(set->policy);
    bool any_focused = false;
    for(uint32_t i = 0u; i < set->count; i++) {
        vk_component_text_edit_t *e = &set->entries[i];
        if(!e->used) continue;
        bool is_foc = (focused == e->track_node) &&
                      !vk_text_edit_is_disabled(set->policy, e->track_node);
        if(is_foc) {
            any_focused = true;
            if(!e->last_focused) {
                e->blink_ms = 0u;
                e->caret_visible = 1u;
                vk_text_edit_sync_visuals(set, e);
            } else if(dt_ms > 0u) {
                e->blink_ms += dt_ms;
                if(e->blink_ms >= VK_TEXT_EDIT_BLINK_MS) {
                    e->blink_ms %= VK_TEXT_EDIT_BLINK_MS;
                    e->caret_visible = e->caret_visible ? 0u : 1u;
                    vk_gui_node_properties_t props;
                    if(e->caret_node!=VK_GUI_NONE32 &&
                       vk_gui_node_get_properties(set->policy->gui,e->caret_node,&props)) {
                        props.hidden=!e->caret_visible;
                        (void)vk_gui_node_set_properties(set->policy->gui,e->caret_node,&props);
                    }
                }
            }
        } else if(e->last_focused) {
            e->caret_visible = 0u;
            vk_text_edit_sync_visuals(set, e);
        }
    }
    return any_focused;
}

static vk_component_text_edit_t *vk_text_edit_find_by_uid(const vk_component_text_edit_set_t *set,
                                                          uint32_t uid)
{
    if(set == NULL || set->policy == NULL || set->policy->gui == NULL ||
       set->entries == NULL || uid == 0u)
        return NULL;
    for(uint32_t i = 0u; i < set->count; i++) {
        vk_component_text_edit_t *e = &set->entries[i];
        if(!e->used) continue;
        const vk_gui_node_t *tn = vk_gui_node_get(set->policy->gui, e->track_node);
        if(tn != NULL && tn->user_id == uid) return e;
    }
    return NULL;
}

bool vk_component_text_edit_set(vk_component_text_edit_set_t *set, uint32_t uid, const char *utf8)
{
    vk_component_text_edit_t *e = vk_text_edit_find_by_uid(set, uid);
    if(e == NULL) return false;
    const char *src = utf8 != NULL ? utf8 : "";
    if(!assign_text(e,src,strlen(src))) return false;
    vk_text_edit_sync_visuals(set, e);
    return true;
}

const char *vk_component_text_edit_get(const vk_component_text_edit_set_t *set, uint32_t uid)
{
    const vk_component_text_edit_t *e = vk_text_edit_find_by_uid(set, uid);
    return e != NULL ? e->text : NULL;
}

bool vk_component_text_edit_has_focus(const vk_component_text_edit_set_t *set)
{
    if(set == NULL || set->policy == NULL || set->entries == NULL) return false;
    uint32_t focused = vk_component_policy_focused_node(set->policy);
    if(focused == VK_GUI_NONE32) return false;
    for(uint32_t i = 0u; i < set->count; i++) {
        if(set->entries[i].used && set->entries[i].track_node == focused) return true;
    }
    return false;
}

uint32_t vk_component_text_event_length(const vk_component_text_edit_set_t *set, uint32_t uid,
                                        uint32_t bytes)
{
    const vk_component_text_edit_t *e = vk_text_edit_find_by_uid(set,uid);
    return e && e->constant_count ? text_units(e->text,e->len) : bytes;
}

bool vk_component_text_edit_write(vk_component_text_edit_set_t *set, uint32_t node, int32_t index)
{
    if(!set || !set->policy || index < 0) return false;
    for(uint32_t i=0; i<set->count; i++) {
        vk_component_text_edit_t *e=&set->entries[i];
        if(!e->used || e->track_node!=node) continue;
        if(index>=e->constant_count || !assign_constant(set->policy->gui,e,e->constants+(uint32_t)index))
            return false;
        vk_text_edit_sync_visuals(set,e);
        return true;
    }
    return false;
}
