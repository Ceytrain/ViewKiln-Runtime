#ifndef VK_HOST_H
#define VK_HOST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "viewkiln/transport/vk_hmr.h"
#include "viewkiln/workspace/vk_device.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *chip;
    int32_t     width;
    int32_t     height;
    const char *color_format;
    uint32_t    arena_bytes;
    uint32_t    max_bundle_bytes;
    const char *startup;
    const char *partition;
    uint32_t    partition_bytes;
    bool        can_persist;
    const char *transport;
    bool        dev_mode;
    uint32_t    fps;
    uint8_t     rx_slots; /* independent package buffers, 0 = unspecified */
    uint32_t    boot_id;  /* optional Host lifetime token, 0 = unavailable */
    const char *fixed_arena_abi; /* only when arena_bytes is a fixed ceiling for this ABI */
} vk_host_device_info_t;

/* A committed image stays borrowed through first paint of its successor.
 * With no spare, retire the live app before the first payload write. */
typedef struct {
    const uint8_t *bytes;
    uint32_t size;
} vk_host_image_t;

static inline uint8_t *vk_host_receive_buffer(vk_host_image_t active,
                                               uint8_t *primary, uint8_t *spare)
{
    return spare && active.bytes == primary ? spare : primary;
}

typedef struct {
    void *(*alloc)(size_t alignment, size_t size, void *user);
    void  (*free)(void *ptr, void *user);
    void  (*write_reply)(const void *data, size_t len, void *user);
    bool  (*persist)(const uint8_t *blob, uint32_t size, void *user);
    /* Once per live instance, after first paint and any requested save.
     * A restored image is a new instance. Never called for rejected images. */
    void  (*on_mounted)(vk_app_t *app, void *user);
    void  (*on_fps)(vk_app_t *app, uint32_t fps, void *user);
    /* Reversible binding only, before ACK, persistence and first paint. */
    bool  (*bind)(vk_app_t *app, void *user);
    /* Called even for failed binding. Dispatch is revoked, bytes are still
     * valid. Return only after all borrowers have released package and arena.
     * Delayed completions must own separate host storage and a generation. */
    void  (*unbind)(vk_app_t *app, void *user);
} vk_host_ops_t;

typedef struct {
    vk_host_device_info_t info;
    vk_host_ops_t         ops;
    void                 *user;
    uint8_t              *blob_buf;
    uint32_t              blob_cap;
    size_t                arena_min;
    const vk_draw_target_t *draw_target;
    const vk_host_cap_t  *caps;
    uint32_t              cap_count;
    void                 *cap_user;
    vk_device_catalog_t catalog;
    const vk_component_workspace_config_t *workspace; /* optional, borrowed */
    uint8_t *spare_buf; /* optional second, disjoint blob_cap-byte region */
} vk_host_config_t;

typedef enum {
    VK_HOST_FEED_OK   = 0,
    VK_HOST_FEED_EXIT = 1,
} vk_host_feed_result_t;

typedef struct {
    vk_app_t              app;
    vk_hmr_t              hmr;
    vk_host_device_info_t info;
    vk_host_ops_t         ops;
    void                 *user;
    uint8_t              *blob_buf;
    uint32_t              blob_cap;
    uint8_t              *arena;
    size_t                arena_size;
    size_t                arena_min;
    const vk_draw_target_t *draw_target;
    const vk_host_cap_t  *caps;
    uint32_t              cap_hashes[VK_HOST_CAP_MAX];
    uint32_t              cap_count;
    void                 *cap_user;
    const vk_component_workspace_config_t *workspace;
    bool                  mounted;
    bool                  dirty;
    bool                  diag_sent;
    bool                  want_persist;
    uint8_t              *spare_buf;
    vk_host_image_t       active;
    vk_host_image_t       pending;
    uint32_t              hmr_last_rx_ms;
    /* Simulated touch line accumulator */
    char                  sim_buf[48];
    size_t                sim_len;
    bool                  sim_active;
    /* FPS & dirty telemetry */
    uint32_t              fps_win_ms;
    uint32_t              fps_frames;
    uint32_t              fps_full_frames;
    uint32_t              fps_dirty_frames;
    uint32_t              dirty_rects_last;
    uint32_t              dirty_pixels_last;
    uint32_t              metric_fps_ms;
    uint32_t              metric_fps_frames;
    vk_device_catalog_t catalog;
    bool invalid_catalog;
} vk_host_t;

#define VK_HOST_INFO_ERROR "{\"error\":\"invalid or oversized device catalog\"}\n"
size_t vk_host_format_catalog(char *out, size_t capacity, const vk_host_device_info_t *info,
                              const vk_host_cap_t *caps, uint32_t count, vk_device_catalog_t catalog);

/** Static application target only. No transport, storage, telemetry or session fields. */
size_t vk_host_format_snapshot(char *out, size_t capacity, const vk_host_config_t *config);

/** Format a VKDP1 JSON device manifest line (terminated with '\n'). Returns length written. */
size_t vk_host_format_device_info(char *out, size_t out_cap,
                                  const vk_host_device_info_t *info,
                                  const vk_host_cap_t *caps, uint32_t cap_count);

/** Parse & dispatch a simulated touch line "T <D|M|U|C|W> <x> <y> [dy]" into vk_app_pointer(). */
bool vk_host_exec_sim_touch(vk_app_t *app, const char *line, uint32_t now_ms);

/** Initialize / tear down a portable ViewKiln MCU host session. */
void vk_host_init(vk_host_t *host, const vk_host_config_t *cfg);
void vk_host_deinit(vk_host_t *host);

/** Register/update capability table on an active host session. */
bool vk_host_set_caps(vk_host_t *host, const vk_host_cap_t *caps, uint32_t count, void *cap_user);

/** Discard partial control input and incomplete HMR on transport loss.
 * Serialize with feed/service. Keeps pending presentation and live bindings.
 * A single overwritten receive slot cannot restore the previous image. */
void vk_host_cancel_rx(vk_host_t *host);

/** Feed incoming transport bytes (VK_INFO, 'F', T sim-touch, HMR1/HMR2, 0x04 exit). */
vk_host_feed_result_t vk_host_feed(vk_host_t *host, const uint8_t *data, size_t len,
                                   uint32_t now_ms);

/* Transport/telemetry only. False while no UI is mounted. */
bool vk_host_service(vk_host_t *host, uint32_t now_ms);

/** Check HMR RX idle timeout, update 1 Hz live "fps" metric, and tick active animations. */
bool vk_host_tick(vk_host_t *host, uint32_t now_ms);

/** Finalize the first presentation before reuse of the previous slot.
 * Report a nonzero blit_status on failure. RAM ACK confirms binding only,
 * the following diagnostic confirms paint. Persistence waits for paint. */
void vk_host_account_frame(vk_host_t *host, bool full_frame,
                           uint32_t dirty_rects, uint32_t dirty_pixels,
                           int blit_status);

#ifdef __cplusplus
}
#endif

#endif /* VK_HOST_H */
