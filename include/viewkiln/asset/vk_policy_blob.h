/* Policy extensions to the wire layout. */
#ifndef VK_COMPONENT_BLOB_H
#define VK_COMPONENT_BLOB_H

#include <stdint.h>
#include "viewkiln/asset/vk_blob.h"

/* Core validates section boundaries only. */
enum {
    VK_COMPONENT_SEC_SCREENS = 7,   /* vk_component_screen_t[] */
    VK_COMPONENT_SEC_STATES  = 8,   /* Component state record */
};

/* State order and flags */
enum {
    VK_COMPONENT_ST_NORMAL = 0, VK_COMPONENT_ST_HOVERED = 1, VK_COMPONENT_ST_PRESSED = 2,
    VK_COMPONENT_ST_CHECKED = 3, VK_COMPONENT_ST_DISABLED = 4, VK_COMPONENT_ST_FOCUS   = 5,
    VK_COMPONENT_STATE_COUNT = 6,
};

enum {
    VK_COMPONENT_STF_NONE     = 0u,
    VK_COMPONENT_STF_HOVERED  = 1u << (VK_COMPONENT_ST_HOVERED - 1),
    VK_COMPONENT_STF_PRESSED  = 1u << (VK_COMPONENT_ST_PRESSED - 1),
    VK_COMPONENT_STF_CHECKED  = 1u << (VK_COMPONENT_ST_CHECKED - 1),
    VK_COMPONENT_STF_DISABLED = 1u << (VK_COMPONENT_ST_DISABLED - 1),
    VK_COMPONENT_STF_FOCUS    = 1u << (VK_COMPONENT_ST_FOCUS - 1),
};

static inline uint8_t vk_component_state_flag(uint8_t state)
{
    if(state > VK_COMPONENT_ST_NORMAL && state < VK_COMPONENT_STATE_COUNT) {
        return (uint8_t)(1u << (state - 1u));
    }
    return VK_COMPONENT_STF_NONE;
}

typedef struct {                                                       /*  8 B */
    uint32_t first, count;      /* Screen node range */
} vk_component_screen_t;

/* Policy records */
typedef struct {                                                       /* 20 B */
    uint32_t v[VK_COMPONENT_STATE_COUNT - 1];
} vk_component_state_rec_t;

VK_GUI_STATIC_ASSERT(sizeof(vk_component_screen_t) == 8, component_screen_size);
VK_GUI_STATIC_ASSERT(sizeof(vk_component_state_rec_t) == 20, component_state_rec_size);

#endif /* VK_COMPONENT_BLOB_H */
