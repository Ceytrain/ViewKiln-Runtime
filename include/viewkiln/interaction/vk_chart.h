#ifndef VK_COMPONENT_CHART_H
#define VK_COMPONENT_CHART_H

#include <stdbool.h>
#include <stdint.h>
#include "viewkiln/core/vk_core.h"
#include "viewkiln/core/vk_series.h"
#include "viewkiln/asset/vk_controls_blob.h"
#include "viewkiln/backend/vk_backend_draw.h"

enum {
    VK_CHART_MODE_LINE = 0u,
    VK_CHART_MODE_AREA = 1u,
    VK_CHART_MODE_BAR  = 2u,
};

typedef struct {
    uint32_t node;
    uint32_t uid;
    int16_t *samples;
    uint32_t capacity;
    uint32_t count;
    uint32_t head;
    int32_t  min_val;
    int32_t  max_val;
    uint8_t  mode;
    uint8_t  line_w;
    bool     autoscale;
#if VK_ENABLE_SERIES
    const vk_series_t *series; /* Shared, read-only. Legacy buffers remain private. */
#endif
} vk_component_chart_t;

typedef struct {
    vk_gui_ctx_t         *gui;
    vk_component_chart_t *items;
    uint32_t              count;
    uint32_t              capacity;
} vk_component_chart_pool_t;

bool vk_component_chart_pool_init(vk_component_chart_pool_t *pool,
                                  vk_gui_ctx_t *gui,
                                  vk_component_chart_t *items, uint32_t item_capacity,
                                  int16_t *sample_buf, uint32_t sample_capacity,
                                  const uint8_t *vkc, uint32_t vkc_size);

void vk_component_chart_pool_deinit(vk_component_chart_pool_t *pool);

bool vk_component_chart_push(vk_component_chart_pool_t *pool, uint32_t uid, int16_t sample);

bool vk_component_chart_set_samples(vk_component_chart_pool_t *pool, uint32_t uid,
                                    const int16_t *samples, uint32_t count);

uint8_t vk_component_chart_paint_node(const vk_component_chart_pool_t *pool, uint32_t node,
                                      const vk_gui_node_geometry_t *geom,
                                      const vk_gui_visual_t *visual,
                                      const vk_draw_target_t *target);

#endif /* VK_COMPONENT_CHART_H */
