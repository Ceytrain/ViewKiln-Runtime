#ifndef VK_HOST_WASM_H
#define VK_HOST_WASM_H

#include <stdint.h>
#include "viewkiln/core/vk_core.h"

struct vk_component_policy;

typedef struct {

    void (*reset)(void);

    void (*data)(struct vk_component_policy *policy);

    void (*route)(struct vk_component_policy *policy, uint32_t uid);
} vk_host_wasm_app_t;

void vk_host_wasm_set_app(const vk_host_wasm_app_t *app);

int      vk_host_wasm_is_bundle(void);
/* Advance by real elapsed ms. tick reports immediate activity or pending
 * damage. active includes sleeping timers for hosts gating their clock.
 * Use needs_paint to decide whether to render. */
int      vk_host_wasm_tick(uint32_t dt_ms);
int      vk_host_wasm_active(void);
int      vk_host_wasm_dispatch(uint32_t uid, uint32_t event_id);
uint32_t vk_host_wasm_last_signal(void);
int32_t  vk_host_wasm_last_signal_value(void);

int      vk_host_wasm_set_prop(uint32_t uid, uint32_t prop_id, int32_t value);
int      vk_host_wasm_preview_prop(uint32_t node, uint32_t prop_id, int32_t value);
int      vk_host_wasm_preview_hidden(uint32_t node, int hidden);
int      vk_host_wasm_set_shadow_color(uint32_t uid, uint32_t rgba);
int      vk_host_wasm_animate(uint32_t uid, uint32_t prop_id, int32_t target, uint32_t duration_ms);
int      vk_host_wasm_set_state(uint32_t uid, uint32_t state_id, int on);
uint32_t vk_host_wasm_ram_bytes(void);

uint32_t vk_host_wasm_key(uint32_t key, uint32_t mods);
int      vk_host_wasm_encoder(int32_t dy);
int      vk_host_wasm_set_range(uint32_t uid, int32_t value);
int32_t  vk_host_wasm_get_range(uint32_t uid);
uint32_t vk_host_wasm_last_range_uid(void);
int32_t  vk_host_wasm_last_range_value(void);
uint32_t vk_host_wasm_range_seq(void);

int      vk_host_wasm_text_input(uint32_t codepoint);
int      vk_host_wasm_text_paste(const char *utf8);
int      vk_host_wasm_set_input_text(uint32_t uid, const char *utf8);
const char *vk_host_wasm_get_input_text(uint32_t uid);
int      vk_host_wasm_text_edit_focused(void);

int      vk_host_wasm_needs_paint(void);
/* Convert selected rows and return the base of the RGBA buffer. */
uint8_t *vk_host_wasm_rgba_rows(uint32_t first, uint32_t rows);
int      vk_host_wasm_dirty_full(void);
uint32_t vk_host_wasm_dirty_count(void);
int32_t  vk_host_wasm_dirty_x(uint32_t index);
int32_t  vk_host_wasm_dirty_y(uint32_t index);
int32_t  vk_host_wasm_dirty_w(uint32_t index);
int32_t  vk_host_wasm_dirty_h(uint32_t index);
uint32_t vk_host_wasm_color_format(void);
int      vk_host_wasm_chart_push(uint32_t uid, int32_t sample);

#endif /* VK_HOST_WASM_H */
