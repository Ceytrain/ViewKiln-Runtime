#ifndef VK_HOST_NATIVE_H
#define VK_HOST_NATIVE_H

#include <stdint.h>
#include <stdio.h>
#include "viewkiln/backend/vk_backend_platform.h"
#include "viewkiln/interaction/vk_state.h"

/* Native preview owns the workspace until deinit. */
typedef struct {
    vk_component_policy_t policy;
    void *arena;
} vk_host_native_storage_t;

void vk_host_native_policy_deinit(vk_host_native_storage_t *store);

vk_gui_err_t vk_host_native_policy_init(vk_gui_ctx_t *ctx, vk_host_native_storage_t *store,
                                        const uint8_t *blob, uint32_t size);

typedef void (*vk_gui_route_fn)(vk_component_policy_t *policy, uint32_t uid);

/* Replay semicolon-separated input tokens in order. */
void vk_host_native_replay_events(vk_component_policy_t *policy, const char *events, vk_gui_route_fn route);

void vk_host_native_apply_values(vk_component_policy_t *policy, const char *spec);

uint8_t *vk_host_native_bmp_encode(const uint16_t *fb, int32_t w, int32_t h, uint32_t *out_len);

int vk_host_native_save_bmp(const char *path, const uint16_t *fb, int32_t w, int32_t h);

char *vk_host_native_read_line(FILE *f);

int vk_host_native_serve(vk_platform_t *plat, const uint8_t *blob, uint32_t size, bool touch,
                  void (*apply_data)(vk_component_policy_t *), vk_gui_route_fn route);

int vk_host_native_listen_hmr(vk_platform_t *plat, vk_component_policy_t *policy,
                              int port, const char *shot_path);

#endif /* VK_HOST_NATIVE_H */
