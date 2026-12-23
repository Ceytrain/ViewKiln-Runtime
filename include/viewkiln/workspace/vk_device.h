#ifndef VK_DEVICE_H
#define VK_DEVICE_H
#include "viewkiln/workspace/vk_collection.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VK_HOST_CAP_MAX 32u
#define VK_DEVICE_TEXT_BYTES 48u

typedef enum {
    VK_HOST_CAP_ARG_NONE, VK_HOST_CAP_ARG_BOOL, VK_HOST_CAP_ARG_I32
} vk_host_cap_arg_t;

typedef struct {
    const char *name;
    vk_host_cap_arg_t arg_type;
    const char *description;
    void (*handler)(vk_app_t *app, int32_t value, void *user);
} vk_host_cap_t;

typedef enum {
    VK_DEVICE_I32, VK_DEVICE_BOOL, VK_DEVICE_FIXED, VK_DEVICE_ENUM, VK_DEVICE_TEXT
} vk_device_kind_t;

typedef enum {
    VK_DEVICE_UNAVAILABLE, VK_DEVICE_OK, VK_DEVICE_STALE
} vk_device_status_t;

typedef union {
    int32_t number; /* fixed: signed mantissa, enum: stable integer code */
    char text[VK_DEVICE_TEXT_BYTES]; /* NUL-terminated UTF-8 */
} vk_device_value_t;

typedef struct {
    const char *name;
    vk_device_kind_t kind;
    uint8_t digits; /* fixed only, 1..9 */
    const char *unit;
    vk_device_status_t (*read)(void *user, vk_device_value_t *out);
} vk_device_property_t;

typedef struct {
    const char *name;
    vk_device_kind_t kind;
} vk_device_field_t;

typedef struct {
    const char *name;
    const char *key;
    const vk_device_field_t *fields; /* includes the integer key */
    uint32_t field_count, capacity;
    /* Borrow the rows through the current tick. No app or GUI argument. */
    bool (*read)(void *user, uint32_t limit, vk_snapshot_t *out);
} vk_device_collection_t;

typedef vk_device_field_t vk_device_event_t;

/* All descriptors are borrowed and immutable for the lifetime of the session. */
typedef struct {
    const char *name;
    const vk_host_cap_t *commands;
    uint32_t command_count;
    const vk_device_property_t *properties;
    uint32_t property_count;
    uint32_t inputs;
    void *user;
    const vk_device_collection_t *collections;
    uint32_t collection_count;
    const vk_device_event_t *events;
    uint32_t event_count;
} vk_device_module_t;

typedef struct {
    const vk_device_module_t *const *modules;
    uint32_t count;
} vk_device_catalog_t;

typedef struct {
    const vk_device_property_t *property;
    void *user;
    uint32_t slot; /* optional legacy text destination */
    uint32_t sample_event, absent_event; /* optional scalar subscribers */
    int32_t last;
    vk_device_status_t status;
    bool sampled;
    uint16_t metric_node; /* legacy output cache, UINT16_MAX for shared destinations */
} vk_device_binding_t;

typedef struct {
    const vk_device_collection_t *source;
    void *user;
    vk_collection_t view;
} vk_collection_binding_t;

typedef struct {
    const vk_device_event_t *source;
    uint32_t route;
} vk_event_binding_t;

/* Allocate only the referenced cells from the compiler's dataPlan. */
typedef struct {
    vk_device_binding_t *properties;
    uint32_t property_count;
    vk_collection_binding_t *collections;
    uint32_t collection_count;
    int32_t *keys;
    uint32_t key_count;
    vk_event_binding_t *events;
    uint32_t event_count;
} vk_device_storage_t;

/* Optional transport-independent device loop. The app, descriptors and
 * bindings are borrowed. Rebind after each mount/reload, before the next tick.
 * No background task, allocation or wall clock is supplied by the engine. */
typedef struct {
    vk_app_t *app;
    vk_device_catalog_t catalog;
    vk_device_binding_t *bindings;
    uint32_t count, inputs, period_ms, last_ms;
    bool started;
    vk_collection_binding_t *collections;
    vk_event_binding_t *events;
    uint32_t collection_count, event_count;
} vk_device_session_t;

bool vk_device_session_open(vk_device_session_t *session, vk_app_t *app,
                            vk_device_catalog_t catalog, const vk_device_storage_t *storage,
                            uint32_t period_ms);
/* Synchronous UI thread dispatch. Equal payloads remain distinct events. */
bool vk_device_session_publish(vk_device_session_t *session, const vk_device_event_t *event,
                               int32_t value, uint32_t now_ms);

/* Scalar-only entry for applications managing collections themselves. */
bool vk_device_session_bind(vk_device_session_t *session, vk_app_t *app,
                            vk_device_catalog_t catalog, vk_device_binding_t *storage,
                            uint32_t capacity, uint32_t period_ms);
/* For loops that already advanced the app. Mask bits follow the bound arrays. */
bool vk_device_session_sample(vk_device_session_t *session, uint32_t properties, uint32_t collections);
bool vk_device_session_update(vk_device_session_t *session, uint32_t now_ms);
bool vk_device_session_tick(vk_device_session_t *session, uint32_t now_ms);
bool vk_device_session_input(vk_device_session_t *session, uint32_t source,
                             const vk_backend_event_t *event, uint32_t now_ms);
void vk_device_session_signal(void *session, uint32_t signal, int32_t value);
void vk_device_session_close(vk_device_session_t *session);

/* Validate the combined legacy + module namespace before publishing or mounting. */
bool vk_device_validate(vk_device_catalog_t catalog, const vk_host_cap_t *legacy, uint32_t count);
bool vk_device_command(vk_device_catalog_t catalog, vk_app_t *app, uint32_t id, int32_t value);
uint32_t vk_device_inputs(vk_device_catalog_t catalog);
bool vk_device_input(vk_app_t *app, uint32_t enabled, uint32_t source,
                     const vk_backend_event_t *event, uint32_t now_ms);
const char *vk_device_type(vk_device_kind_t kind);
/* Resolve once per mount. Returns -1 on failure, otherwise number of used bindings. */
int vk_device_bind(vk_device_catalog_t catalog, vk_app_t *app,
                   vk_device_binding_t *out, uint32_t capacity);
/* Read a validated property into a caller-owned value with no UI side effects.
 * Use a separate zero-initialized binding with property/user for standalone polling.
 * True on first sample, status or scalar change, or valid text. Check binding.status. */
bool vk_device_poll(vk_device_binding_t *binding, vk_device_value_t *out);
/* Call on the UI thread at the host's chosen sampling rate. Returns false on display loss. */
bool vk_device_sample(vk_app_t *app, vk_device_binding_t *bindings, uint32_t count);

#ifdef __cplusplus
}
#endif
#endif
