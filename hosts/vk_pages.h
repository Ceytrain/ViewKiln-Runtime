/* Two tightly packed RGB565 scanout pages. One UI owner, one outstanding
 * swap. Row-transfer completion (vk_graphics_schedule.h) is a different
 * contract: it returns a source block, not the previous display page. */
#ifndef VK_PAGES_H
#define VK_PAGES_H
#include <string.h>
#include "vk_graphics_schedule.h"
#include "viewkiln/workspace/vk_app.h"

typedef struct {
    void *user;
    uint16_t *front; /* initially scanned, disjoint from the writable page */
    bool (*submit)(void *, uint16_t *); /* false only if ownership was NOT taken */
    bool (*ready)(void *); /* optional nonblocking hint to stop prepainting */
    bool (*wait)(void *); /* true proves the swap AND release of the previous page */
    uint16_t *(*recover)(void *); /* optional reset, return the exclusive writable page */
} vk_host_flip_t;

typedef struct {
    const vk_host_flip_t *driver;
    uint16_t *front, *back;
    size_t width, height;
    vk_host_memory_t work;
    size_t saved; /* zero means repair the entire page */
    bool pending, lost, valid;
} vk_host_pages_t;

/* Local targets are packed to rect.w with origin (rect.x,rect.y).
 * Nonlocal targets address the entire display. Finish writes before return. */
typedef bool (*vk_host_paint_fn)(void *, uint16_t *, vk_gui_rect_t, bool);

static inline bool vk_host_pages_init(vk_host_pages_t *p, const vk_host_flip_t *d,
                                      uint16_t *back, size_t width, size_t height,
                                      vk_host_memory_t work)
{
    if(!p || !d || !back || !d->front || !d->submit || !d->wait ||
       !width || !height || width>UINT16_MAX || height>UINT16_MAX ||
       width>SIZE_MAX/2/height || ((uintptr_t)back & 1u) || ((uintptr_t)d->front & 1u) ||
       (work.bytes && (!work.base || ((uintptr_t)work.base & 3u)))) return false;
    vk_host_memory_t a={(uint8_t *)d->front,width*height*2u};
    vk_host_memory_t b={(uint8_t *)back,a.bytes};
    if(!vk_host_disjoint(a,b) || !vk_host_disjoint(a,work) || !vk_host_disjoint(b,work))
        return false;
    vk_host_pages_t state={d,d->front,back,width,height,work,0,false,false,false};
    *p=state;
    return true;
}

static inline vk_gui_rect_t vk_host_page_rect(const vk_host_pages_t *p, const vk_app_t *app,
                                             uint32_t i, bool full)
{
    vk_gui_rect_t r={0,0,(int32_t)p->width,(int32_t)p->height};
    if(full || !vk_app_repaint_get(app,i,&r)) return r;
    int64_t x1=(int64_t)r.x+r.w, y1=(int64_t)r.y+r.h;
    if(r.x<0) r.x=0;
    if(r.y<0) r.y=0;
    if(x1>(int32_t)p->width) x1=(int32_t)p->width;
    if(y1>(int32_t)p->height) y1=(int32_t)p->height;
    r.w=x1>r.x && y1>r.y ? (int32_t)x1-r.x : 0;
    r.h=r.w ? (int32_t)y1-r.y : 0;
    return r;
}

static inline void vk_host_page_copy(uint16_t *dst, size_t ds, const uint16_t *src,
                                     size_t ss, vk_gui_rect_t r)
{
    size_t n=(size_t)r.w*2u;
    if(ds==(size_t)r.w && ss==ds) {
        memcpy(dst,src,n*(size_t)r.h);
        return;
    }
    for(size_t i=0;i<(size_t)r.h;i++) memcpy(dst+i*ds,src+i*ss,n);
}

static inline size_t vk_host_page_offset(const vk_host_pages_t *p, vk_gui_rect_t r)
{
    return (size_t)r.y*p->width+(size_t)r.x;
}

/* A timeout leaves both pages quarantined. Only the driver can reestablish
 * ownership. Never infer success from elapsed time or one VSYNC. */
static inline bool vk_host_pages_drain(vk_host_pages_t *p)
{
    if(p->lost) {
        if(!p->driver->recover) return false;
        uint16_t *free_page=p->driver->recover(p->driver->user);
        if(free_page!=p->front && free_page!=p->back) return false;
        if(free_page==p->front) p->front=p->back;
        p->back=free_page;
        p->lost=false;
    }
    if(!p->pending) return true;
    p->pending=false;
    if(!p->driver->wait(p->driver->user)) {
        p->lost=true;
        p->saved=0;
        p->valid=false;
        return false;
    }
    uint16_t *old=p->front;
    p->front=p->back;
    p->back=old;
    if(!p->saved) memcpy(old,p->front,p->width*p->height*2u);
    for(size_t i=0;i<p->saved;i++) {
        vk_gui_rect_t r;
        memcpy(&r,p->work.base+i*sizeof(r),sizeof(r));
        size_t off=vk_host_page_offset(p,r);
        vk_host_page_copy(old+off,p->width,p->front+off,p->width,r);
    }
    p->saved=0;
    p->valid=true;
    return true;
}

/* Only called with an exclusive back page. Also usable for a full boot
 * splash after draining. Failed submission leaves the back page stale. */
static inline bool vk_host_pages_submit(vk_host_pages_t *p)
{
    if(p->pending || p->lost) return false;
    if(!p->driver->submit(p->driver->user,p->back)) {
        p->valid=false;
        p->saved=0;
        return false;
    }
    p->pending=true;
    return true;
}

/* Call once after step, even on idle steps. Do not advance application
 * state between staging and final paint. Drain before activation or reuse.
 * Work holds the last accepted damage followed by as many whole new
 * rectangles as fit. A zero budget is valid and needs no allocation. */
static inline bool vk_host_pages_present(vk_host_pages_t *p, vk_app_t *app, bool dirty,
                                         vk_host_paint_fn paint, void *user)
{
    if(!p || !p->driver || !app || !app->mounted || !paint ||
       vk_app_width(app)!=(int32_t)p->width || vk_app_height(app)!=(int32_t)p->height)
        return false;
    uint32_t count=vk_app_repaint_count(app);
    bool full=!p->valid || vk_app_repaint_is_full(app) || !count;
    uint32_t staged=0;
    size_t prefix=p->saved*sizeof(vk_gui_rect_t);
    size_t used=prefix;
    bool ok=true;
    if(dirty && p->pending && !full && p->driver->ready) {
        for(;staged<count;staged++) {
            vk_gui_rect_t r=vk_host_page_rect(p,app,staged,false);
            if(!r.w) continue;
            size_t bytes=((size_t)r.w*(size_t)r.h*2u+2u)&~(size_t)3u;
            if(bytes>p->work.bytes-used || p->driver->ready(p->driver->user)) break;
            uint16_t *tmp=(uint16_t *)(p->work.base+used);
            vk_host_page_copy(tmp,(size_t)r.w,p->back+vk_host_page_offset(p,r),p->width,r);
            if(!paint(user,tmp,r,true)) { ok=false; break; }
            used+=bytes;
        }
    }
    if(!vk_host_pages_drain(p) || !ok) {
        vk_gui_repaint_all(&app->gui);
        return false;
    }
    if(!dirty && p->valid) return true;
    if(full) count=1;
    size_t visible=0;
    used=prefix;
    for(uint32_t i=0;i<count;i++) {
        vk_gui_rect_t r=vk_host_page_rect(p,app,i,full);
        if(!r.w) continue;
        if(i<staged) {
            vk_host_page_copy(p->back+vk_host_page_offset(p,r),p->width,
                              (uint16_t *)(p->work.base+used),(size_t)r.w,r);
            used+=((size_t)r.w*(size_t)r.h*2u+2u)&~(size_t)3u;
        } else if(!paint(user,p->back,r,false)) {
            p->valid=false;
            vk_gui_repaint_all(&app->gui);
            return false;
        }
        visible++;
    }
    if(visible) {
        if(!full && visible<=p->work.bytes/sizeof(vk_gui_rect_t)) {
            for(uint32_t i=0;i<count;i++) {
                vk_gui_rect_t r=vk_host_page_rect(p,app,i,false);
                if(r.w) memcpy(p->work.base+p->saved++*sizeof(r),&r,sizeof(r));
            }
        }
        if(!vk_host_pages_submit(p)) {
            vk_gui_repaint_all(&app->gui);
            return false;
        }
    }
    vk_app_repaint_clear(app);
    return true;
}
#endif
