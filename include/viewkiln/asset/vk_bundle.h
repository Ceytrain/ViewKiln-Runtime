#ifndef VK_COMPONENT_BUNDLE_H
#define VK_COMPONENT_BUNDLE_H

#include <stdbool.h>
#include <stdint.h>

#define VK_BUNDLE_MAGIC       UINT32_C(0x31504B56) /* "VKP1" */
#define VK_BUNDLE_VERSION     UINT32_C(1)
#define VK_BUNDLE_HEADER_SIZE UINT32_C(24)
#define VK_BUNDLE_ENTRY_SIZE  UINT32_C(20)

#define VK_BUNDLE_VKU1 UINT32_C(0x31554B56) /* "VKU1" */
#define VK_BUNDLE_UIB1 VK_BUNDLE_VKU1       /* Alias */
#define VK_BUNDLE_VKB1 UINT32_C(0x31424B56) /* "VKB1" */
#define VK_BUNDLE_VKA2 UINT32_C(0x32414B56) /* "VKA2" */
#define VK_BUNDLE_VKC1 UINT32_C(0x31434B56) /* "VKC1" */

typedef struct {
    uint32_t fourcc;
    uint32_t name_hash;
    uint32_t root_uid;
    uint32_t size;
    const uint8_t *bytes;
} vk_component_bundle_entry_t;

/** Fail-closed validation of a VKP1 bundle (header, 64-bit bounds, alignment, zero padding, non-overlap, CRC32). */
bool vk_component_bundle_validate(const uint8_t *data, uint32_t size);

/* Verify once, then select the four unnamed application sections. */
bool vk_component_bundle_app(const uint8_t *data, uint32_t size,
                             vk_component_bundle_entry_t *ui, vk_component_bundle_entry_t *behavior,
                             vk_component_bundle_entry_t *motion, vk_component_bundle_entry_t *controls);

/** Number of entries in a validated VKP1 bundle (0 on invalid input). */
uint32_t vk_component_bundle_count(const uint8_t *data, uint32_t size);

/** Zero-copy lookup by entry index in a validated VKP1 bundle. */
bool vk_component_bundle_at(const uint8_t *data, uint32_t size, uint32_t index,
                            vk_component_bundle_entry_t *out);

/** Zero-copy lookup by FourCC and optional name (NULL or "" matches name_hash == 0, else FNV-1a). */
bool vk_component_bundle_find(const uint8_t *data, uint32_t size, uint32_t fourcc,
                              const char *name, vk_component_bundle_entry_t *out);

#endif
