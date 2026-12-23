/* Generated from protocol/schemas/property.json by vk abi --regen. */
#ifndef VK_COMPONENT_PROPERTY_H
#define VK_COMPONENT_PROPERTY_H

#include <stdbool.h>
#include <stdint.h>

#define VK_COMPONENT_MAX_DURATION_MS UINT32_C(2147483647)

typedef enum {
    VK_COMPONENT_OFFSET_X = 0,
    VK_COMPONENT_OFFSET_Y = 1,
    VK_COMPONENT_WIDTH = 2,
    VK_COMPONENT_RADIUS_TOP_LEFT = 3,
    VK_COMPONENT_RADIUS_TOP_RIGHT = 4,
    VK_COMPONENT_RADIUS_BOTTOM_RIGHT = 5,
    VK_COMPONENT_RADIUS_BOTTOM_LEFT = 6,
    VK_COMPONENT_SHADOW_X = 7,
    VK_COMPONENT_SHADOW_Y = 8,
    VK_COMPONENT_SHADOW_SPREAD = 9,
    VK_COMPONENT_SHADOW_SOFTNESS = 10,
    VK_COMPONENT_SHADOW_OPACITY = 11,
    VK_COMPONENT_BACKDROP_BLUR = 12,
    VK_COMPONENT_SHADOW_RED = 13,
    VK_COMPONENT_SHADOW_GREEN = 14,
    VK_COMPONENT_SHADOW_BLUE = 15,
    VK_COMPONENT_BG_COLOR = 16,
    VK_COMPONENT_BORDER_COLOR = 17,
    VK_COMPONENT_TEXT_COLOR = 18,
    VK_COMPONENT_OPACITY = 19,
    VK_COMPONENT_SCALE_X = 20,
    VK_COMPONENT_SCALE_Y = 21,
    VK_COMPONENT_ROTATE = 22,
    VK_COMPONENT_BG_COLOR_2 = 23,
    VK_COMPONENT_GRAD_ANGLE = 24,
    VK_COMPONENT_BORDER_COLOR_2 = 25,
    VK_COMPONENT_BORDER_GRAD_ANGLE = 26,
    VK_COMPONENT_HEIGHT = 27,
    VK_COMPONENT_ARC_START = 28,
    VK_COMPONENT_ARC_SWEEP = 29,
    VK_COMPONENT_ARC_WIDTH = 30,
    VK_COMPONENT_HIDDEN = 31,
    VK_COMPONENT_ROTATE_X = 32,
    VK_COMPONENT_ROTATE_Y = 33,
    VK_COMPONENT_FRAME = 34,
    VK_COMPONENT_PROPERTY_COUNT = 35
} vk_component_property_t;

static inline bool vk_component_property_valid(vk_component_property_t property, int32_t value)
{
    switch(property) {
        case VK_COMPONENT_OFFSET_X:
        case VK_COMPONENT_OFFSET_Y:
        case VK_COMPONENT_SHADOW_X:
        case VK_COMPONENT_SHADOW_Y:
        case VK_COMPONENT_SHADOW_SPREAD:
            return value >= -32768 && value <= 32767;
        case VK_COMPONENT_WIDTH:
        case VK_COMPONENT_HEIGHT:
            return value >= 0 && value <= 1073741823;
        case VK_COMPONENT_RADIUS_TOP_LEFT:
        case VK_COMPONENT_RADIUS_TOP_RIGHT:
        case VK_COMPONENT_RADIUS_BOTTOM_RIGHT:
        case VK_COMPONENT_RADIUS_BOTTOM_LEFT:
        case VK_COMPONENT_SHADOW_SOFTNESS:
        case VK_COMPONENT_BACKDROP_BLUR:
        case VK_COMPONENT_FRAME:
            return value >= 0 && value <= 65535;
        case VK_COMPONENT_SHADOW_OPACITY:
        case VK_COMPONENT_SHADOW_RED:
        case VK_COMPONENT_SHADOW_GREEN:
        case VK_COMPONENT_SHADOW_BLUE:
        case VK_COMPONENT_OPACITY:
            return value >= 0 && value <= 255;
        case VK_COMPONENT_BG_COLOR:
        case VK_COMPONENT_BORDER_COLOR:
        case VK_COMPONENT_TEXT_COLOR:
        case VK_COMPONENT_BG_COLOR_2:
        case VK_COMPONENT_BORDER_COLOR_2:
            return true;
        case VK_COMPONENT_SCALE_X:
        case VK_COMPONENT_SCALE_Y:
            return value >= 0 && value <= 4096;
        case VK_COMPONENT_ROTATE:
        case VK_COMPONENT_GRAD_ANGLE:
        case VK_COMPONENT_BORDER_GRAD_ANGLE:
        case VK_COMPONENT_ROTATE_X:
        case VK_COMPONENT_ROTATE_Y:
            return value >= -36000 && value <= 36000;
        case VK_COMPONENT_ARC_START:
        case VK_COMPONENT_ARC_SWEEP:
            return value >= -3600 && value <= 3600;
        case VK_COMPONENT_ARC_WIDTH:
            return value >= 0 && value <= 512;
        case VK_COMPONENT_HIDDEN:
            return value >= 0 && value <= 1;
        default: return false;
    }
}

static inline bool vk_component_property_supported(vk_component_property_t property)
{
    return (unsigned)property < VK_COMPONENT_PROPERTY_COUNT &&
           ((UINT64_C(0x400000000) >> (unsigned)property) & 1u) == 0;
}

static inline bool vk_component_property_uses_paint(vk_component_property_t property)
{
    return (unsigned)property < VK_COMPONENT_PROPERTY_COUNT &&
           ((UINT64_C(0x777fffff8) >> (unsigned)property) & 1u) != 0;
}

static inline bool vk_component_property_is_color(vk_component_property_t property)
{
    return (unsigned)property < VK_COMPONENT_PROPERTY_COUNT &&
           ((UINT64_C(0x2870000) >> (unsigned)property) & 1u) != 0;
}

#endif
