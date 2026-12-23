#include <stddef.h>
#include "viewkiln/asset/vk_bundle.h"
#include "viewkiln/asset/vk_blob.h"
#include "viewkiln/asset/vk_wire.h"

enum {
    VK_BUNDLE_OFF_MAGIC       = 0,
    VK_BUNDLE_OFF_VERSION     = 4,
    VK_BUNDLE_OFF_HEADER_SIZE = 8,
    VK_BUNDLE_OFF_TOTAL_SIZE  = 12,
    VK_BUNDLE_OFF_CRC32       = 16,
    VK_BUNDLE_OFF_ENTRY_COUNT = 20
};

enum {
    VK_BUNDLE_ENTRY_OFF_FOURCC    = 0,
    VK_BUNDLE_ENTRY_OFF_NAME_HASH = 4,
    VK_BUNDLE_ENTRY_OFF_ROOT_UID  = 8,
    VK_BUNDLE_ENTRY_OFF_OFFSET    = 12,
    VK_BUNDLE_ENTRY_OFF_SIZE      = 16
};

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t header_size;
    uint32_t total_size;
    uint32_t crc32;
    uint32_t entry_count;
} vk_bundle_header_t;

typedef struct {
    uint32_t fourcc;
    uint32_t name_hash;
    uint32_t root_uid;
    uint32_t offset;
    uint32_t size;
} vk_bundle_entry_raw_t;

static inline vk_bundle_header_t vk_bundle_decode_header(const uint8_t *data)
{
    return (vk_bundle_header_t){
        .magic       = vk_wire_read_u32(data + VK_BUNDLE_OFF_MAGIC),
        .version     = vk_wire_read_u32(data + VK_BUNDLE_OFF_VERSION),
        .header_size = vk_wire_read_u32(data + VK_BUNDLE_OFF_HEADER_SIZE),
        .total_size  = vk_wire_read_u32(data + VK_BUNDLE_OFF_TOTAL_SIZE),
        .crc32       = vk_wire_read_u32(data + VK_BUNDLE_OFF_CRC32),
        .entry_count = vk_wire_read_u32(data + VK_BUNDLE_OFF_ENTRY_COUNT)
    };
}

static inline vk_bundle_entry_raw_t vk_bundle_decode_entry_raw(const uint8_t *data, uint32_t index)
{
    const uint8_t *e = data + VK_BUNDLE_HEADER_SIZE + index * VK_BUNDLE_ENTRY_SIZE;
    return (vk_bundle_entry_raw_t){
        .fourcc    = vk_wire_read_u32(e + VK_BUNDLE_ENTRY_OFF_FOURCC),
        .name_hash = vk_wire_read_u32(e + VK_BUNDLE_ENTRY_OFF_NAME_HASH),
        .root_uid  = vk_wire_read_u32(e + VK_BUNDLE_ENTRY_OFF_ROOT_UID),
        .offset    = vk_wire_read_u32(e + VK_BUNDLE_ENTRY_OFF_OFFSET),
        .size      = vk_wire_read_u32(e + VK_BUNDLE_ENTRY_OFF_SIZE)
    };
}

static uint32_t vk_bundle_hash(const char *name)
{
    if(name == NULL || name[0] == '\0') return 0;
    uint32_t hash = UINT32_C(2166136261);
    for(; *name; name++) hash = (hash ^ (uint8_t)*name) * UINT32_C(16777619);
    return hash;
}

static bool vk_bundle_zero_range(const uint8_t *data, uint32_t start, uint32_t end)
{
    for(uint32_t i = start; i < end; i++)
        if(data[i] != 0) return false;
    return true;
}

bool vk_component_bundle_validate(const uint8_t *data, uint32_t size)
{
    if(data == NULL || size < VK_BUNDLE_HEADER_SIZE) return false;

    vk_bundle_header_t hdr = vk_bundle_decode_header(data);
    if(hdr.magic != VK_BUNDLE_MAGIC || hdr.version != VK_BUNDLE_VERSION ||
       hdr.header_size != VK_BUNDLE_HEADER_SIZE ||
       hdr.total_size < VK_BUNDLE_HEADER_SIZE || hdr.total_size > size)
        return false;

    uint64_t table_bytes = (uint64_t)hdr.entry_count * VK_BUNDLE_ENTRY_SIZE;
    if(table_bytes > (uint64_t)(hdr.total_size - VK_BUNDLE_HEADER_SIZE)) return false;
    uint32_t table_end = VK_BUNDLE_HEADER_SIZE + (uint32_t)table_bytes;

    uint32_t min_offset = hdr.total_size;
    for(uint32_t i = 0; i < hdr.entry_count; i++) {
        vk_bundle_entry_raw_t ei = vk_bundle_decode_entry_raw(data, i);
        if((ei.offset & 3u) != 0 || ei.offset < table_end || ei.offset > hdr.total_size ||
           (uint64_t)ei.size > (uint64_t)(hdr.total_size - ei.offset))
            return false;
        if(ei.offset < min_offset) min_offset = ei.offset;

        uint64_t end_i = (uint64_t)ei.offset + ei.size;
        uint32_t next_off = hdr.total_size;
        for(uint32_t j = 0; j < hdr.entry_count; j++) {
            if(j == i) continue;
            vk_bundle_entry_raw_t ej = vk_bundle_decode_entry_raw(data, j);
            uint64_t end_j = (uint64_t)ej.offset + ej.size;
            if((uint64_t)ei.offset < end_j && (uint64_t)ej.offset < end_i) return false;
            if(ej.offset >= end_i && ej.offset < next_off) next_off = ej.offset;
        }
        if(!vk_bundle_zero_range(data, (uint32_t)end_i, next_off)) return false;
    }
    if(!vk_bundle_zero_range(data, table_end, min_offset)) return false;

    static const uint8_t zeros[4] = {0, 0, 0, 0};
    uint32_t crc = 0xFFFFFFFFu;
    crc = vk_gui_crc32_update(crc, data, VK_BUNDLE_OFF_CRC32);
    crc = vk_gui_crc32_update(crc, zeros, 4u);
    crc = vk_gui_crc32_update(crc, data + VK_BUNDLE_OFF_ENTRY_COUNT,
                              hdr.total_size - VK_BUNDLE_OFF_ENTRY_COUNT);
    crc ^= 0xFFFFFFFFu;
    return crc == hdr.crc32;
}

uint32_t vk_component_bundle_count(const uint8_t *data, uint32_t size)
{
    if(!vk_component_bundle_validate(data, size)) return 0;
    return vk_bundle_decode_header(data).entry_count;
}

static void vk_bundle_fill_entry(const uint8_t *data, const vk_bundle_entry_raw_t *raw,
                                 vk_component_bundle_entry_t *out)
{
    *out = (vk_component_bundle_entry_t){
        .fourcc    = raw->fourcc,
        .name_hash = raw->name_hash,
        .root_uid  = raw->root_uid,
        .size      = raw->size,
        .bytes     = data + raw->offset
    };
}

bool vk_component_bundle_at(const uint8_t *data, uint32_t size, uint32_t index,
                            vk_component_bundle_entry_t *out)
{
    if(out == NULL || !vk_component_bundle_validate(data, size)) return false;
    vk_bundle_header_t hdr = vk_bundle_decode_header(data);
    if(index >= hdr.entry_count) return false;
    vk_bundle_entry_raw_t raw = vk_bundle_decode_entry_raw(data, index);
    vk_bundle_fill_entry(data, &raw, out);
    return true;
}

bool vk_component_bundle_find(const uint8_t *data, uint32_t size, uint32_t fourcc,
                              const char *name, vk_component_bundle_entry_t *out)
{
    if(out == NULL || !vk_component_bundle_validate(data, size)) return false;
    vk_bundle_header_t hdr = vk_bundle_decode_header(data);
    uint32_t want_hash = vk_bundle_hash(name);
    for(uint32_t i = 0; i < hdr.entry_count; i++) {
        vk_bundle_entry_raw_t raw = vk_bundle_decode_entry_raw(data, i);
        if(raw.fourcc == fourcc && raw.name_hash == want_hash) {
            vk_bundle_fill_entry(data, &raw, out);
            return true;
        }
    }
    return false;
}

bool vk_component_bundle_app(const uint8_t *data, uint32_t size,
                             vk_component_bundle_entry_t *ui, vk_component_bundle_entry_t *behavior,
                             vk_component_bundle_entry_t *motion, vk_component_bundle_entry_t *controls)
{
    if(!ui || !behavior || !motion || !controls || !vk_component_bundle_validate(data,size)) return false;
    *ui = *behavior = *motion = *controls = (vk_component_bundle_entry_t){0};
    uint32_t count = vk_bundle_decode_header(data).entry_count;
    for(uint32_t i=0; i<count; ++i) {
        vk_bundle_entry_raw_t raw = vk_bundle_decode_entry_raw(data,i);
        if(raw.name_hash) continue;
        vk_component_bundle_entry_t *dst;
        switch(raw.fourcc) {
            case VK_BUNDLE_VKU1: dst=ui; break;
            case VK_BUNDLE_VKB1: dst=behavior; break;
            case VK_BUNDLE_VKA2: dst=motion; break;
            case VK_BUNDLE_VKC1: dst=controls; break;
            default: continue;
        }
        if(dst->bytes) return false;
        vk_bundle_fill_entry(data,&raw,dst);
    }
    return ui->bytes != NULL;
}
