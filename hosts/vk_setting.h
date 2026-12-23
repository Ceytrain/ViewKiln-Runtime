/* Optional single-owner command acknowledgement. Keep the ticket counter
 * alive across page reloads. Resolve on the UI thread, never from an ISR.
 * A ticket identifies a request, not a successfully applied value. */
#ifndef VK_SETTING_H
#define VK_SETTING_H
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    VK_SETTING_IDLE, VK_SETTING_PENDING, VK_SETTING_APPLIED,
    VK_SETTING_DENIED, VK_SETTING_TIMEOUT, VK_SETTING_UNKNOWN
} vk_setting_status_t;
typedef struct {
    uint32_t ticket, started_ms;
    int32_t confirmed;
    vk_setting_status_t status;
} vk_setting_t;

static inline uint32_t vk_setting_begin(vk_setting_t *s, uint32_t now)
{
    if(s->status==VK_SETTING_PENDING || s->ticket==UINT32_MAX) return 0;
    s->started_ms=now;
    s->status=VK_SETTING_PENDING;
    return ++s->ticket;
}

static inline bool vk_setting_resolve(vk_setting_t *s, uint32_t ticket,
                                      bool accepted, int32_t actual)
{
    if(s->status!=VK_SETTING_PENDING || s->ticket!=ticket) return false;
    if(accepted) s->confirmed=actual;
    s->status=accepted ? VK_SETTING_APPLIED : VK_SETTING_DENIED;
    return true;
}

static inline bool vk_setting_expire(vk_setting_t *s, uint32_t now, uint32_t timeout_ms,
                                     bool (*readback)(void *,int32_t *), void *ctx)
{
    if(s->status!=VK_SETTING_PENDING || now-s->started_ms<timeout_ms) return false;
    int32_t value;
    s->status=VK_SETTING_UNKNOWN;
    if(readback && readback(ctx,&value)) {
        s->confirmed=value;
        s->status=VK_SETTING_TIMEOUT;
    }
    return true;
}
#endif
