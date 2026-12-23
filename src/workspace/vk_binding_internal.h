#ifndef VK_BINDING_INTERNAL_H
#define VK_BINDING_INTERNAL_H
#include "viewkiln/workspace/vk_device.h"
#include <string.h>

/* Same symbolic name as the compiler. No per-frame path lookup. */
static inline uint32_t vk_binding_uid(const vk_device_property_t *p, const char *prefix)
{
    char key[80];
    size_t length = strlen(prefix);
    memcpy(key, prefix, length);
    const char *kind = vk_device_type(p->kind);
    size_t pos = length + strlen(kind);
    memcpy(key + length, kind, pos - length);
    key[pos++] = '.';
    key[pos++] = (char)('0' + p->digits);
    key[pos++] = '.';
    memcpy(key + pos, p->name, strlen(p->name) + 1);
    return vk_app_hash_name(key);
}

#endif
