/* Incremental frame receiver. The application owns the receive buffer. */
#ifndef VK_HMR_H
#define VK_HMR_H

#include <stdint.h>
#include <stdbool.h>

#define VK_HMR_MAGIC             0x31524D48u   /* HMR1 wire magic */
#define VK_HMR_LEGACY_MAGIC_P2   0x32524D48u   /* Legacy persistent frame */
#define VK_HMR_PROTOCOL          1u            /* Major version in low 16 bits */
#define VK_HMR_HEADER            16u
#define VK_HMR_ASSET_HEADER      8u            /* [asset_id:u32][asset_flags:u32] */

typedef enum {
    VK_HMR_KIND_RAM_VKP     = 0u,  /* RAM reload only */
    VK_HMR_KIND_PERSIST_VKP = 1u,  /* Persist after validation */
    VK_HMR_KIND_EXT_ASSET   = 2u,  /* External asset update */
} vk_hmr_kind_t;

typedef enum {
    VK_HMR_STATUS_OK = 0,
    VK_HMR_STATUS_BAD_MAGIC = 1,
    VK_HMR_STATUS_BAD_PROTOCOL = 2,
    VK_HMR_STATUS_TOO_BIG = 3,
    VK_HMR_STATUS_BAD_CRC = 4,
} vk_hmr_status_t;

typedef struct {
    uint32_t state;        /* 0 for header, 1 for payload */
    uint8_t  hdr[VK_HMR_HEADER];
    uint32_t hdr_len;
    uint32_t total;        /* Payload bytes */
    uint32_t crc_expect;
    uint32_t pos;
    uint8_t *buf;          /* Caller-owned receive buffer */
    uint32_t cap;
    vk_hmr_status_t last_status;
    uint16_t frame_version; /* Last frame version */
    uint16_t frame_kind;    /* Last frame kind */
} vk_hmr_t;

static inline bool vk_hmr_busy(const vk_hmr_t *h)
{
    return h->state != 0u || h->hdr_len != 0u;
}

/* Reset with caller-owned storage. */
void vk_hmr_reset(vk_hmr_t *h, uint8_t *buf, uint32_t cap);

/* Feed incoming bytes incrementally. */
int vk_hmr_feed(vk_hmr_t *h, const uint8_t *data, uint32_t len);

/* Most recent error */
vk_hmr_status_t vk_hmr_last_status(const vk_hmr_t *h);

/* Last frame kind */
vk_hmr_kind_t vk_hmr_frame_kind(const vk_hmr_t *h);

/* Encode a typed frame */
uint32_t vk_hmr_make_frame_kind(uint8_t *out, uint32_t out_cap,
                                vk_hmr_kind_t kind,
                                const uint8_t *blob, uint32_t size);

/* Encode a RAM update */
uint32_t vk_hmr_make_frame(uint8_t *out, uint32_t out_cap,
                           const uint8_t *blob, uint32_t size);

/* Encode an external asset update */
uint32_t vk_hmr_make_asset_frame(uint8_t *out, uint32_t out_cap,
                                 uint32_t asset_id, uint32_t asset_flags,
                                 const uint8_t *payload, uint32_t payload_size);

/* Parse a validated external asset update */
bool vk_hmr_parse_asset_payload(const uint8_t *body, uint32_t body_size,
                                uint32_t *out_asset_id, uint32_t *out_asset_flags,
                                const uint8_t **out_payload, uint32_t *out_payload_size);

#endif /* VK_HMR_H */
