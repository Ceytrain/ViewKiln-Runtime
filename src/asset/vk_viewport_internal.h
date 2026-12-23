#ifndef VK_VIEWPORT_INTERNAL_H
#define VK_VIEWPORT_INTERNAL_H
#include <string.h>
#include "vk_blob_internal.h"

static bool vk_layout_vertical(const vk_gui_viewport_rule_t *r)
{
    return ((r->slot & 1u)!=0) != ((r->end & VK_GUI_VIEWPORT_SWAP)!=0);
}

static int32_t vk_layout_field(const vk_gui_layout_box_t *nodes,uint16_t slot)
{
    const vk_gui_layout_box_t *n=nodes+slot/4;
    switch(slot%4) {
    case 0:return n->x;
    case 1:return n->y;
    case 2:return (int32_t)n->w;
    default:return (int32_t)n->h;
    }
}

static bool vk_layout_valid(const vk_gui_blob_header_t *h)
{
    if(!h->flags) return true;
#if defined(VK_FIXED_WORKSPACE) && VK_FIXED_WORKSPACE && !UI_HOST_VIEWPORT
    return false;
#endif
    uint32_t limit = h->reserved ? h->reserved : h->total_size;
    if((h->flags & 3u) || h->flags < h->header_size ||
       (uint64_t)h->flags + sizeof(vk_gui_viewport_header_t) > limit ||
       4ull*h->node_count + 2ull*h->glyph_run_count > 65536u) return false;
    const uint8_t *blob = (const uint8_t *)h;
    const vk_gui_viewport_header_t *p = (const vk_gui_viewport_header_t *)(blob+h->flags);
    if(!p->min_w || !p->min_h || p->max_w > INT16_MAX || p->max_h > INT16_MAX ||
       !h->screen_w || !h->screen_h || !vk_gui_supports_viewport(h,h->screen_w,h->screen_h)) return false;
    const vk_gui_hit_t *hits = (const vk_gui_hit_t *)vk_gui_blob_section(h,VK_GUI_SEC_HITS);
    const vk_gui_node_t *nodes = (const vk_gui_node_t *)vk_gui_blob_section(h,VK_GUI_SEC_NODES);
    for(uint32_t i=0;i<h->node_count;i++) {
        const vk_gui_node_t *n=nodes+i;
        if(n->x<INT16_MIN || n->x>INT16_MAX || n->y<INT16_MIN || n->y>INT16_MAX ||
           n->w>INT16_MAX || n->h>INT16_MAX ||
           (uint64_t)n->glyph_run+n->glyph_count>h->glyph_run_count) return false;
    }
    for(uint32_t i=0;i<h->hit_count;i++) {
        if(hits[i].node>=h->node_count) return false;
        const vk_gui_node_t *n = nodes+hits[i].node;
        if(hits[i].x!=n->x || hits[i].y!=n->y || hits[i].w!=n->w || hits[i].h!=n->h) return false;
    }
    uint32_t pos = h->flags + sizeof(*p), first = p->min_w;
    while(first<=p->max_w) {
        if(limit-pos < sizeof(vk_gui_viewport_band_t)) return false;
        const vk_gui_viewport_band_t *band = (const vk_gui_viewport_band_t *)(blob+pos);
        pos += sizeof(*band);
        if(band->end_width<first || band->end_width>p->max_w ||
           band->count > (limit-pos)/sizeof(vk_gui_viewport_rule_t)) return false;
        const vk_gui_viewport_rule_t *r = (const vk_gui_viewport_rule_t *)(blob+pos);
        uint32_t low=0;
        for(uint32_t i=0;i<band->count;i++,r++) {
            if(r->slot >= 4*h->node_count + 2*h->glyph_run_count ||
               (i && r[-1].slot>r->slot)) return false;
            bool fresh=!i || r[-1].slot!=r->slot;
            bool final=i+1==band->count || r[1].slot!=r->slot;
            if(!r->divisor) {
                /* Both inputs have already been finalized. No loops or
                 * forward references. The result is a nonnegative extent. */
                if(!fresh || !final || r->phase!=VK_GUI_VIEWPORT_DIFFERENCE ||
                   r->slot>=4*h->node_count || !(r->slot&2) ||
                   (uint16_t)r->base>=r->slot || (uint16_t)r->step>=r->slot ||
                   r->end!=band->end_width) return false;
                continue;
            }
            bool y=vk_layout_vertical(r);
            if(r->phase>=r->divisor || (!fresh && y!=vk_layout_vertical(r-1))) return false;
            if(fresh) low=y ? p->min_h : first;
            uint32_t high=y ? p->max_h : band->end_width;
            uint32_t end=r->end & ~VK_GUI_VIEWPORT_SWAP;
            if(low>end || end>high || (final && end!=high)) return false;
            int32_t last=vk_layout_value(r,(int32_t)(end-low));
            if(last<INT16_MIN || last>INT16_MAX ||
               (r->slot<4*h->node_count && (r->slot&2) && (r->base<0 || last<0))) return false;
            low=end+1u;
        }
        pos += band->count*sizeof(*r);
        first = band->end_width+1u;
    }
    if((limit-pos)%sizeof(vk_gui_viewport_choice_t)) return false;
    uint32_t low=p->min_w, previous=VK_GUI_NONE32;
    for(;pos<limit;pos+=sizeof(vk_gui_viewport_choice_t)) {
        const vk_gui_viewport_choice_t *c=(const vk_gui_viewport_choice_t *)(blob+pos);
        if(previous!=VK_GUI_NONE32 && previous!=c->node) {
            if(c->node<previous || low!=p->max_w+1u) return false;
            low=p->min_w;
        }
        if(c->node>=h->node_count || c->end_width<low || c->end_width>p->max_w ||
           (uint32_t)c->first+c->count>h->glyph_run_count) return false;
        previous=c->node;
        low=c->end_width+1u;
    }
    return previous==VK_GUI_NONE32 || low==p->max_w+1u;
}

/* Immutable assets, identity and behavior are shared. Change only geometry
 * in this session's workspace before any mount listener sees the scene. */
static void vk_layout_mount(vk_gui_ctx_t *ctx)
{
#if defined(VK_FIXED_WORKSPACE) && VK_FIXED_WORKSPACE && !UI_HOST_VIEWPORT
    (void)ctx;
#else
    const vk_gui_blob_header_t *h=ctx->h;
    const vk_gui_layout_t *layout=&ctx->storage.layout;
    if(!h->flags || !layout->width) return;
    vk_gui_layout_box_t *nodes=layout->memory;
    for(uint32_t i=0;i<h->node_count;i++) {
        const vk_gui_node_t *n=ctx->nodes+i;
        nodes[i]=(vk_gui_layout_box_t){(int16_t)n->x,(int16_t)n->y,(int16_t)n->w,(int16_t)n->h,
            (uint16_t)n->glyph_run,(uint16_t)n->glyph_count};
    }
    vk_gui_glyph_run_t *runs=NULL;
    const vk_gui_viewport_header_t *p=(const vk_gui_viewport_header_t *)((const uint8_t *)h+h->flags);
    const vk_gui_viewport_band_t *band=(const vk_gui_viewport_band_t *)(p+1);
    uint32_t first=p->min_w;
    while(layout->width>band->end_width) {
        first=band->end_width+1u;
        band=(const vk_gui_viewport_band_t *)((const vk_gui_viewport_rule_t *)(band+1)+band->count);
    }
    const vk_gui_viewport_rule_t *r=(const vk_gui_viewport_rule_t *)(band+1);
    uint32_t low=0;
    for(uint32_t i=0;i<band->count;i++,r++) {
        bool y=vk_layout_vertical(r);
        if(!i || r[-1].slot!=r->slot) low=y ? p->min_h : first;
        uint32_t input=y ? layout->height : layout->width;
        uint32_t end=r->end & ~VK_GUI_VIEWPORT_SWAP;
        if(!r->divisor || (low<=input && input<=end)) {
            int32_t v;
            if(r->divisor) v=vk_layout_value(r,(int32_t)(input-low));
            else {
                v=vk_layout_field(nodes,(uint16_t)r->base)-vk_layout_field(nodes,(uint16_t)r->step);
                v=v<0 ? 0 : v>INT16_MAX ? INT16_MAX : v;
            }
            if(r->slot<4*h->node_count) {
                vk_gui_layout_box_t *n=nodes+r->slot/4;
                switch(r->slot%4) {
                case 0:n->x=(int16_t)v;break;
                case 1:n->y=(int16_t)v;break;
                case 2:n->w=(int16_t)v;break;
                case 3:n->h=(int16_t)v;break;
                }
            } else {
                if(!runs) {
                    runs=(vk_gui_glyph_run_t *)(nodes+h->node_count);
                    memcpy(runs,ctx->runs,h->glyph_run_count*sizeof(*runs));
                }
                vk_gui_glyph_run_t *g=runs+(r->slot-4*h->node_count)/2;
                if(r->slot&1u) g->y=(int16_t)v;
                else g->x=(int16_t)v;
            }
        }
        low=end+1u;
    }
    if(runs) ctx->runs=runs;
    while(band->end_width<p->max_w) {
        band=(const vk_gui_viewport_band_t *)r;
        r=(const vk_gui_viewport_rule_t *)(band+1)+band->count;
    }
    const uint8_t *limit=(const uint8_t *)h+(h->reserved ? h->reserved : h->total_size);
    uint32_t selected=VK_GUI_NONE32;
    for(const vk_gui_viewport_choice_t *c=(const vk_gui_viewport_choice_t *)r;
        (const uint8_t *)c<limit;c++) {
        if(c->node!=selected && layout->width<=c->end_width) {
            selected=c->node;
            nodes[selected].first=c->first;
            nodes[selected].count=c->count;
        }
    }
#endif
}
#endif
