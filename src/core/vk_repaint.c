#include <stddef.h>
#include "../scene/vk_scene_internal.h"

static bool vk_gui_repaint_has_buffer(const vk_gui_ctx_t *ctx)
{
    return ctx->storage.repaint != NULL && ctx->storage.repaint_capacity != 0;
}

static bool vk_gui_repaint_overlap(const vk_gui_rect_t *a, const vk_gui_rect_t *b)
{
    int64_t al = a->x, at = a->y, ar = (int64_t)a->x + a->w, ab = (int64_t)a->y + a->h;
    int64_t bl = b->x, bt = b->y, br = (int64_t)b->x + b->w, bb = (int64_t)b->y + b->h;
    return al < br && bl < ar && at < bb && bt < ab;
}

static bool vk_gui_repaint_touch(const vk_gui_rect_t *a, const vk_gui_rect_t *b)
{
    int64_t al = a->x, at = a->y, ar = (int64_t)a->x + a->w, ab = (int64_t)a->y + a->h;
    int64_t bl = b->x, bt = b->y, br = (int64_t)b->x + b->w, bb = (int64_t)b->y + b->h;
    return al <= br + 1 && bl <= ar + 1 && at <= bb + 1 && bt <= ab + 1;
}

static bool vk_gui_repaint_union(const vk_gui_rect_t *a, const vk_gui_rect_t *b,
                                 vk_gui_rect_t *out)
{
    int64_t l = a->x < b->x ? a->x : b->x;
    int64_t t = a->y < b->y ? a->y : b->y;
    int64_t ar = (int64_t)a->x + a->w, br = (int64_t)b->x + b->w;
    int64_t ab = (int64_t)a->y + a->h, bb = (int64_t)b->y + b->h;
    int64_t r = ar > br ? ar : br;
    int64_t bot = ab > bb ? ab : bb;
    if(r - l > INT32_MAX || bot - t > INT32_MAX) return false;
    *out = (vk_gui_rect_t){(int32_t)l, (int32_t)t, (int32_t)(r - l), (int32_t)(bot - t)};
    return true;
}

void vk_gui_repaint_all(vk_gui_ctx_t *ctx)
{
    if(ctx == NULL) return;
    ctx->repaint_count = 0;
    ctx->repaint_full = true;
}

void vk_gui_repaint_clear(vk_gui_ctx_t *ctx)
{
    if(ctx == NULL) return;
    ctx->repaint_count = 0;
    ctx->repaint_full = false;
}

void vk_gui_repaint_add(vk_gui_ctx_t *ctx, const vk_gui_rect_t *rect)
{
    if(ctx == NULL || rect == NULL || rect->w <= 0 || rect->h <= 0) return;
    if(ctx->repaint_full) return;
    if(!vk_gui_repaint_has_buffer(ctx)) {
        ctx->repaint_full = true;
        return;
    }

    vk_gui_rect_t *list = ctx->storage.repaint;
    uint32_t capacity = ctx->storage.repaint_capacity;
    vk_gui_rect_t merged = *rect;

    for(;;) {
        uint32_t i = 0;
        while(i < ctx->repaint_count && !vk_gui_repaint_touch(&list[i], &merged)) i++;
        if(i == ctx->repaint_count) {
            if(i < capacity) {
                list[i] = merged;
                ctx->repaint_count++;
                return;
            }
            /* Only on overflow. Regions are disjoint, so the incoming area
             * is constant across candidates. The expanded box may touch
             * another entry: run the normal coalescing pass again. */
            int64_t best = INT64_MAX;
            for(uint32_t j = 0; j < capacity; j++) {
                vk_gui_rect_t box;
                if(!vk_gui_repaint_union(&list[j], &merged, &box)) continue;
                int64_t growth = (int64_t)box.w * box.h - (int64_t)list[j].w * list[j].h;
                if(growth < best) {
                    best = growth;
                    i = j;
                }
            }
        }
        if(i == ctx->repaint_count || !vk_gui_repaint_union(&list[i], &merged, &merged)) {
            vk_gui_repaint_all(ctx);
            return;
        }
        list[i] = list[--ctx->repaint_count];
    }
}

void vk_gui_repaint_node(vk_gui_ctx_t *ctx, uint32_t node)
{
    if(ctx == NULL || ctx->h == NULL) return;
    vk_gui_rect_t bounds;
    if(!vk_gui_scene_subtree_bounds(ctx, node, &bounds)) return;
    if(bounds.w > 0 && bounds.h > 0) vk_gui_repaint_add(ctx, &bounds);
}

uint32_t vk_gui_repaint_count(const vk_gui_ctx_t *ctx)
{
    if(ctx == NULL || ctx->repaint_full) return 0;
    return ctx->repaint_count;
}

bool vk_gui_repaint_get(const vk_gui_ctx_t *ctx, uint32_t index, vk_gui_rect_t *out)
{
    if(ctx == NULL || out == NULL || ctx->repaint_full || index >= ctx->repaint_count) return false;
    *out = ctx->storage.repaint[index];
    return true;
}

bool vk_gui_repaint_intersects(const vk_gui_ctx_t *ctx, const vk_gui_rect_t *rect)
{
    if(ctx == NULL || rect == NULL) return true;
    if(ctx->repaint_full || !vk_gui_repaint_has_buffer(ctx)) return true;
    for(uint32_t i = 0; i < ctx->repaint_count; i++)
        if(vk_gui_repaint_overlap(&ctx->storage.repaint[i], rect)) return true;
    return false;
}

bool vk_gui_repaint_is_full(const vk_gui_ctx_t *ctx)
{
    if(ctx == NULL) return true;
    return ctx->repaint_full || !vk_gui_repaint_has_buffer(ctx);
}
