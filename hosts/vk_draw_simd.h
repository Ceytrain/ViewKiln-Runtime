/* Optional eight-lane RGB565 fill provider. Compile only on targets exposing
 * native 128-bit integer vectors. A portable build can omit this file entirely. */
#ifndef VK_HOST_DRAW_SIMD_H
#define VK_HOST_DRAW_SIMD_H
#include "vk_draw_dispatch.h"

#if (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__SSE2__) || defined(__ARM_NEON) || defined(__wasm_simd128__))
#define VK_HOST_HAS_SIMD_FILL 1
#include <string.h>

static inline vk_draw_result_t vk_host_simd_fill(void *user, const vk_draw_request_t *r)
{
    (void)user;
    if(r->w % 8 || r->w < 8) return VK_DRAW_DECLINED;
    typedef uint16_t lanes_t __attribute__((vector_size(16)));
    const uint16_t red=(r->rgba>>27), green=(r->rgba>>18)&63, blue=(r->rgba>>11)&31;
    const uint16_t a=r->opa==255 ? 256 : r->opa, inv=256-a;
    const lanes_t zero={0};
    const lanes_t sr=zero+(uint16_t)(red*a);
    const lanes_t sg=zero+(uint16_t)(green*a);
    const lanes_t sb=zero+(uint16_t)(blue*a);
    for(int32_t y=0; y<r->h; ++y) {
        uint16_t *row=r->dst+(size_t)y*r->dst_stride;
        for(int32_t x=0; x<r->w; x+=8) {
            lanes_t d=zero;
            if(inv) memcpy(&d,row+x,sizeof(d));
            lanes_t rr=(((d>>11)*inv+sr)>>8);
            lanes_t gg=((((d>>5)&63)*inv+sg)>>8);
            lanes_t bb=(((d&31)*inv+sb)>>8);
            lanes_t out=(rr<<11)|(gg<<5)|bb;
            memcpy(row+x,&out,sizeof(out));
        }
    }
    return VK_DRAW_DONE;
}
#endif
#endif
