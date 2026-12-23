/* Portable little-endian wire format helpers (zero alignment assumptions). */
#ifndef VK_WIRE_H
#define VK_WIRE_H

#include <stdint.h>

static inline uint16_t vk_wire_read_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static inline int16_t vk_wire_read_i16(const uint8_t *p)
{
    uint16_t u = vk_wire_read_u16(p);
    return u <= 0x7FFFu ? (int16_t)u : (int16_t)(-32768 + (int32_t)(u - 0x8000u));
}

static inline uint32_t vk_wire_read_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline int32_t vk_wire_i32_from_u32(uint32_t u)
{
    if(u <= (uint32_t)INT32_MAX) return (int32_t)u;
    return INT32_MIN + (int32_t)(u - ((uint32_t)INT32_MAX + 1u));
}

static inline int32_t vk_wire_read_i32(const uint8_t *p)
{
    return vk_wire_i32_from_u32(vk_wire_read_u32(p));
}

static inline void vk_wire_write_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

#endif
