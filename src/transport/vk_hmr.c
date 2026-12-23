/**
 * @file vk_hmr.c
 */
#include <string.h>
#include "viewkiln/asset/vk_blob.h"
#include "viewkiln/asset/vk_wire.h"
#include "viewkiln/transport/vk_hmr.h"

enum {
    VK_HMR_OFF_MAGIC      = 0,
    VK_HMR_OFF_PROTOCOL   = 4,
    VK_HMR_OFF_TOTAL_SIZE = 8,
    VK_HMR_OFF_CRC32      = 12
};

typedef enum {
    VK_HMR_RX_HEADER  = 0,
    VK_HMR_RX_PAYLOAD = 1
} vk_hmr_rx_state_t;

typedef struct {
    uint32_t magic;
    uint32_t protocol;
    uint32_t total_size;
    uint32_t crc32;
} vk_hmr_frame_header_t;

static inline vk_hmr_frame_header_t vk_hmr_decode_header(const uint8_t *hdr)
{
    return (vk_hmr_frame_header_t){
        .magic      = vk_wire_read_u32(hdr + VK_HMR_OFF_MAGIC),
        .protocol   = vk_wire_read_u32(hdr + VK_HMR_OFF_PROTOCOL),
        .total_size = vk_wire_read_u32(hdr + VK_HMR_OFF_TOTAL_SIZE),
        .crc32      = vk_wire_read_u32(hdr + VK_HMR_OFF_CRC32)
    };
}

static inline void vk_hmr_encode_header_kind(uint8_t *out, vk_hmr_kind_t kind, uint32_t total_size, uint32_t crc32)
{
    uint32_t ver_kind = ((uint32_t)VK_HMR_PROTOCOL & 0xFFFFu) | (((uint32_t)kind & 0xFFFFu) << 16);
    vk_wire_write_u32(out + VK_HMR_OFF_MAGIC,      VK_HMR_MAGIC);
    vk_wire_write_u32(out + VK_HMR_OFF_PROTOCOL,   ver_kind);
    vk_wire_write_u32(out + VK_HMR_OFF_TOTAL_SIZE, total_size);
    vk_wire_write_u32(out + VK_HMR_OFF_CRC32,      crc32);
}

void vk_hmr_reset(vk_hmr_t *h, uint8_t *buf, uint32_t cap)
{
    if(h == NULL) return;
    memset(h, 0, sizeof(*h));
    h->state = VK_HMR_RX_HEADER;
    h->buf = buf;
    h->cap = cap;
    h->last_status = VK_HMR_STATUS_OK;
}

vk_hmr_status_t vk_hmr_last_status(const vk_hmr_t *h)
{
    return h != NULL ? h->last_status : VK_HMR_STATUS_OK;
}

vk_hmr_kind_t vk_hmr_frame_kind(const vk_hmr_t *h)
{
    return h != NULL ? (vk_hmr_kind_t)h->frame_kind : VK_HMR_KIND_RAM_VKP;
}

int vk_hmr_feed(vk_hmr_t *h, const uint8_t *data, uint32_t len)
{
    if(h == NULL || (len > 0 && data == NULL)) return -1;

    while(len > 0) {
        if(h->state == VK_HMR_RX_HEADER) {
            uint32_t take = VK_HMR_HEADER - h->hdr_len;
            if(take > len) take = len;
            memcpy(h->hdr + h->hdr_len, data, take);
            h->hdr_len += take;
            data += take;
            len -= take;

            if(h->hdr_len < VK_HMR_HEADER) return 0;

            vk_hmr_frame_header_t hdr = vk_hmr_decode_header(h->hdr);
            h->hdr_len = 0u; /* A rejected header cannot poison the next frame. */
            uint16_t ver = (uint16_t)(hdr.protocol & 0xFFFFu);
            uint16_t kind = (uint16_t)((hdr.protocol >> 16) & 0xFFFFu);
            if(hdr.magic == VK_HMR_LEGACY_MAGIC_P2) {
                /* Legacy backward compatibility: "HMR2" maps to PERSIST_VKP */
                kind = (uint16_t)VK_HMR_KIND_PERSIST_VKP;
            } else if(hdr.magic != VK_HMR_MAGIC) {
                h->last_status = VK_HMR_STATUS_BAD_MAGIC;
                return -1;
            }
            if(ver != VK_HMR_PROTOCOL || kind > (uint16_t)VK_HMR_KIND_EXT_ASSET) {
                h->last_status = VK_HMR_STATUS_BAD_PROTOCOL;
                return -1;
            }
            h->frame_version = ver;
            h->frame_kind = kind;
            h->total = hdr.total_size;
            h->crc_expect = hdr.crc32;

            if(h->total == 0 || h->total > h->cap || h->buf == NULL) {
                h->last_status = VK_HMR_STATUS_TOO_BIG;
                return -1;
            }

            h->pos = 0;
            h->state = VK_HMR_RX_PAYLOAD;
        }
        else {
            uint32_t take = h->total - h->pos;
            if(take > len) take = len;
            memcpy(h->buf + h->pos, data, take);
            h->pos += take;
            data += take;
            len -= take;

            if(h->pos < h->total) return 0;

            if(vk_gui_crc32(h->buf, h->total) != h->crc_expect) {
                h->last_status = VK_HMR_STATUS_BAD_CRC;
                h->state = VK_HMR_RX_HEADER;
                h->hdr_len = 0;
                return -1;
            }
            h->state = VK_HMR_RX_HEADER;
            h->hdr_len = 0;
            h->last_status = VK_HMR_STATUS_OK;
            return 1;
        }
    }
    return 0;
}

uint32_t vk_hmr_make_frame_kind(uint8_t *out, uint32_t out_cap,
                                vk_hmr_kind_t kind,
                                const uint8_t *blob, uint32_t size)
{
    if(out == NULL || (size > 0 && blob == NULL)) return 0;
    if((uint64_t)VK_HMR_HEADER + size > out_cap) return 0;
    vk_hmr_encode_header_kind(out, kind, size, vk_gui_crc32(blob, size));
    if(size > 0) memcpy(out + VK_HMR_HEADER, blob, size);
    return VK_HMR_HEADER + size;
}

uint32_t vk_hmr_make_frame(uint8_t *out, uint32_t out_cap,
                           const uint8_t *blob, uint32_t size)
{
    return vk_hmr_make_frame_kind(out, out_cap, VK_HMR_KIND_RAM_VKP, blob, size);
}

uint32_t vk_hmr_make_asset_frame(uint8_t *out, uint32_t out_cap,
                                 uint32_t asset_id, uint32_t asset_flags,
                                 const uint8_t *payload, uint32_t payload_size)
{
    if(out == NULL || asset_id == 0u || (payload_size > 0u && payload == NULL)) return 0u;
    uint64_t body_size = (uint64_t)VK_HMR_ASSET_HEADER + payload_size;
    if(body_size > UINT32_MAX || (uint64_t)VK_HMR_HEADER + body_size > out_cap) return 0u;
    uint8_t *body = out + VK_HMR_HEADER;
    vk_wire_write_u32(body + 0u, asset_id);
    vk_wire_write_u32(body + 4u, asset_flags);
    if(payload_size > 0u) memcpy(body + VK_HMR_ASSET_HEADER, payload, payload_size);
    vk_hmr_encode_header_kind(out, VK_HMR_KIND_EXT_ASSET, (uint32_t)body_size,
                              vk_gui_crc32(body, (uint32_t)body_size));
    return VK_HMR_HEADER + (uint32_t)body_size;
}

bool vk_hmr_parse_asset_payload(const uint8_t *body, uint32_t body_size,
                                uint32_t *out_asset_id, uint32_t *out_asset_flags,
                                const uint8_t **out_payload, uint32_t *out_payload_size)
{
    if(body == NULL || body_size < VK_HMR_ASSET_HEADER) return false;
    uint32_t id = vk_wire_read_u32(body + 0u);
    uint32_t flags = vk_wire_read_u32(body + 4u);
    if(id == 0u) return false;
    if(out_asset_id != NULL) *out_asset_id = id;
    if(out_asset_flags != NULL) *out_asset_flags = flags;
    if(out_payload != NULL) *out_payload = body + VK_HMR_ASSET_HEADER;
    if(out_payload_size != NULL) *out_payload_size = body_size - VK_HMR_ASSET_HEADER;
    return true;
}
