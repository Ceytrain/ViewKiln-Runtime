#ifndef VK_ASYNC_H
#define VK_ASYNC_H

#include <stdbool.h>
#include <stdint.h>

/* Opt-in ABI. All entry points run in the UI context. Transport workers retain
 * only a copied key and Host-owned data. One persistent port per live VM.
 * Zero-initialize the pool and the port ONCE, not on application replacement. */
typedef struct {
    uint32_t ticket;
    uint16_t step;
} vk_async_key_t;

typedef struct {
    uint32_t ticket, owner, next;
    int32_t capture, value;
    uint16_t pc;
    uint8_t state, outcome;
} vk_async_frame_t;

typedef struct {
    /* Pure capability check during preflight. No I/O. */
    bool (*accepts)(void *user, const char *operation);
    /* Operation string borrowed only for this call. Complete exactly once,
     * possibly synchronously. Subsequent steps share the same ticket. */
    void (*start)(void *user, vk_async_key_t key, const char *operation);
    /* false: release resources at end of task (including a discarded result).
     * true: stop in-flight work and call vk_async_complete when storage is
     * safe to reuse. Do not re-enter the VM or change application here. */
    void (*finish)(void *user, vk_async_key_t key, bool cancel);
    void *user;
    vk_async_frame_t *frames;
    uint32_t capacity;
    /* Internal fields. Diagnostic counters persist across remounts. */
    uint32_t serial, limit, first, last, exhausted, failed;
    const void *bound;
} vk_async_port_t;

/* Returns true for accepted delivery or acknowledgement of cancelled work.
 * A duplicate, obsolete ticket or wrong wait point returns false. */
bool vk_async_complete(vk_async_port_t *port, vk_async_key_t key, uint8_t outcome, int32_t value);
bool vk_async_pending(const vk_async_port_t *port);

#endif
