#include <stddef.h>
#include "vk_blob_internal.h"
#include "vk_geom3d_internal.h"
#include "vk_viewport_internal.h"

/*--------------------- CRC32 ---------------------*/

static const uint32_t vk_gui_crc32_table[256] = {
    0x00000000u, 0x77073096u, 0xEE0E612Cu, 0x990951BAu,
    0x076DC419u, 0x706AF48Fu, 0xE963A535u, 0x9E6495A3u,
    0x0EDB8832u, 0x79DCB8A4u, 0xE0D5E91Eu, 0x97D2D988u,
    0x09B64C2Bu, 0x7EB17CBDu, 0xE7B82D07u, 0x90BF1D91u,
    0x1DB71064u, 0x6AB020F2u, 0xF3B97148u, 0x84BE41DEu,
    0x1ADAD47Du, 0x6DDDE4EBu, 0xF4D4B551u, 0x83D385C7u,
    0x136C9856u, 0x646BA8C0u, 0xFD62F97Au, 0x8A65C9ECu,
    0x14015C4Fu, 0x63066CD9u, 0xFA0F3D63u, 0x8D080DF5u,
    0x3B6E20C8u, 0x4C69105Eu, 0xD56041E4u, 0xA2677172u,
    0x3C03E4D1u, 0x4B04D447u, 0xD20D85FDu, 0xA50AB56Bu,
    0x35B5A8FAu, 0x42B2986Cu, 0xDBBBC9D6u, 0xACBCF940u,
    0x32D86CE3u, 0x45DF5C75u, 0xDCD60DCFu, 0xABD13D59u,
    0x26D930ACu, 0x51DE003Au, 0xC8D75180u, 0xBFD06116u,
    0x21B4F4B5u, 0x56B3C423u, 0xCFBA9599u, 0xB8BDA50Fu,
    0x2802B89Eu, 0x5F058808u, 0xC60CD9B2u, 0xB10BE924u,
    0x2F6F7C87u, 0x58684C11u, 0xC1611DABu, 0xB6662D3Du,
    0x76DC4190u, 0x01DB7106u, 0x98D220BCu, 0xEFD5102Au,
    0x71B18589u, 0x06B6B51Fu, 0x9FBFE4A5u, 0xE8B8D433u,
    0x7807C9A2u, 0x0F00F934u, 0x9609A88Eu, 0xE10E9818u,
    0x7F6A0DBBu, 0x086D3D2Du, 0x91646C97u, 0xE6635C01u,
    0x6B6B51F4u, 0x1C6C6162u, 0x856530D8u, 0xF262004Eu,
    0x6C0695EDu, 0x1B01A57Bu, 0x8208F4C1u, 0xF50FC457u,
    0x65B0D9C6u, 0x12B7E950u, 0x8BBEB8EAu, 0xFCB9887Cu,
    0x62DD1DDFu, 0x15DA2D49u, 0x8CD37CF3u, 0xFBD44C65u,
    0x4DB26158u, 0x3AB551CEu, 0xA3BC0074u, 0xD4BB30E2u,
    0x4ADFA541u, 0x3DD895D7u, 0xA4D1C46Du, 0xD3D6F4FBu,
    0x4369E96Au, 0x346ED9FCu, 0xAD678846u, 0xDA60B8D0u,
    0x44042D73u, 0x33031DE5u, 0xAA0A4C5Fu, 0xDD0D7CC9u,
    0x5005713Cu, 0x270241AAu, 0xBE0B1010u, 0xC90C2086u,
    0x5768B525u, 0x206F85B3u, 0xB966D409u, 0xCE61E49Fu,
    0x5EDEF90Eu, 0x29D9C998u, 0xB0D09822u, 0xC7D7A8B4u,
    0x59B33D17u, 0x2EB40D81u, 0xB7BD5C3Bu, 0xC0BA6CADu,
    0xEDB88320u, 0x9ABFB3B6u, 0x03B6E20Cu, 0x74B1D29Au,
    0xEAD54739u, 0x9DD277AFu, 0x04DB2615u, 0x73DC1683u,
    0xE3630B12u, 0x94643B84u, 0x0D6D6A3Eu, 0x7A6A5AA8u,
    0xE40ECF0Bu, 0x9309FF9Du, 0x0A00AE27u, 0x7D079EB1u,
    0xF00F9344u, 0x8708A3D2u, 0x1E01F268u, 0x6906C2FEu,
    0xF762575Du, 0x806567CBu, 0x196C3671u, 0x6E6B06E7u,
    0xFED41B76u, 0x89D32BE0u, 0x10DA7A5Au, 0x67DD4ACCu,
    0xF9B9DF6Fu, 0x8EBEEFF9u, 0x17B7BE43u, 0x60B08ED5u,
    0xD6D6A3E8u, 0xA1D1937Eu, 0x38D8C2C4u, 0x4FDFF252u,
    0xD1BB67F1u, 0xA6BC5767u, 0x3FB506DDu, 0x48B2364Bu,
    0xD80D2BDAu, 0xAF0A1B4Cu, 0x36034AF6u, 0x41047A60u,
    0xDF60EFC3u, 0xA867DF55u, 0x316E8EEFu, 0x4669BE79u,
    0xCB61B38Cu, 0xBC66831Au, 0x256FD2A0u, 0x5268E236u,
    0xCC0C7795u, 0xBB0B4703u, 0x220216B9u, 0x5505262Fu,
    0xC5BA3BBEu, 0xB2BD0B28u, 0x2BB45A92u, 0x5CB36A04u,
    0xC2D7FFA7u, 0xB5D0CF31u, 0x2CD99E8Bu, 0x5BDEAE1Du,
    0x9B64C2B0u, 0xEC63F226u, 0x756AA39Cu, 0x026D930Au,
    0x9C0906A9u, 0xEB0E363Fu, 0x72076785u, 0x05005713u,
    0x95BF4A82u, 0xE2B87A14u, 0x7BB12BAEu, 0x0CB61B38u,
    0x92D28E9Bu, 0xE5D5BE0Du, 0x7CDCEFB7u, 0x0BDBDF21u,
    0x86D3D2D4u, 0xF1D4E242u, 0x68DDB3F8u, 0x1FDA836Eu,
    0x81BE16CDu, 0xF6B9265Bu, 0x6FB077E1u, 0x18B74777u,
    0x88085AE6u, 0xFF0F6A70u, 0x66063BCAu, 0x11010B5Cu,
    0x8F659EFFu, 0xF862AE69u, 0x616BFFD3u, 0x166CCF45u,
    0xA00AE278u, 0xD70DD2EEu, 0x4E048354u, 0x3903B3C2u,
    0xA7672661u, 0xD06016F7u, 0x4969474Du, 0x3E6E77DBu,
    0xAED16A4Au, 0xD9D65ADCu, 0x40DF0B66u, 0x37D83BF0u,
    0xA9BCAE53u, 0xDEBB9EC5u, 0x47B2CF7Fu, 0x30B5FFE9u,
    0xBDBDF21Cu, 0xCABAC28Au, 0x53B39330u, 0x24B4A3A6u,
    0xBAD03605u, 0xCDD70693u, 0x54DE5729u, 0x23D967BFu,
    0xB3667A2Eu, 0xC4614AB8u, 0x5D681B02u, 0x2A6F2B94u,
    0xB40BBE37u, 0xC30C8EA1u, 0x5A05DF1Bu, 0x2D02EF8Du,
};

uint32_t vk_gui_crc32_update(uint32_t crc, const uint8_t *data, uint32_t size)
{
    if(data == NULL || size == 0) return crc;
    while(size--) crc = vk_gui_crc32_table[(crc ^ *data++) & 0xFFu] ^ (crc >> 8);
    return crc;
}

uint32_t vk_gui_crc32(const uint8_t *data, uint32_t size)
{
    return vk_gui_crc32_update(0xFFFFFFFFu, data, size) ^ 0xFFFFFFFFu;
}

static uint32_t vk_gui_crc32_blob(const uint8_t *data, uint32_t len, uint32_t zero_at)
{
    static const uint8_t zeros[4] = {0, 0, 0, 0};
    uint32_t crc = 0xFFFFFFFFu;
    crc = vk_gui_crc32_update(crc, data, zero_at);
    crc = vk_gui_crc32_update(crc, zeros, 4);
    crc = vk_gui_crc32_update(crc, data + zero_at + 4, len - zero_at - 4);
    return crc ^ 0xFFFFFFFFu;
}

const uint8_t *vk_gui_blob_section(const vk_gui_blob_header_t *header, uint32_t idx)
{
    return (const uint8_t *)header + header->sec[idx].off;
}

static uint32_t vk_gui_glyph_count_of(const vk_gui_blob_header_t *h, const vk_gui_asset_t *assets)
{
    uint32_t count = 0;
    for(uint32_t i = 0; i < h->asset_count; i++) {
        if(assets[i].type == VK_GUI_ASSET_FONT) {
            uint64_t end = (uint64_t)assets[i].aux_off + assets[i].aux_size;
            if(end > count) count = (uint32_t)end;
        }
    }
    return count;
}

static vk_gui_err_t vk_gui_check_section_layout(const vk_gui_blob_header_t *h)
{
    if(h->reserved) {
        if((h->reserved&3u) || h->reserved<h->header_size ||
           (uint64_t)h->reserved+sizeof(vk_gui_text_plan_t)>h->total_size) return VK_GUI_E_SECTION;
        const vk_gui_text_plan_t *plan=vk_gui_text_plan(h);
        if(plan->slots>h->node_count ||
           (uint64_t)h->reserved+sizeof(*plan)+(uint64_t)plan->slots*sizeof(vk_gui_text_span_t)!=h->total_size)
            return VK_GUI_E_SECTION;
        const vk_gui_text_span_t *s=(const vk_gui_text_span_t *)(plan+1);
        uint32_t end=0;
        for(uint32_t i=0;i<plan->slots;i++) {
            if((i && s[i].slot<=s[i-1].slot) || s[i].start!=end ||
               s[i].capacity>plan->glyphs-end) return VK_GUI_E_SECTION;
            end+=s[i].capacity;
        }
        if(end!=plan->glyphs) return VK_GUI_E_SECTION;
    }
    for(int i = 0; i < VK_GUI_SECTION_COUNT; i++) {
        uint32_t off = h->sec[i].off, sz = h->sec[i].size;
        if(off < h->header_size) return VK_GUI_E_SECTION;
        if((off & 3u) != 0 || (sz & 3u) != 0) return VK_GUI_E_SECTION;
        if((uint64_t)off + sz > (h->flags ? h->flags : (h->reserved ? h->reserved : h->total_size))) return VK_GUI_E_SECTION;
    }
    for(int i = 0; i < VK_GUI_SECTION_COUNT; i++) {
        for(int j = i + 1; j < VK_GUI_SECTION_COUNT; j++) {
            uint32_t a0 = h->sec[i].off, a1 = a0 + h->sec[i].size;
            uint32_t b0 = h->sec[j].off, b1 = b0 + h->sec[j].size;
            if(a0 < a1 && b0 < b1 && a0 < b1 && b0 < a1) return VK_GUI_E_SECTION;
        }
    }
    return VK_GUI_OK;
}

static bool vk_gui_check_record_section(const vk_gui_blob_header_t *h, uint32_t idx,
                                        uint32_t record_size, uint32_t count)
{
    uint32_t sec_size = h->sec[idx].size;
    uint64_t used = (uint64_t)count * record_size;
    if(used > sec_size) return false;

    uint32_t pad = sec_size - (uint32_t)used;
    if(pad > 3) return false;

    const uint8_t *sec = vk_gui_blob_section(h, idx);
    for(uint32_t i = 0; i < pad; i++)
        if(sec[sec_size - 1 - i] != 0) return false;
    return true;
}

static vk_gui_err_t vk_gui_check_tree_bounds(const vk_gui_blob_header_t *h, const vk_gui_node_t *nodes)
{
    for(uint32_t i = 0; i < h->node_count; i++)
        if(nodes[i].subtree == 0 || (uint64_t)i + nodes[i].subtree > h->node_count)
            return VK_GUI_E_SECTION;
    return VK_GUI_OK;
}

static vk_gui_err_t vk_gui_check_strings(const vk_gui_blob_header_t *h)
{
    const uint8_t *sec = vk_gui_blob_section(h, VK_GUI_SEC_STRINGS);
    uint32_t ssz = h->sec[VK_GUI_SEC_STRINGS].size;
    if(ssz < h->string_size) return VK_GUI_E_SECTION;

    uint32_t rem = ssz - h->string_size;
    uint32_t n = rem / sizeof(vk_gui_str_t);
    uint32_t pad = rem - n * (uint32_t)sizeof(vk_gui_str_t);
    if(pad > 3) return VK_GUI_E_SECTION;
    for(uint32_t i = 0; i < pad; i++)
        if(sec[ssz - 1 - i] != 0) return VK_GUI_E_SECTION;

    const vk_gui_str_t *strs = (const vk_gui_str_t *)sec;
    for(uint32_t i = 0; i < n; i++)
        if((uint64_t)strs[i].off + strs[i].len > h->string_size) return VK_GUI_E_SECTION;
    return VK_GUI_OK;
}

static bool vk_geom_valid(const uint8_t *sec, const vk_gui_asset_t *a)
{
    vk_geom_view_t v;
    if(a->flags || a->w || a->h || a->stride || a->aux_off || a->aux_size ||
       !vk_geom_view(sec + a->data_off, a->data_size, &v)) return false;
    if(v.grid) {
        enum { S = VK_GUI_GEOM3D_TILE_SIDE };
        const vk_gui_pass_grid_t *g = v.grid;
        for(uint32_t i = 0; i < g->filters; ++i)
            if(v.grids[i] > 4096) return false;
        uint32_t plane = (uint32_t)g->width * g->height / (S*S);
        uint32_t count = plane * g->views * v.header->phase_count * 2u;
        for(uint32_t i = 0; i < count; ++i) {
            if(v.pages[i] >= g->tiles) return false;
            const uint8_t *tile = v.tiles + v.pages[i] * S*S;
            uint32_t limit = (i / plane) & 1u ? g->filters + 1u : v.header->palette_count;
            for(unsigned j = 0; j < S*S; ++j) if(tile[j] >= limit) return false;
        }
        return true;
    }
    if(v.phase_offsets) {
        uint32_t total = v.phase_offsets[v.header->phase_count];
        for(uint32_t i = 0; i < v.header->phase_count; ++i) {
            uint32_t first = v.phase_offsets[i], end = v.phase_offsets[i+1];
            if(first > end || end > total) return false;
            for(uint32_t j = first; j < end; ++j) {
                const vk_gui_color_span_t *s = v.colors + j;
                if(!s->count || s->x + s->count > 4096 || s->y >= 4096 ||
                   s->color_index >= v.header->palette_count) return false;
                if(j > first && (s->y < s[-1].y ||
                   (s->y == s[-1].y && s->x < s[-1].x + s[-1].count))) return false;
            }
        }
        return true;
    }
    if(v.surface) {
        uint32_t total = 0;
        for(uint32_t i = 0; i < v.surface->span_count; ++i) {
            const vk_gui_uv_span_t *span = v.spans + i;
            if(!span->count || span->x + span->count > 4096 || span->y >= 4096) return false;
            if(i && (span->y < span[-1].y ||
               (span->y == span[-1].y && span->x < span[-1].x + span[-1].count))) return false;
            total += span->count;
        }
        if(total != v.surface->sample_count) return false;
        for(uint32_t i = 0; i < total; ++i)
            if(v.samples[i].v >= v.surface->height) return false;
        return true;
    }
    const uint32_t count = v.header->vertex_count;
    uint32_t run_budget = count;
    for(uint32_t i = 0; i < v.header->primitive_count; ++i) {
        const vk_gui_geom3d_primitive_t *p = &v.primitives[i];
        if(p->a >= count || p->color_index >= v.header->palette_count ||
           p->kind > VK_GUI_GEOM3D_POINT_RUN) return false;
        if(p->kind == VK_GUI_GEOM3D_POINT_RUN) {
            if(p->b < 2 || p->b > count - p->a || p->b > run_budget ||
               p->c || !p->size || p->highlight || p->shadow) return false;
            run_budget -= p->b;
            continue;
        }
        bool tri = p->kind == VK_GUI_GEOM3D_TRIANGLE;
        bool edge = tri || p->kind == VK_GUI_GEOM3D_LINE;
        if((edge ? p->b >= count : p->b != 0) || (tri ? p->c >= count : p->c != 0) ||
           (tri ? p->size != 0 : p->size == 0) ||
           (p->kind != VK_GUI_GEOM3D_SPHERE && (p->highlight || p->shadow))) return false;
    }
    uint32_t samples = (uint32_t)v.header->phase_count * v.header->anchor_count;
    for(uint32_t i = 0; i < samples; ++i)
        if(v.poses[i].blur > VK_GUI_GEOM3D_MAX_BLUR) return false;
    uint32_t previous = 0;
    for(uint32_t i = 0; i < v.header->anchor_count; ++i) {
        const vk_gui_anchor_3d_t *anchor = &v.anchors[i];
        if(anchor->node_delta <= previous || !anchor->flags ||
           (anchor->flags & ~(VK_GUI_ANCHOR_3D_OFFSET_X | VK_GUI_ANCHOR_3D_OFFSET_Y |
                              VK_GUI_ANCHOR_3D_OPACITY))) return false;
        previous = anchor->node_delta;
    }
    return true;
}

static vk_gui_err_t vk_gui_check_assets(const vk_gui_blob_header_t *h)
{
    const uint8_t *sec = vk_gui_blob_section(h, VK_GUI_SEC_ASSETS);
    uint32_t ssz = h->sec[VK_GUI_SEC_ASSETS].size;
    uint64_t table = (uint64_t)h->asset_count * sizeof(vk_gui_asset_t);
    if(table > ssz) return VK_GUI_E_SECTION;

    const vk_gui_asset_t *assets = (const vk_gui_asset_t *)sec;
    for(uint32_t i = 0; i < h->asset_count; i++) {
        const vk_gui_asset_t *a = &assets[i];
        if((a->flags & VK_GUI_ASSET_FLAG_EXTERNAL) != 0u) {
            if(a->data_off == 0u || a->data_size == 0u || a->type == VK_GUI_ASSET_FONT)
                return VK_GUI_E_SECTION;
        } else {
            if(a->data_off < table || (uint64_t)a->data_off + a->data_size > ssz)
                return VK_GUI_E_SECTION;
        }
        if(a->type == VK_GUI_ASSET_GEOM3D && !vk_geom_valid(sec, a))
            return VK_GUI_E_SECTION;
        if(a->type == VK_GUI_ASSET_FONT && (uint64_t)a->aux_off + a->aux_size > UINT16_MAX + 1u)
            return VK_GUI_E_SECTION;
    }
    return VK_GUI_OK;
}

vk_gui_err_t vk_gui_blob_validate(const uint8_t *blob, uint32_t size)
{
    if(blob == NULL || size < VK_GUI_HEADER_SIZE || ((uintptr_t)blob & 3u) != 0)
        return VK_GUI_E_FORMAT;

    const vk_gui_blob_header_t *h = (const vk_gui_blob_header_t *)blob;
    if(h->magic != VK_GUI_MAGIC) return VK_GUI_E_MAGIC;
    if((h->version >> 16) != VK_GUI_MAJOR && h->version != VK_GUI_REFLOW_ALIGNED_VERSION)
        return VK_GUI_E_VERSION;
    if(h->header_size != VK_GUI_HEADER_SIZE) return VK_GUI_E_FORMAT;
    if(h->total_size < VK_GUI_HEADER_SIZE) return VK_GUI_E_FORMAT;
    if(h->total_size > size) return VK_GUI_E_TRUNCATED;
    if(h->flags > h->total_size) return VK_GUI_E_SECTION;
    if(h->node_count > VK_GUI_MAX_NODES) return VK_GUI_E_TOOMANY;

    vk_gui_err_t e = vk_gui_check_section_layout(h);
    if(e != VK_GUI_OK) return e;
    e = vk_gui_check_strings(h);
    if(e != VK_GUI_OK) return e;
    e = vk_gui_check_assets(h);
    if(e != VK_GUI_OK) return e;

    const vk_gui_asset_t *assets = (const vk_gui_asset_t *)vk_gui_blob_section(h, VK_GUI_SEC_ASSETS);
    uint32_t gcount = vk_gui_glyph_count_of(h, assets);
    if((uint64_t)gcount * sizeof(vk_gui_glyph_t) > h->sec[VK_GUI_SEC_GLYPHS].size)
        return VK_GUI_E_SECTION;

    if(!vk_gui_check_record_section(h, VK_GUI_SEC_RUNS,
                                    sizeof(vk_gui_glyph_run_t), h->glyph_run_count) ||
       !vk_gui_check_record_section(h, VK_GUI_SEC_NODES,
                                    sizeof(vk_gui_node_t), h->node_count) ||
       !vk_gui_check_record_section(h, VK_GUI_SEC_VISUALS,
                                    sizeof(vk_gui_visual_t), h->visual_count) ||
       !vk_gui_check_record_section(h, VK_GUI_SEC_HITS,
                                    sizeof(vk_gui_hit_t), h->hit_count))
        return VK_GUI_E_SECTION;

    if(!vk_layout_valid(h)) return VK_GUI_E_SECTION;

    e = vk_gui_check_tree_bounds(h, (const vk_gui_node_t *)vk_gui_blob_section(h, VK_GUI_SEC_NODES));
    if(e != VK_GUI_OK) return e;

    if(vk_gui_crc32_blob(blob, h->total_size, 16) != h->crc32) return VK_GUI_E_CRC;
    return VK_GUI_OK;
}

void vk_gui_blob_mount(vk_gui_ctx_t *ctx, const uint8_t *blob)
{
    const vk_gui_blob_header_t *h = (const vk_gui_blob_header_t *)blob;
    ctx->h      = h;
    ctx->assets = (const vk_gui_asset_t *)vk_gui_blob_section(ctx->h, VK_GUI_SEC_ASSETS);
    ctx->glyphs = (const vk_gui_glyph_t *)vk_gui_blob_section(ctx->h, VK_GUI_SEC_GLYPHS);
    ctx->runs   = (const vk_gui_glyph_run_t *)vk_gui_blob_section(ctx->h, VK_GUI_SEC_RUNS);
    ctx->nodes  = (const vk_gui_node_t *)vk_gui_blob_section(ctx->h, VK_GUI_SEC_NODES);
    ctx->visuals= (const vk_gui_visual_t *)vk_gui_blob_section(ctx->h, VK_GUI_SEC_VISUALS);
    ctx->hits   = (const vk_gui_hit_t *)vk_gui_blob_section(ctx->h, VK_GUI_SEC_HITS);
    ctx->glyph_count = vk_gui_glyph_count_of(h, ctx->assets);
    vk_layout_mount(ctx);
}

#define VK_GUI_AUDIT_FAIL(cond) do { if(cond) return VK_GUI_E_REFERENCE; } while(0)

static vk_gui_err_t vk_gui_audit_tree(const vk_gui_blob_header_t *h, const vk_gui_node_t *nodes)
{
    uint32_t n = h->node_count;
    for(uint32_t i = 0; i < n; i++)
        VK_GUI_AUDIT_FAIL(nodes[i].subtree == 0 || (uint64_t)i + nodes[i].subtree > n);

    for(uint32_t i = 0; i < n; i++) {
        uint32_t j = i + 1;
        while(j < i + nodes[i].subtree) {
            VK_GUI_AUDIT_FAIL(nodes[j].subtree == 0);
            uint64_t jend = (uint64_t)j + nodes[j].subtree;
            VK_GUI_AUDIT_FAIL(jend > (uint64_t)i + nodes[i].subtree);
            j = (uint32_t)jend;
        }
        VK_GUI_AUDIT_FAIL(j != i + nodes[i].subtree);
    }
    return VK_GUI_OK;
}

static vk_gui_err_t vk_gui_audit_glyphs(const vk_gui_blob_header_t *h, const vk_gui_asset_t *assets,
                                 const vk_gui_glyph_t *glyphs, uint32_t glyph_count)
{
    uint32_t ssz = h->sec[VK_GUI_SEC_GLYPHS].size;
    uint64_t table = (uint64_t)glyph_count * sizeof(vk_gui_glyph_t);
    VK_GUI_AUDIT_FAIL(table > ssz);

    for(uint32_t i = 0; i < glyph_count; i++) {
        const vk_gui_glyph_t *g = &glyphs[i];
        uint64_t bytes = (uint64_t)g->w * g->h;
        VK_GUI_AUDIT_FAIL(g->bitmap_off < table || g->bitmap_off + bytes > ssz);
    }

    for(uint32_t i = 0; i < h->asset_count; i++) {
        if(assets[i].type != VK_GUI_ASSET_FONT) continue;
        uint64_t a0 = assets[i].aux_off, a1 = a0 + assets[i].aux_size;
        VK_GUI_AUDIT_FAIL(a1 > glyph_count);
        for(uint32_t g = (uint32_t)a0 + 1; g < (uint32_t)a1; g++)
            VK_GUI_AUDIT_FAIL(glyphs[g - 1].codepoint >= glyphs[g].codepoint);
        for(uint32_t j = i + 1; j < h->asset_count; j++) {
            if(assets[j].type != VK_GUI_ASSET_FONT) continue;
            uint64_t b0 = assets[j].aux_off, b1 = b0 + assets[j].aux_size;
            VK_GUI_AUDIT_FAIL(a0 < a1 && b0 < b1 && a0 < b1 && b0 < a1);
        }
    }
    return VK_GUI_OK;
}

static vk_gui_err_t vk_gui_audit_runs(const vk_gui_blob_header_t *h, const vk_gui_glyph_run_t *runs,
                               uint32_t glyph_count)
{
    for(uint32_t i = 0; i < h->glyph_run_count; i++)
        VK_GUI_AUDIT_FAIL(runs[i].glyph >= glyph_count);
    return VK_GUI_OK;
}

static vk_gui_err_t vk_gui_audit_assets(const vk_gui_blob_header_t *h,
                                         const vk_gui_asset_t *assets)
{
    for(uint32_t i = 0; i < h->asset_count; i++) {
        const vk_gui_asset_t *asset = &assets[i];
        VK_GUI_AUDIT_FAIL(asset->w > INT32_MAX / 2 || asset->h > INT32_MAX / 2 ||
                          asset->stride > INT32_MAX);
        switch(asset->type) {
            case VK_GUI_ASSET_MASK_A8: {
                uint32_t fmt = asset->flags & VK_GUI_ASSET_FMT_MASK;
                VK_GUI_AUDIT_FAIL(fmt != VK_GUI_MASK_FMT_A8);
                uint64_t row = (uint64_t)asset->w;
                VK_GUI_AUDIT_FAIL(asset->w == 0 || asset->h == 0 || row > asset->stride ||
                                  (uint64_t)(asset->h - 1) * asset->stride + row > asset->data_size);
                break;
            }
            case VK_GUI_ASSET_IMAGE_BGRA8888: {
                uint32_t fmt = asset->flags & VK_GUI_ASSET_FMT_MASK;
                VK_GUI_AUDIT_FAIL(asset->w == 0 || asset->h == 0);
                if(fmt == VK_GUI_IMG_FMT_BGRA8888) {
                    uint64_t row = (uint64_t)asset->w * 4u;
                    VK_GUI_AUDIT_FAIL(row > asset->stride ||
                                      (uint64_t)(asset->h - 1) * asset->stride + row > asset->data_size);
                } else if(fmt == VK_GUI_IMG_FMT_RGB565) {
                    uint64_t row = (uint64_t)asset->w * 2u;
                    VK_GUI_AUDIT_FAIL(row > asset->stride ||
                                      (uint64_t)(asset->h - 1) * asset->stride + row > asset->data_size);
                } else if(fmt == VK_GUI_IMG_FMT_RGB565A8) {
                    uint64_t row = (uint64_t)asset->w * 2u;
                    uint64_t rgb_end = (uint64_t)(asset->h - 1) * asset->stride + row;
                    uint64_t alpha_sz = (uint64_t)asset->w * (uint64_t)asset->h;
                    VK_GUI_AUDIT_FAIL(row > asset->stride ||
                                      asset->aux_size != alpha_sz ||
                                      (uint64_t)asset->aux_off < rgb_end ||
                                      (uint64_t)asset->aux_off + alpha_sz > asset->data_size);
                } else {
                    return VK_GUI_E_FORMAT;
                }
                break;
            }
            case VK_GUI_ASSET_NINEPATCH:
            case VK_GUI_ASSET_NINEPATCH_RING:
                VK_GUI_AUDIT_FAIL(asset->w == 0 || asset->w != asset->h ||
                                  asset->stride != asset->w ||
                                  (uint64_t)4 * asset->w * asset->h > asset->data_size);
                break;
            case VK_GUI_ASSET_GEOM3D:
            case VK_GUI_ASSET_FONT:
                break;
            case VK_GUI_ASSET_GRADIENT:
                VK_GUI_AUDIT_FAIL(asset->flags != 0 || asset->w != 0 || asset->h != 0 ||
                                  asset->stride != 0 || asset->data_size != 12u ||
                                  asset->aux_size != 0);
                if(asset->aux_off != VK_GUI_NONE32) {
                    VK_GUI_AUDIT_FAIL(asset->aux_off >= h->asset_count || asset->aux_off == i);
                    uint32_t mtype = assets[asset->aux_off].type;
                    VK_GUI_AUDIT_FAIL(mtype != VK_GUI_ASSET_MASK_A8 &&
                                      mtype != VK_GUI_ASSET_NINEPATCH &&
                                      mtype != VK_GUI_ASSET_NINEPATCH_RING);
                }
                break;
            default:
                return VK_GUI_E_REFERENCE;
        }
    }
    return VK_GUI_OK;
}

static vk_gui_err_t vk_gui_audit_visuals(const vk_gui_blob_header_t *h, const vk_gui_asset_t *assets,
                                  const vk_gui_visual_t *visuals)
{
    for(uint32_t i = 0; i < h->visual_count; i++) {
        const vk_gui_visual_t *v = &visuals[i];
        VK_GUI_AUDIT_FAIL(v->type > VK_GUI_VIS_GEOM3D);
        VK_GUI_AUDIT_FAIL(v->opa > 255 || v->text_align > 2 || v->border_w > INT32_MAX / 2);
        VK_GUI_AUDIT_FAIL((v->flags & ~VK_GUI_VIS_FLAG_NO_BG) != 0);
        VK_GUI_AUDIT_FAIL(v->font != VK_GUI_NONE32 &&
                          (v->font >= h->asset_count || assets[v->font].type != VK_GUI_ASSET_FONT));
        VK_GUI_AUDIT_FAIL(v->border_asset != VK_GUI_NONE32 && v->border_asset >= h->asset_count);

        VK_GUI_AUDIT_FAIL(v->bg_asset != VK_GUI_NONE32 && v->bg_asset >= h->asset_count);
        switch(v->type) {
            case VK_GUI_VIS_GEOM3D:
                VK_GUI_AUDIT_FAIL(v->bg_asset == VK_GUI_NONE32 ||
                                  assets[v->bg_asset].type != VK_GUI_ASSET_GEOM3D);
                break;
            case VK_GUI_VIS_SOLID:
                VK_GUI_AUDIT_FAIL(v->bg_asset != VK_GUI_NONE32);
                break;
            case VK_GUI_VIS_MASK:
                VK_GUI_AUDIT_FAIL(v->bg_asset == VK_GUI_NONE32 ||
                                  assets[v->bg_asset].type != VK_GUI_ASSET_MASK_A8);
                break;
            case VK_GUI_VIS_IMAGE:
                VK_GUI_AUDIT_FAIL(v->bg_asset == VK_GUI_NONE32 ||
                                  assets[v->bg_asset].type != VK_GUI_ASSET_IMAGE_BGRA8888);
                break;
            case VK_GUI_VIS_NINEPATCH:
                VK_GUI_AUDIT_FAIL(v->bg_asset == VK_GUI_NONE32 ||
                                  assets[v->bg_asset].type != VK_GUI_ASSET_NINEPATCH);
                break;
            case VK_GUI_VIS_GRADIENT:
                VK_GUI_AUDIT_FAIL(v->bg_asset == VK_GUI_NONE32 ||
                                  assets[v->bg_asset].type != VK_GUI_ASSET_GRADIENT);
                if(assets[v->bg_asset].aux_off != VK_GUI_NONE32) {
                    VK_GUI_AUDIT_FAIL(assets[assets[v->bg_asset].aux_off].type == VK_GUI_ASSET_NINEPATCH_RING);
                }
                break;
        }
        if(v->border_asset != VK_GUI_NONE32) {
            uint32_t btype = assets[v->border_asset].type;
            if(btype == VK_GUI_ASSET_GRADIENT) {
                uint32_t m = assets[v->border_asset].aux_off;
                VK_GUI_AUDIT_FAIL(m != VK_GUI_NONE32 && assets[m].type != VK_GUI_ASSET_NINEPATCH_RING);
            } else {
                VK_GUI_AUDIT_FAIL(btype != VK_GUI_ASSET_NINEPATCH_RING);
            }
        }
    }
    return VK_GUI_OK;
}

vk_gui_err_t vk_gui_blob_audit(const uint8_t *blob, uint32_t size)
{
    vk_gui_err_t e = vk_gui_blob_validate(blob, size);
    if(e != VK_GUI_OK) return e;

    const vk_gui_blob_header_t *h = (const vk_gui_blob_header_t *)blob;
    const vk_gui_asset_t *assets = (const vk_gui_asset_t *)vk_gui_blob_section(h, VK_GUI_SEC_ASSETS);
    const vk_gui_glyph_t *glyphs = (const vk_gui_glyph_t *)vk_gui_blob_section(h, VK_GUI_SEC_GLYPHS);
    const vk_gui_glyph_run_t *runs = (const vk_gui_glyph_run_t *)vk_gui_blob_section(h, VK_GUI_SEC_RUNS);
    const vk_gui_node_t *nodes = (const vk_gui_node_t *)vk_gui_blob_section(h, VK_GUI_SEC_NODES);
    const vk_gui_visual_t *visuals = (const vk_gui_visual_t *)vk_gui_blob_section(h, VK_GUI_SEC_VISUALS);
    const vk_gui_hit_t *hits = (const vk_gui_hit_t *)vk_gui_blob_section(h, VK_GUI_SEC_HITS);

    uint32_t glyph_count = vk_gui_glyph_count_of(h, assets);
    uint32_t string_count = (h->sec[VK_GUI_SEC_STRINGS].size - h->string_size) / sizeof(vk_gui_str_t);

    e = vk_gui_audit_tree(h, nodes);
    if(e != VK_GUI_OK) return e;
    e = vk_gui_audit_assets(h, assets);
    if(e != VK_GUI_OK) return e;
    e = vk_gui_audit_glyphs(h, assets, glyphs, glyph_count);
    if(e != VK_GUI_OK) return e;
    e = vk_gui_audit_runs(h, runs, glyph_count);
    if(e != VK_GUI_OK) return e;
    e = vk_gui_audit_visuals(h, assets, visuals);
    if(e != VK_GUI_OK) return e;

    for(uint32_t i = 0; i < h->node_count; i++) {
        const vk_gui_node_t *n = &nodes[i];
        uint32_t align = n->flags & (VK_GUI_NODE_FLAG_REFLOW_CENTER | VK_GUI_NODE_FLAG_REFLOW_END);
        if(align) {
            uint32_t fixed = VK_GUI_NODE_FLAG_AUTO_REFLOW | VK_GUI_NODE_FLAG_REFLOW_FIXED;
            VK_GUI_AUDIT_FAIL(h->version != VK_GUI_REFLOW_ALIGNED_VERSION ||
                              align == (VK_GUI_NODE_FLAG_REFLOW_CENTER | VK_GUI_NODE_FLAG_REFLOW_END) ||
                              (n->flags & (fixed | VK_GUI_NODE_FLAG_REFLOW_ROW)) != fixed ||
                              n->subtree < 2 || nodes[i + 1].subtree != n->subtree - 1);
        }
        VK_GUI_AUDIT_FAIL(n->type > VK_GUI_NODE_IMAGE || n->w > INT32_MAX / 2 ||
                          n->h > INT32_MAX / 2);
        VK_GUI_AUDIT_FAIL(n->visual != VK_GUI_NONE32 && n->visual >= h->visual_count);
        if(n->visual != VK_GUI_NONE32 && visuals[n->visual].type == VK_GUI_VIS_GEOM3D) {
            const vk_gui_asset_t *a = &assets[visuals[n->visual].bg_asset];
            vk_geom_view_t view;
            VK_GUI_AUDIT_FAIL(!vk_geom_view((const uint8_t *)assets + a->data_off, a->data_size, &view));
            for(uint32_t k = 0; k < view.header->anchor_count; ++k) {
                uint32_t delta = view.anchors[k].node_delta;
                VK_GUI_AUDIT_FAIL(delta >= n->subtree || nodes[i + delta].subtree != 1);
            }
        }
        VK_GUI_AUDIT_FAIL((uint64_t)n->glyph_run + n->glyph_count > h->glyph_run_count);
        if(n->flags & VK_GUI_NODE_FLAG_DYNAMIC)
            VK_GUI_AUDIT_FAIL(n->text == VK_GUI_NONE32 || (h->reserved && !vk_gui_text_span(vk_gui_text_plan(h),n->text)));
        else
            VK_GUI_AUDIT_FAIL(n->text != VK_GUI_NONE32 && n->text >= string_count);
    }

    for(uint32_t i = 0; i < h->hit_count; i++) {
        VK_GUI_AUDIT_FAIL(hits[i].node >= h->node_count || hits[i].w > INT32_MAX / 2 ||
                          hits[i].h > INT32_MAX / 2);
        VK_GUI_AUDIT_FAIL((nodes[hits[i].node].flags & VK_GUI_NODE_FLAG_HIT) == 0);
    }

    return VK_GUI_OK;
}

const char *vk_gui_string(const vk_gui_ctx_t *ctx, uint32_t idx)
{
    if(ctx->h == NULL || idx == VK_GUI_NONE32) return NULL;

    uint32_t pool_bytes = ctx->h->string_size;
    uint32_t n = (ctx->h->sec[VK_GUI_SEC_STRINGS].size - pool_bytes) / sizeof(vk_gui_str_t);
    if(idx >= n) return NULL;
    const vk_gui_str_t *s = &vk_gui_strings(ctx)[idx];
    return (const char *)vk_gui_strings(ctx) + n * sizeof(vk_gui_str_t) + s->off;
}

const uint8_t *vk_gui_asset_data(const vk_gui_ctx_t *ctx, uint32_t asset_idx, uint32_t *out_size)
{
    if(out_size != NULL) *out_size = 0;
    if(ctx == NULL || ctx->h == NULL || ctx->assets == NULL || asset_idx >= ctx->h->asset_count)
        return NULL;
    const vk_gui_asset_t *a = &ctx->assets[asset_idx];
    if((a->flags & VK_GUI_ASSET_FLAG_EXTERNAL) != 0u) {
        if(ctx->resource_provider.resolve == NULL) return NULL;
        uint32_t got_size = 0u;
        const uint8_t *ptr = ctx->resource_provider.resolve(
            ctx->resource_provider.user, a->data_off, a->data_size, &got_size);
        if(ptr == NULL || got_size < a->data_size) return NULL;
        if(out_size != NULL) *out_size = got_size;
        return ptr;
    }
    uint64_t table_size = (uint64_t)ctx->h->asset_count * sizeof(vk_gui_asset_t);
    uint32_t sec_size = ctx->h->sec[VK_GUI_SEC_ASSETS].size;
    if(a->data_off < table_size || (uint64_t)a->data_off + a->data_size > sec_size)
        return NULL;
    if(out_size != NULL) *out_size = a->data_size;
    return (const uint8_t *)ctx->assets + a->data_off;
}
