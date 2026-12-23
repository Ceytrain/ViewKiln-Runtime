#include <string.h>
#include "../scene/vk_scene_internal.h"

static int32_t vk_gui_glyph_find(const vk_gui_ctx_t *ctx, uint32_t first, uint32_t count,
                          uint32_t codepoint)
{
    int32_t lo = (int32_t)first;
    int32_t hi = (int32_t)(first + count) - 1;

    while(lo <= hi) {
        int32_t mid = lo + (hi - lo) / 2;
        uint32_t c = ctx->glyphs[mid].codepoint;
        if(c == codepoint) return mid;
        if(c < codepoint) lo = mid + 1;
        else hi = mid - 1;
    }
    return -1;
}

static uint32_t vk_gui_text_slot_index(const vk_gui_ctx_t *ctx, uint32_t slot)
{
    if(ctx == NULL || ctx->storage.text == NULL) return VK_GUI_NONE32;
    for(uint32_t i = 0; i < ctx->storage.text_count; i++)
        if(ctx->storage.text[i].used && ctx->storage.text[i].slot == slot) return i;
    return VK_GUI_NONE32;
}

static vk_gui_dyn_t *vk_gui_dyn_get(vk_gui_ctx_t *ctx, uint32_t slot)
{
    uint32_t index = vk_gui_text_slot_index(ctx, slot);
    if(index != VK_GUI_NONE32) return &ctx->storage.text[index];

    for(uint32_t i = 0; i < ctx->storage.text_count; i++) {
        if(!ctx->storage.text[i].used) {
            memset(&ctx->storage.text[i], 0, sizeof(ctx->storage.text[i]));
            ctx->storage.text[i].used = true;
            ctx->storage.text[i].slot = slot;
            return &ctx->storage.text[i];
        }
    }
    return NULL;
}

static bool vk_gui_utf8_next(const uint8_t **pp, uint32_t *out_cp)
{
    const uint8_t *p = *pp;
    uint8_t b0 = p[0];
    if(b0 < 0x80u) { *out_cp = b0; *pp = p + 1; return true; }
    if((b0 & 0xE0u) == 0xC0u) {
        if((p[1] & 0xC0u) != 0x80u) { *pp = p + 1; return false; }
        uint32_t cp = ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)(p[1] & 0x3Fu);
        if(cp < 0x80u) { *pp = p + 1; return false; }
        *out_cp = cp; *pp = p + 2; return true;
    }
    if((b0 & 0xF0u) == 0xE0u) {
        if((p[1] & 0xC0u) != 0x80u || (p[2] & 0xC0u) != 0x80u) { *pp = p + 1; return false; }
        uint32_t cp = ((uint32_t)(b0 & 0x0Fu) << 12) | ((uint32_t)(p[1] & 0x3Fu) << 6) |
                      (uint32_t)(p[2] & 0x3Fu);
        if(cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu)) { *pp = p + 1; return false; }
        *out_cp = cp; *pp = p + 3; return true;
    }
    if((b0 & 0xF8u) == 0xF0u) {
        if((p[1] & 0xC0u) != 0x80u || (p[2] & 0xC0u) != 0x80u || (p[3] & 0xC0u) != 0x80u) {
            *pp = p + 1; return false;
        }
        uint32_t cp = ((uint32_t)(b0 & 0x07u) << 18) | ((uint32_t)(p[1] & 0x3Fu) << 12) |
                      ((uint32_t)(p[2] & 0x3Fu) << 6) | (uint32_t)(p[3] & 0x3Fu);
        if(cp < 0x10000u || cp > 0x10FFFFu) { *pp = p + 1; return false; }
        *out_cp = cp; *pp = p + 4; return true;
    }
    *pp = p + 1;
    return false;
}

bool vk_gui_utf8_valid(const char *text)
{
    const uint8_t *p=(const uint8_t *)text;
    uint32_t cp;
    if(!p) return false;
    while(*p) if(!vk_gui_utf8_next(&p,&cp)) return false;
    return true;
}

typedef enum {
    VK_TEXT_WALK_ADVANCE = 0,
    VK_TEXT_WALK_SKIP,
    VK_TEXT_WALK_STOP,
} vk_gui_text_walk_act_t;

typedef struct {
    int32_t  pen;
    uint32_t byte_end;
} vk_gui_text_walk_res_t;

typedef vk_gui_text_walk_act_t (*vk_gui_text_step_fn)(
    uint32_t byte_start, uint32_t byte_end, int32_t pen,
    int32_t gi, const vk_gui_glyph_t *g, bool valid_utf8, void *user);

static vk_gui_text_walk_res_t vk_gui_walk_text(
    const vk_gui_ctx_t *ctx, uint32_t font_asset, const char *utf8,
    uint32_t byte_limit, vk_gui_text_step_fn step, void *user)
{
    const vk_gui_asset_t *fa = &ctx->assets[font_asset];
    uint32_t gfirst = fa->aux_off;
    uint32_t gcount = fa->aux_size;
    const uint8_t *base = (const uint8_t *)utf8;
    const uint8_t *p = base;
    int32_t pen = 0;

    while(*p != '\0') {
        uint32_t byte_start = (uint32_t)(p - base);
        const uint8_t *next = p;
        uint32_t cp = 0;
        bool valid_utf8 = vk_gui_utf8_next(&next, &cp);
        uint32_t byte_end = (uint32_t)(next - base);
        if(byte_end > byte_limit) break;
        p = next;

        int32_t gi = valid_utf8 ? vk_gui_glyph_find(ctx, gfirst, gcount, cp) : -1;
        const vk_gui_glyph_t *g = gi >= 0 ? &ctx->glyphs[gi] : NULL;
        vk_gui_text_walk_act_t act = step(byte_start, byte_end, pen, gi, g, valid_utf8, user);
        if(act == VK_TEXT_WALK_STOP) break;
        if(act == VK_TEXT_WALK_ADVANCE && g != NULL && (int64_t)pen + g->advance <= INT32_MAX)
            pen += (int32_t)g->advance;
    }

    return (vk_gui_text_walk_res_t){
        .pen = pen,
        .byte_end = (uint32_t)(p - base),
    };
}

/* Compiled ranges never move. Host-created slots share only the tail
 * explicitly supplied beyond the compiled plan. Compact just that tail. */
static uint32_t begin_run(vk_gui_ctx_t *ctx, vk_gui_dyn_t *d)
{
    const vk_gui_text_plan_t *plan=vk_gui_text_plan(ctx->h);
    const vk_gui_text_span_t *span=vk_gui_text_span(plan,d->slot);
    uint32_t total=ctx->storage.dyn_glyph_capacity;
    uint32_t old=d->count;
    ctx->dyn_glyph_used-=old;
    d->count=0;
    if(span) {
        if(span->start>total || span->capacity>total-span->start) return 0;
        d->glyph_offset=span->start;
        return span->capacity;
    }
    uint32_t start=plan ? plan->glyphs : 0;
    if(start>=total) return 0;
    uint32_t end=start;
    for(uint32_t i=0;i<ctx->storage.text_count;i++) {
        const vk_gui_dyn_t *p=&ctx->storage.text[i];
        if(p->used && p->count && p->glyph_offset>=start && p->glyph_offset+p->count>end)
            end=p->glyph_offset+p->count;
    }
    if(old && d->glyph_offset+old<end) {
        uint32_t next=d->glyph_offset+old;
        memmove(ctx->storage.dyn_glyphs+d->glyph_offset,ctx->storage.dyn_glyphs+next,
                (size_t)(end-next)*sizeof(*ctx->storage.dyn_glyphs));
        for(uint32_t i=0;i<ctx->storage.text_count;i++) {
            vk_gui_dyn_t *p=&ctx->storage.text[i];
            if(p->used && p->count && p->glyph_offset>=next) p->glyph_offset-=old;
        }
        end-=old;
    }
    d->glyph_offset=end;
    return total-end;
}

typedef struct {
    vk_gui_ctx_t *ctx;
    vk_gui_dyn_t *dyn;
    uint32_t      capacity;
    uint32_t      dropped;
    uint32_t      matching_count;
    int32_t       max_pen;
    bool          limit_pen;
} vk_gui_set_text_walk_t;

static vk_gui_text_walk_act_t vk_gui_set_text_step(
    uint32_t byte_start, uint32_t byte_end, int32_t pen,
    int32_t gi, const vk_gui_glyph_t *g, bool valid_utf8, void *user)
{
    (void)byte_start;
    (void)byte_end;
    vk_gui_set_text_walk_t *st = (vk_gui_set_text_walk_t *)user;
    if(!valid_utf8 || g == NULL || (uint32_t)gi > UINT16_MAX) {
        st->dropped++;
        return VK_TEXT_WALK_SKIP;
    }
    int64_t next_pen = (int64_t)pen + (int64_t)g->advance;
    if(st->limit_pen && next_pen > (int64_t)st->max_pen) {
        return VK_TEXT_WALK_STOP;
    }
    if(st->dyn->count >= st->capacity ||
       st->ctx->dyn_glyph_used >= st->ctx->storage.dyn_glyph_capacity ||
       st->ctx->storage.dyn_glyphs == NULL) {
        st->dropped++;
        return VK_TEXT_WALK_SKIP;
    }
    int64_t gx = (int64_t)pen + (int64_t)g->bearing_x;
    if(gx < INT32_MIN || gx > INT32_MAX || next_pen > INT32_MAX) {
        st->dropped++;
        return VK_TEXT_WALK_SKIP;
    }
    vk_gui_dyn_glyph_t *dst = &st->ctx->storage.dyn_glyphs[st->dyn->glyph_offset+st->dyn->count];
    if(st->dyn->count < st->matching_count &&
       (dst->glyph != (uint16_t)gi || dst->x != gx || dst->y != g->bearing_y))
        st->matching_count = 0;
    *dst = (vk_gui_dyn_glyph_t){
        .x = (int32_t)gx,
        .y = (int16_t)g->bearing_y,
        .glyph = (uint16_t)gi,
    };
    st->ctx->dyn_glyph_used++;
    st->dyn->count++;
    return VK_TEXT_WALK_ADVANCE;
}

typedef struct {
    bool valid;
    int32_t width;
    int32_t line_height;
    int32_t min_x, min_y, max_x, max_y;
} vk_gui_dyn_extents_t;

static vk_gui_dyn_extents_t vk_gui_dyn_snapshot_extents(const vk_gui_ctx_t *ctx, const vk_gui_dyn_t *d)
{
    vk_gui_dyn_extents_t ext = {0};
    if(ctx == NULL || ctx->h == NULL || d == NULL || d->count == 0u ||
       d->font_asset >= ctx->h->asset_count || ctx->storage.dyn_glyphs == NULL ||
       d->glyph_offset > ctx->storage.dyn_glyph_capacity ||
       d->count > ctx->storage.dyn_glyph_capacity - d->glyph_offset) {
        return ext;
    }
    const vk_gui_dyn_glyph_t *base = &ctx->storage.dyn_glyphs[d->glyph_offset];
    for(uint32_t g = 0u; g < d->count; g++) {
        if(base[g].glyph >= ctx->glyph_count) continue;
        const vk_gui_glyph_t *gl = &ctx->glyphs[base[g].glyph];
        if(gl->w == 0u || gl->h == 0u) continue;
        int32_t gx0 = base[g].x, gy0 = base[g].y;
        int32_t gx1 = gx0 + (int32_t)gl->w, gy1 = gy0 + (int32_t)gl->h;
        if(!ext.valid) {
            ext.min_x = gx0; ext.min_y = gy0; ext.max_x = gx1; ext.max_y = gy1;
            ext.valid = true;
        } else {
            if(gx0 < ext.min_x) ext.min_x = gx0;
            if(gy0 < ext.min_y) ext.min_y = gy0;
            if(gx1 > ext.max_x) ext.max_x = gx1;
            if(gy1 > ext.max_y) ext.max_y = gy1;
        }
    }
    if(ext.valid) {
        ext.width = d->width;
        ext.line_height = (int32_t)ctx->assets[d->font_asset].w;
    }
    return ext;
}

static void vk_gui_repaint_text_node(vk_gui_ctx_t *ctx, uint32_t node, const vk_gui_dyn_extents_t *old_ext)
{
    vk_gui_rect_t bounds;
    if(vk_gui_scene_node_bounds(ctx, node, &bounds)) vk_gui_repaint_add(ctx, &bounds);
    if(old_ext != NULL && old_ext->valid && vk_gui_scene_node_box(ctx, node, &bounds)) {
        vk_gui_scene_expand_dyn_extents(ctx, node, old_ext->width, old_ext->line_height,
                                        old_ext->min_x, old_ext->min_y,
                                        old_ext->max_x, old_ext->max_y, &bounds);
        vk_gui_repaint_add(ctx, &bounds);
    }
}

static uint32_t vk_gui_set_text_impl(vk_gui_ctx_t *ctx, uint32_t slot, const char *str,
                                     int32_t max_width, bool force_ellipsis, uint32_t owner)
{
    if(ctx == NULL) return str ? (uint32_t)strlen(str) : 0u;
    if(ctx->h == NULL || str == NULL) {
        uint32_t detail = str ? (uint32_t)strlen(str) : 0u;
        vk_gui_report_error(ctx, VK_GUI_E_FORMAT, slot, detail);
        return detail;
    }

    vk_gui_node_t resolved;
    const vk_gui_node_t *node = owner == VK_GUI_NONE32 ? NULL : vk_gui_node_layout(ctx,owner,&resolved);
    uint32_t first_node = owner;
    for(uint32_t i = 0; !node && i < ctx->h->node_count; i++) {
        if((ctx->nodes[i].flags & VK_GUI_NODE_FLAG_DYNAMIC) && ctx->nodes[i].text == slot) {
            node = vk_gui_node_layout(ctx,i,&resolved);
            first_node = i;
            break;
        }
    }
    if(node == NULL && ctx->dyn_node_count > 0 && ctx->storage.dyn_nodes != NULL) {
        for(uint32_t s = 0; s < ctx->storage.dyn_node_capacity; s++) {
            const vk_gui_dyn_node_t *dn = &ctx->storage.dyn_nodes[s];
            if(dn->used && (dn->node.flags & VK_GUI_NODE_FLAG_DYNAMIC) && dn->node.text == slot) {
                node = &dn->node;
                first_node = ctx->h->node_count + s;
                break;
            }
        }
    }
    if(node == NULL) {
        uint32_t len = (uint32_t)strlen(str);
        vk_gui_report_error(ctx, VK_GUI_E_TOOMANY, slot, len);
        return len;
    }

    if(node->visual >= ctx->h->visual_count) {
        uint32_t len = (uint32_t)strlen(str);
        vk_gui_report_error(ctx, VK_GUI_E_FORMAT, slot, len);
        return len;
    }
    const vk_gui_visual_t *v = &ctx->visuals[node->visual];
    if(v->font >= ctx->h->asset_count || ctx->assets[v->font].type != VK_GUI_ASSET_FONT) {
        uint32_t len = (uint32_t)strlen(str);
        vk_gui_report_error(ctx, VK_GUI_E_FORMAT, slot, len);
        return len;
    }

    vk_gui_dyn_t *d = vk_gui_dyn_get(ctx, slot);
    if(d == NULL) {
        uint32_t len = (uint32_t)strlen(str);
        vk_gui_report_error(ctx, VK_GUI_E_TOOMANY, slot, len);
        return len;
    }

    bool want_ellipsis = force_ellipsis || ((node->flags & VK_GUI_NODE_FLAG_ELLIPSIS) != 0u);
    int32_t limit_w = max_width > 0 ? max_width : (int32_t)node->w;
    bool apply_ellipsis = false;
    int32_t ell_glyph_idx = -1;
    uint32_t ell_repeat = 0u;
    int32_t ell_w = 0;

    if(want_ellipsis && limit_w > 0) {
        vk_gui_text_metrics_t full_m;
        if(vk_gui_text_measure(ctx, v->font, str, &full_m) && full_m.width > limit_w) {
            const vk_gui_asset_t *fa = &ctx->assets[v->font];
            int32_t dot_gi = vk_gui_glyph_find(ctx, fa->aux_off, fa->aux_size, '.');
            if(dot_gi >= 0) {
                ell_glyph_idx = dot_gi;
                ell_repeat = 3u;
                ell_w = (int32_t)ctx->glyphs[dot_gi].advance * 3;
            } else {
                int32_t u2026_gi = vk_gui_glyph_find(ctx, fa->aux_off, fa->aux_size, 0x2026u);
                if(u2026_gi >= 0) {
                    ell_glyph_idx = u2026_gi;
                    ell_repeat = 1u;
                    ell_w = (int32_t)ctx->glyphs[u2026_gi].advance;
                }
            }
            apply_ellipsis = true;
        }
    }

    /* Compare glyphs as we overwrite them. No cached string or second
     * shaping pass. A relocated or ellipsized run still takes the old path. */
    vk_gui_dyn_extents_t old_ext = vk_gui_dyn_snapshot_extents(ctx, d);
    uint32_t previous_count = d->font_asset == v->font && !apply_ellipsis ? d->count : 0;
    uint32_t previous_offset = d->glyph_offset;
    int32_t previous_width = d->width;
    uint32_t capacity=begin_run(ctx,d);
    d->font_asset = v->font;
    d->width = 0;

    vk_gui_set_text_walk_t st = {
        .capacity = capacity,
        .matching_count = previous_offset == d->glyph_offset ? previous_count : 0,
        .ctx = ctx,
        .dyn = d,
        .max_pen = apply_ellipsis ? (limit_w > ell_w ? limit_w - ell_w : 0) : 0,
        .limit_pen = apply_ellipsis,
    };
    vk_gui_text_walk_res_t res = vk_gui_walk_text(ctx, v->font, str, UINT32_MAX,
                                                  vk_gui_set_text_step, &st);
    int32_t final_pen = res.pen;
    if(apply_ellipsis && ell_glyph_idx >= 0 && (uint32_t)ell_glyph_idx <= UINT16_MAX) {
        const vk_gui_glyph_t *eg = &ctx->glyphs[ell_glyph_idx];
        for(uint32_t k = 0; k < ell_repeat; k++) {
            if(d->count >= capacity ||
               ctx->dyn_glyph_used >= ctx->storage.dyn_glyph_capacity ||
               ctx->storage.dyn_glyphs == NULL) {
                break;
            }
            int64_t gx = (int64_t)final_pen + (int64_t)eg->bearing_x;
            int64_t next_pen = (int64_t)final_pen + (int64_t)eg->advance;
            if(gx < INT32_MIN || gx > INT32_MAX || next_pen > INT32_MAX) break;
            ctx->storage.dyn_glyphs[d->glyph_offset+d->count] = (vk_gui_dyn_glyph_t){
                .x = (int32_t)gx,
                .y = (int16_t)eg->bearing_y,
                .glyph = (uint16_t)ell_glyph_idx,
            };
            ctx->dyn_glyph_used++;
            d->count++;
            final_pen = (int32_t)next_pen;
        }
    }
    d->width = final_pen;
    if(st.matching_count && st.matching_count == d->count && previous_width == final_pen &&
       !st.dropped) {
        vk_gui_report_error(ctx, VK_GUI_OK, slot, 0);
        return 0;
    }
    ctx->dirty = true;
    if(owner != VK_GUI_NONE32) {
        vk_gui_repaint_text_node(ctx, owner, &old_ext);
        vk_gui_report_error(ctx, st.dropped ? VK_GUI_E_TRUNCATED : VK_GUI_OK, slot, st.dropped);
        return st.dropped;
    }

    for(uint32_t i = first_node; i < ctx->h->node_count; i++) {
        if((ctx->nodes[i].flags & VK_GUI_NODE_FLAG_DYNAMIC) && ctx->nodes[i].text == slot) {
            vk_gui_repaint_text_node(ctx, i, &old_ext);
        }
    }
    if(ctx->dyn_node_count > 0 && ctx->storage.dyn_nodes != NULL) {
        uint32_t start_slot = first_node >= ctx->h->node_count ? first_node - ctx->h->node_count : 0u;
        for(uint32_t s = start_slot; s < ctx->storage.dyn_node_capacity; s++) {
            const vk_gui_dyn_node_t *dn = &ctx->storage.dyn_nodes[s];
            if(dn->used && (dn->node.flags & VK_GUI_NODE_FLAG_DYNAMIC) && dn->node.text == slot) {
                vk_gui_repaint_text_node(ctx, ctx->h->node_count + s, &old_ext);
            }
        }
    }
    vk_gui_report_error(ctx, st.dropped ? VK_GUI_E_TRUNCATED : VK_GUI_OK, slot, st.dropped);
    return st.dropped;
}

uint32_t vk_gui_set_text(vk_gui_ctx_t *ctx, uint32_t slot, const char *str)
{
    if(ctx != NULL && ctx->h != NULL && str != NULL) {
        for(uint32_t i = 0u; i < ctx->h->node_count; i++) {
            if((ctx->nodes[i].flags & VK_GUI_NODE_FLAG_DYNAMIC) != 0u && ctx->nodes[i].text == slot) {
                if((ctx->nodes[i].flags & VK_GUI_NODE_FLAG_MULTILINE) != 0u) {
                    return vk_gui_set_text_multiline(ctx, slot, str, 0, 0);
                }
                break;
            }
        }
    }
    return vk_gui_set_text_impl(ctx, slot, str, 0, false, VK_GUI_NONE32);
}

uint32_t vk_gui_set_text_ellipsis(vk_gui_ctx_t *ctx, uint32_t slot, const char *str, int32_t max_width)
{
    return vk_gui_set_text_impl(ctx, slot, str, max_width, true, VK_GUI_NONE32);
}

bool vk_gui_set_node_text(vk_gui_ctx_t *ctx, uint32_t node, uint32_t slot, const char *utf8)
{
    if(!ctx || !ctx->h || !utf8 || node >= ctx->h->node_count ||
       !(ctx->nodes[node].flags & VK_GUI_NODE_FLAG_DYNAMIC) || ctx->nodes[node].text != slot)
        return false;
    return vk_gui_set_text_impl(ctx, slot, utf8, 0, true, node) == 0;
}

static bool line_wrap(int32_t x, int32_t advance, int32_t width)
{
    return width > 0 && x > 0 && (int64_t)x + advance > width;
}

/* Workspace-backed byte offsets for editable runs. Same font and wrap test
 * as the glyph builder below. LF starts a new row, including at EOF. */
uint32_t vk_gui_text_rows(const vk_gui_ctx_t *ctx, uint32_t font, const char *text,
                          int32_t width, uint32_t *starts, uint32_t capacity)
{
    if(!ctx || !ctx->h || !text || !starts || !capacity || font>=ctx->h->asset_count)
        return 0;
    const vk_gui_asset_t *fa=&ctx->assets[font];
    if(fa->type!=VK_GUI_ASSET_FONT) return 0;
    const uint8_t *base=(const uint8_t *)text, *p=base;
    uint32_t n=1;
    int32_t x=0;
    starts[0]=0;
    while(*p) {
        const uint8_t *before=p;
        uint32_t cp;
        if(!vk_gui_utf8_next(&p,&cp)) return 0;
        bool lf=cp=='\n';
        int32_t i=lf ? -1 : vk_gui_glyph_find(ctx,fa->aux_off,fa->aux_size,cp);
        int32_t advance=i<0 ? 0 : ctx->glyphs[i].advance;
        if(lf || line_wrap(x,advance,width)) {
            if(n>=capacity) return 0;
            starts[n++]=(uint32_t)((lf ? p : before)-base);
            x=0;
        }
        x+=advance;
    }
    return n;
}

uint32_t vk_gui_set_text_multiline(vk_gui_ctx_t *ctx, uint32_t slot, const char *str,
                                   int32_t max_width, int32_t max_height)
{
    if(ctx == NULL) return str ? (uint32_t)strlen(str) : 0u;
    if(ctx->h == NULL || str == NULL) {
        uint32_t detail = str ? (uint32_t)strlen(str) : 0u;
        vk_gui_report_error(ctx, VK_GUI_E_FORMAT, slot, detail);
        return detail;
    }
    vk_gui_node_t resolved;
    const vk_gui_node_t *node = NULL;
    uint32_t first_node = VK_GUI_NONE32;
    for(uint32_t i = 0u; i < ctx->h->node_count; i++) {
        if((ctx->nodes[i].flags & VK_GUI_NODE_FLAG_DYNAMIC) && ctx->nodes[i].text == slot) {
            node = vk_gui_node_layout(ctx,i,&resolved);
            first_node = i;
            break;
        }
    }
    if(node == NULL && ctx->dyn_node_count > 0 && ctx->storage.dyn_nodes != NULL) {
        for(uint32_t s = 0u; s < ctx->storage.dyn_node_capacity; s++) {
            const vk_gui_dyn_node_t *dn = &ctx->storage.dyn_nodes[s];
            if(dn->used && (dn->node.flags & VK_GUI_NODE_FLAG_DYNAMIC) && dn->node.text == slot) {
                node = &dn->node;
                first_node = ctx->h->node_count + s;
                break;
            }
        }
    }
    if(node == NULL || node->visual >= ctx->h->visual_count) {
        uint32_t len = (uint32_t)strlen(str);
        vk_gui_report_error(ctx, VK_GUI_E_TOOMANY, slot, len);
        return len;
    }
    const vk_gui_visual_t *v = &ctx->visuals[node->visual];
    if(v->font >= ctx->h->asset_count || ctx->assets[v->font].type != VK_GUI_ASSET_FONT) {
        uint32_t len = (uint32_t)strlen(str);
        vk_gui_report_error(ctx, VK_GUI_E_FORMAT, slot, len);
        return len;
    }
    vk_gui_dyn_t *d = vk_gui_dyn_get(ctx, slot);
    if(d == NULL) {
        uint32_t len = (uint32_t)strlen(str);
        vk_gui_report_error(ctx, VK_GUI_E_TOOMANY, slot, len);
        return len;
    }

    const vk_gui_asset_t *fa = &ctx->assets[v->font];
    int32_t line_h = fa->w > 0 ? (int32_t)fa->w : 16;
    int32_t limit_w = max_width > 0 ? max_width : (int32_t)node->w;
    bool intrinsic=(node->flags & VK_GUI_NODE_FLAG_TEXT_INTRINSIC)!=0;
    int32_t limit_h = max_height > 0 ? max_height : intrinsic ? INT16_MAX : (int32_t)node->h;

    vk_gui_dyn_extents_t old_ext = vk_gui_dyn_snapshot_extents(ctx, d);
    uint32_t capacity=begin_run(ctx,d);
    d->font_asset = v->font;
    d->width = 0;

    const uint8_t *p = (const uint8_t *)str;
    int32_t pen_x = 0;
    int32_t line_y = 0;
    int32_t max_line_w = 0;
    uint32_t dropped = 0u;

    while(*p != '\0') {
        uint32_t cp = 0u;
        bool ok = vk_gui_utf8_next(&p, &cp);
        if(!ok) { dropped++; continue; }
        if(cp == '\r') continue;
        if(cp == '\n') {
            if(pen_x > max_line_w) max_line_w = pen_x;
            pen_x = 0;
            line_y += line_h;
            if(limit_h > 0 && line_y + line_h > limit_h) break;
            continue;
        }
        int32_t gi = vk_gui_glyph_find(ctx, fa->aux_off, fa->aux_size, cp);
        if(gi < 0 || (uint32_t)gi > UINT16_MAX) { dropped++; continue; }
        const vk_gui_glyph_t *g = &ctx->glyphs[gi];
        if(line_wrap(pen_x,g->advance,limit_w)) {
            if(pen_x > max_line_w) max_line_w = pen_x;
            pen_x = 0;
            line_y += line_h;
            if(limit_h > 0 && line_y + line_h > limit_h) break;
        }
        if(d->count >= capacity ||
           ctx->dyn_glyph_used >= ctx->storage.dyn_glyph_capacity ||
           ctx->storage.dyn_glyphs == NULL) {
            dropped++;
            continue;
        }
        int64_t gx = (int64_t)pen_x + (int64_t)g->bearing_x;
        int64_t gy = (int64_t)line_y + (int64_t)g->bearing_y;
        if(gx < INT32_MIN || gx > INT32_MAX || gy < INT16_MIN || gy > INT16_MAX) {
            dropped++;
            continue;
        }
        ctx->storage.dyn_glyphs[d->glyph_offset+d->count] = (vk_gui_dyn_glyph_t){
            .x = (int32_t)gx,
            .y = (int16_t)gy,
            .glyph = (uint16_t)gi,
        };
        ctx->dyn_glyph_used++;
        d->count++;
        if((int64_t)pen_x + (int64_t)g->advance <= INT32_MAX) pen_x += (int32_t)g->advance;
    }
    if(pen_x > max_line_w) max_line_w = pen_x;
    d->width = max_line_w;
    if(intrinsic && first_node<ctx->h->node_count) {
        int32_t height=line_y+line_h;
        if(height>limit_h) {height=limit_h; dropped++;}
        vk_gui_node_properties_t props;
        if(!vk_gui_node_get_properties(ctx,first_node,&props)) memset(&props,0,sizeof(props));
        bool enabled=height!=(int32_t)node->h;
        if(props.height_enabled!=enabled || (enabled && props.height!=height)) {
            props.height_enabled=enabled;
            props.height=enabled ? height : 0;
            if(vk_gui_node_set_properties(ctx,first_node,&props))
                vk_gui_reflow_ancestors(ctx,first_node);
            else dropped++;
        }
    }
    ctx->dirty = true;

    for(uint32_t i = first_node; i < ctx->h->node_count; i++) {
        if((ctx->nodes[i].flags & VK_GUI_NODE_FLAG_DYNAMIC) && ctx->nodes[i].text == slot) {
            vk_gui_repaint_text_node(ctx, i, &old_ext);
        }
    }
    vk_gui_report_error(ctx, dropped ? VK_GUI_E_TRUNCATED : VK_GUI_OK, slot, dropped);
    return dropped;
}

static vk_gui_text_walk_act_t vk_gui_measure_step(
    uint32_t byte_start, uint32_t byte_end, int32_t pen,
    int32_t gi, const vk_gui_glyph_t *g, bool valid_utf8, void *user)
{
    (void)byte_start;
    (void)byte_end;
    (void)gi;
    vk_gui_text_metrics_t *out = (vk_gui_text_metrics_t *)user;
    if(!valid_utf8 || g == NULL || (int64_t)pen + g->advance > INT32_MAX) {
        out->dropped++;
        return VK_TEXT_WALK_SKIP;
    }
    out->glyph_count++;
    return VK_TEXT_WALK_ADVANCE;
}

bool vk_gui_text_measure(const vk_gui_ctx_t *ctx, uint32_t font_asset, const char *utf8,
                         vk_gui_text_metrics_t *out)
{
    if(ctx == NULL || ctx->h == NULL || utf8 == NULL || out == NULL) return false;
    if(font_asset >= ctx->h->asset_count || ctx->assets[font_asset].type != VK_GUI_ASSET_FONT)
        return false;

    const vk_gui_asset_t *fa = &ctx->assets[font_asset];
    *out = (vk_gui_text_metrics_t){
        .line_height = (int32_t)fa->w,
        .ascent = (int32_t)fa->h,
    };
    vk_gui_text_walk_res_t res = vk_gui_walk_text(ctx, font_asset, utf8, UINT32_MAX,
                                                  vk_gui_measure_step, out);
    out->width = res.pen;
    return true;
}

static vk_gui_text_walk_act_t vk_gui_caret_step(
    uint32_t byte_start, uint32_t byte_end, int32_t pen,
    int32_t gi, const vk_gui_glyph_t *g, bool valid_utf8, void *user)
{
    (void)byte_start;
    (void)byte_end;
    (void)pen;
    (void)gi;
    (void)valid_utf8;
    (void)user;
    return g != NULL ? VK_TEXT_WALK_ADVANCE : VK_TEXT_WALK_SKIP;
}

int32_t vk_gui_text_caret_x(const vk_gui_ctx_t *ctx, uint32_t font_asset,
                            const char *utf8, uint32_t byte_offset)
{
    if(ctx == NULL || ctx->h == NULL || utf8 == NULL) return -1;
    if(font_asset >= ctx->h->asset_count || ctx->assets[font_asset].type != VK_GUI_ASSET_FONT)
        return -1;
    vk_gui_text_walk_res_t res = vk_gui_walk_text(ctx, font_asset, utf8, byte_offset,
                                                  vk_gui_caret_step, NULL);
    return res.pen;
}

typedef struct {
    int32_t  local_x;
    uint32_t index;
    bool     found;
} vk_gui_hit_text_walk_t;

static vk_gui_text_walk_act_t vk_gui_hit_text_step(
    uint32_t byte_start, uint32_t byte_end, int32_t pen,
    int32_t gi, const vk_gui_glyph_t *g, bool valid_utf8, void *user)
{
    (void)byte_end;
    (void)gi;
    (void)valid_utf8;
    vk_gui_hit_text_walk_t *st = (vk_gui_hit_text_walk_t *)user;
    int32_t adv = (g != NULL && (int64_t)pen + g->advance <= INT32_MAX) ? (int32_t)g->advance : 0;
    int64_t mid = (int64_t)pen + (int64_t)adv / 2;
    if((int64_t)st->local_x < mid) {
        st->index = byte_start;
        st->found = true;
        return VK_TEXT_WALK_STOP;
    }
    return adv > 0 ? VK_TEXT_WALK_ADVANCE : VK_TEXT_WALK_SKIP;
}

uint32_t vk_gui_text_hit_index(const vk_gui_ctx_t *ctx, uint32_t font_asset,
                               const char *utf8, int32_t local_x)
{
    if(ctx == NULL || ctx->h == NULL || utf8 == NULL || local_x <= 0) return 0;
    if(font_asset >= ctx->h->asset_count || ctx->assets[font_asset].type != VK_GUI_ASSET_FONT)
        return 0;
    vk_gui_hit_text_walk_t st = {.local_x = local_x};
    vk_gui_text_walk_res_t res = vk_gui_walk_text(ctx, font_asset, utf8, UINT32_MAX,
                                                  vk_gui_hit_text_step, &st);
    return st.found ? st.index : res.byte_end;
}

const vk_gui_dyn_t *vk_gui_scene_text(const vk_gui_ctx_t *ctx, uint32_t slot)
{
    uint32_t index = vk_gui_text_slot_index(ctx, slot);
    return index != VK_GUI_NONE32 ? &ctx->storage.text[index] : NULL;
}

int32_t vk_gui_text_slot_width(const vk_gui_ctx_t *ctx, uint32_t slot)
{
    const vk_gui_dyn_t *d = vk_gui_scene_text(ctx, slot);
    return d != NULL ? (int32_t)d->width : -1;
}
