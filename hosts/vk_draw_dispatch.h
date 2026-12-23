/* Optional synchronous RGB565 host adapter. Only public backend interfaces.
 * Storage, immutable provider list and all provider contexts belong to the caller. */
#ifndef VK_HOST_DRAW_DISPATCH_H
#define VK_HOST_DRAW_DISPATCH_H
#include "viewkiln/backend/vk_backend_fb_target.h"

typedef enum {
    VK_DRAW_DECLINED, /* No writes or outstanding work. The next provider may try. */
    VK_DRAW_DONE,     /* Entire request complete and visible. */
    VK_DRAW_FAILED    /* Partial or unknown result. Discard this tile, never replay. */
} vk_draw_result_t;

typedef enum {
    VK_DRAW_FILL, VK_DRAW_COPY, VK_DRAW_A8, VK_DRAW_BGRA, VK_DRAW_RGB565_A8,
    VK_DRAW_COVERAGE, VK_DRAW_KIND_COUNT
} vk_draw_kind_t;

/* Rectangles are already clipped and offset. Source strides are bytes, dst_stride
 * is RGB565 pixels. Coverage supplies the clip as dst/w/h, with origin relative
 * to that clip. Preserve order and clip each sample, including partial footprints. */
typedef struct {
    uint16_t *dst;
    int32_t dst_stride, w, h;
    const uint8_t *src, *alpha;
    int32_t stride, alpha_stride;
    uint32_t rgba;
    uint8_t opa;
    const vk_coverage_t *points;
    uint32_t count;
    int32_t ox, oy;
} vk_draw_request_t;

typedef vk_draw_result_t (*vk_draw_try_fn)(void *, const vk_draw_request_t *);
typedef struct {
    vk_draw_try_fn run[VK_DRAW_KIND_COUNT];
} vk_draw_provider_ops_t;
typedef struct {
    const vk_draw_provider_ops_t *ops;
    void *user;
} vk_draw_provider_t;

typedef struct {
    vk_fb_target_t fb;
    vk_draw_target_t sw;
    const vk_draw_provider_t *providers;
    size_t count;
    int32_t ox, oy;
    vk_draw_scratch_t *scratch;
    bool failed, software_only;
} vk_host_draw_t;

/* Redistribute spare rows across the same number of transfers. The host
 * supplies a positive limit already rounded down to its row alignment. */
static inline int32_t vk_host_balance_rows(int32_t height, int32_t limit, int32_t align)
{
    if(height <= limit) return limit;
    int32_t bands = 1 + (height - 1) / limit;
    return (1 + ((height - 1) / bands) / align) * align;
}

/* Only the current, CPU-owned RGB565 slot. The tail expires with this tile,
 * so it must not be used as a persistent cache across bands. */
static inline vk_draw_scratch_t vk_host_tile_tail(uint16_t *pixels, size_t capacity,
                                                  size_t drawn)
{
    vk_draw_scratch_t tail = {0};
    if(!pixels || drawn >= capacity || capacity > UINT32_MAX / sizeof(*pixels)) return tail;
    uint8_t *end = (uint8_t *)(pixels + drawn);
    size_t bytes = (capacity - drawn) * sizeof(*pixels);
    size_t pad = (8u - ((uintptr_t)end & 7u)) & 7u;
    if(bytes > pad) {
        tail.data = end + pad;
        tail.capacity = (uint32_t)(bytes - pad);
    }
    return tail;
}

/* Initialize in place for each fresh tile. A failed tile must be abandoned;
 * clip resets, diagnostic switches and subsequent draws cannot clear failure. */
static inline bool vk_host_draw_init(vk_host_draw_t *t, uint16_t *pixels, int32_t stride,
                                     int32_t ox, int32_t oy, int32_t w, int32_t h,
                                     const vk_draw_provider_t *providers, size_t count)
{
    if(!t) return false;
    *t = (vk_host_draw_t){ .failed=true };
    if(!pixels || w<=0 || h<=0 || stride<w || (count && !providers) ||
       (size_t)h > SIZE_MAX / sizeof(uint16_t) / (size_t)stride) return false;
    vk_fb_target_init(&t->fb,pixels,w,h);
    t->fb.stride=stride;
    t->sw=vk_fb_target_draw(&t->fb);
    t->ox=ox;
    t->oy=oy;
    t->providers=providers;
    t->count=count;
    t->failed=false;
    return true;
}

static inline bool vk_host_draw_ok(const vk_host_draw_t *t)
{
    return t && !t->failed;
}

/* False is the only path to the software reference. No provider may retain
 * pointers or continue to access the tile after returning, including on error. */
static inline bool vk_host_try_draw(vk_host_draw_t *t, vk_draw_kind_t kind,
                                    const vk_draw_request_t *r)
{
    if(t->software_only) return false;
    for(size_t i=0; i<t->count; ++i) {
        const vk_draw_provider_t *p=t->providers+i;
        if(!p->ops || !p->ops->run[kind]) continue;
        vk_draw_result_t result=p->ops->run[kind](p->user,r);
        if(result==VK_DRAW_DECLINED) continue;
        if(result!=VK_DRAW_DONE) t->failed=true;
        return true;
    }
    return false;
}

static inline bool vk_host_intersect(const vk_host_draw_t *t, int64_t x, int64_t y,
                                      int32_t w, int32_t h, int32_t *dx, int32_t *dy,
                                      int32_t *cw, int32_t *ch)
{
    const vk_fb_target_t *f=&t->fb;
    if(f->clip_empty || w<=0 || h<=0) return false;
    int64_t l=x>f->clip_x ? x : f->clip_x, top=y>f->clip_y ? y : f->clip_y;
    int64_t right=(int64_t)f->clip_x+f->clip_w, bottom=(int64_t)f->clip_y+f->clip_h;
    if(right>x+w) right=x+w;
    if(bottom>y+h) bottom=y+h;
    if(right<=l || bottom<=top) return false;
    *dx=(int32_t)l; *dy=(int32_t)top;
    *cw=(int32_t)(right-l); *ch=(int32_t)(bottom-top);
    return true;
}

static inline void vk_host_rect(vk_host_draw_t *t, vk_draw_kind_t kind,
                                int32_t x, int32_t y, vk_draw_request_t r)
{
    if(t->failed || !r.opa) return;
    int64_t lx=(int64_t)x-t->ox, ly=(int64_t)y-t->oy;
    int32_t dx,dy,sw=r.w,sh=r.h;
    if(!vk_host_intersect(t,lx,ly,sw,sh,&dx,&dy,&r.w,&r.h)) return;
    if(kind!=VK_DRAW_FILL) {
        int bpp=kind==VK_DRAW_A8 ? 1 : kind==VK_DRAW_BGRA ? 4 : 2;
        if(!r.src || r.stride/bpp<sw || (size_t)sh>SIZE_MAX/(size_t)r.stride ||
           (kind==VK_DRAW_RGB565_A8 && (!r.alpha || r.alpha_stride<sw ||
             (size_t)sh>SIZE_MAX/(size_t)r.alpha_stride))) {
            t->failed=true;
            return;
        }
        size_t sx=(size_t)(dx-lx), sy=(size_t)(dy-ly);
        r.src+=sy*(size_t)r.stride+sx*(size_t)bpp;
        if(r.alpha) r.alpha+=sy*(size_t)r.alpha_stride+sx;
    }
    r.dst_stride=t->fb.stride;
    r.dst=t->fb.pixels+(size_t)dy*r.dst_stride+dx;
    /* COPY providers never receive a request requiring alpha blending. */
    if((kind!=VK_DRAW_COPY || r.opa==255) && vk_host_try_draw(t,kind,&r)) return;
    const vk_draw_target_t *s=&t->sw;
    switch(kind) {
    case VK_DRAW_FILL: vk_draw_fill(s,dx,dy,r.w,r.h,r.rgba,r.opa); break;
    case VK_DRAW_A8: vk_draw_blit_a8(s,dx,dy,r.src,r.w,r.h,r.stride,r.rgba,r.opa); break;
    case VK_DRAW_BGRA: vk_draw_blit_rgba(s,dx,dy,r.src,r.w,r.h,r.stride,r.opa); break;
    case VK_DRAW_COPY: vk_draw_blit_rgb565(s,dx,dy,r.src,r.w,r.h,r.stride,r.opa); break;
    case VK_DRAW_RGB565_A8:
        vk_draw_blit_rgb565a8(s,dx,dy,r.src,r.stride,r.alpha,r.alpha_stride,r.w,r.h,r.opa);
        break;
    default: t->failed=true; break;
    }
}

static inline void vk_host_fill(void *ctx,int32_t x,int32_t y,int32_t w,int32_t h,
                                uint32_t rgba,uint8_t opa)
{
    vk_host_rect(ctx,VK_DRAW_FILL,x,y,(vk_draw_request_t){.w=w,.h=h,.rgba=rgba,.opa=opa});
}

static inline void vk_host_a8(void *ctx,int32_t x,int32_t y,const uint8_t *src,
                              int32_t w,int32_t h,int32_t stride,uint32_t rgba,uint8_t opa)
{
    vk_host_rect(ctx,VK_DRAW_A8,x,y,(vk_draw_request_t){
        .src=src,.stride=stride,.w=w,.h=h,.rgba=rgba,.opa=opa});
}

static inline void vk_host_bgra(void *ctx,int32_t x,int32_t y,const uint8_t *src,
                                int32_t w,int32_t h,int32_t stride,uint8_t opa)
{
    vk_host_rect(ctx,VK_DRAW_BGRA,x,y,(vk_draw_request_t){
        .src=src,.stride=stride,.w=w,.h=h,.opa=opa});
}

static inline void vk_host_rgb565(void *ctx,int32_t x,int32_t y,const uint8_t *src,
                                  int32_t w,int32_t h,int32_t stride,uint8_t opa)
{
    vk_host_rect(ctx,VK_DRAW_COPY,x,y,(vk_draw_request_t){
        .src=src,.stride=stride,.w=w,.h=h,.opa=opa});
}

static inline void vk_host_planes(void *ctx,int32_t x,int32_t y,const uint8_t *rgb,
                                  int32_t stride,const uint8_t *alpha,int32_t as,
                                  int32_t w,int32_t h,uint8_t opa)
{
    vk_host_rect(ctx,VK_DRAW_RGB565_A8,x,y,(vk_draw_request_t){
        .src=rgb,.stride=stride,.alpha=alpha,.alpha_stride=as,.w=w,.h=h,.opa=opa});
}

static inline void vk_host_coverage(void *ctx,int32_t x,int32_t y,const vk_coverage_t *p,
                                    uint32_t count,uint32_t rgba)
{
    vk_host_draw_t *t=ctx;
    vk_fb_target_t *f=&t->fb;
    if(t->failed || f->clip_empty || !count || !p) return;
    int64_t ox=(int64_t)x-t->ox, oy=(int64_t)y-t->oy;
    /* Each footprint is at most two pixels wide with an int16 offset. */
    if(ox+INT16_MAX+2<=f->clip_x || oy+INT16_MAX+2<=f->clip_y ||
       ox+INT16_MIN>=f->clip_x+f->clip_w || oy+INT16_MIN>=f->clip_y+f->clip_h) return;
    if(ox>INT32_MAX-INT16_MAX || oy>INT32_MAX-INT16_MAX) { t->failed=true; return; }
    vk_draw_request_t r={
        .dst=f->pixels+(size_t)f->clip_y*f->stride+f->clip_x,.dst_stride=f->stride,
        .w=f->clip_w,.h=f->clip_h,.ox=(int32_t)ox-f->clip_x,.oy=(int32_t)oy-f->clip_y,
        .points=p,.count=count,.rgba=rgba,.opa=255};
    if(!vk_host_try_draw(t,VK_DRAW_COVERAGE,&r))
        t->sw.ops->coverage(t->sw.self,(int32_t)ox,(int32_t)oy,p,count,rgba);
}

static inline void vk_host_clip(void *ctx,int32_t x,int32_t y,int32_t w,int32_t h)
{
    vk_host_draw_t *t=ctx;
    int32_t dx,dy,cw,ch;
    if(t->failed) return;
    if(vk_host_intersect(t,(int64_t)x-t->ox,(int64_t)y-t->oy,w,h,&dx,&dy,&cw,&ch))
        vk_draw_set_clip(&t->sw,dx,dy,cw,ch);
    else vk_draw_set_clip(&t->sw,0,0,0,0);
}

static inline void vk_host_reset_clip(void *ctx)
{
    vk_host_draw_t *t=ctx;
    if(!t->failed) vk_draw_clip_reset(&t->sw);
}

static inline vk_draw_scratch_t *vk_host_scratch(void *ctx)
{
    vk_host_draw_t *t=ctx;
    return t->failed ? NULL : t->scratch;
}

static inline vk_draw_target_t vk_host_draw_target(vk_host_draw_t *t)
{
    static const vk_draw_ops_t ops={
        .fill=vk_host_fill,.blit_a8=vk_host_a8,.blit_rgba=vk_host_bgra,
        .blit_rgb565=vk_host_rgb565,.blit_rgb565a8=vk_host_planes,
        .coverage=vk_host_coverage,.scratch=vk_host_scratch,
        .set_clip=vk_host_clip,.clip_reset=vk_host_reset_clip
    };
    return (vk_draw_target_t){.ops=t ? &ops : NULL,.self=t};
}
#endif
