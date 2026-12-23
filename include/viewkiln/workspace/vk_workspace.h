#ifndef VK_COMPONENT_WORKSPACE_H
#define VK_COMPONENT_WORKSPACE_H

/* Fixed images may omit behavior execution. Reject VKB rather than suppressing actions. */
#ifndef VK_ENABLE_VM
#define VK_ENABLE_VM 1
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "viewkiln/motion/vk_animator.h"
#include "viewkiln/vm/vk_behavior.h"
#include "viewkiln/render/vk_paint.h"
#include "viewkiln/interaction/vk_range.h"
#include "viewkiln/interaction/vk_text_edit.h"
#include "viewkiln/interaction/vk_chart.h"
#include "viewkiln/interaction/vk_state.h"

/* Keep automatic damage planning when requesting other host reserves. */
#define VK_REPAINT_AUTO UINT32_MAX

/* Workspace planning and arena binding. */
typedef struct {
    uint32_t extra_overrides;  /* Extra property slots */
    uint32_t repaint_capacity; /* VK_REPAINT_AUTO selects the derived capacity. */
    uint32_t extra_paint;      /* Extra paint entries */
    uint32_t extra_tracks;     /* Extra concurrent animation tracks */
    uint32_t extra_values;     /* Extra value bindings */
    uint32_t extra_dyn_nodes;  /* Dynamic node reserve */
    uint32_t extra_overlays;   /* Extra overlay slots */
    uint32_t extra_timers;     /* Extra timer slots */
    uint32_t extra_assets;     /* image replacements outside the package */
    uint32_t extra_text_slots; /* only for slots created outside the compiled tree */
    uint32_t extra_glyphs;     /* shared by those extra slots */
} vk_component_workspace_config_t;

/* Planned capacities and bytes including alignment */
typedef struct {
    uint32_t state_capacity;
    uint32_t text_capacity;
    uint32_t dyn_glyph_capacity;
    uint32_t dyn_node_capacity;
    uint32_t scroll_capacity;
    uint32_t value_capacity;
    uint32_t override_capacity;
    uint32_t repaint_capacity;
    uint32_t paint_capacity;
    uint32_t anim_track_capacity;
    uint32_t anim_binding_capacity;
    uint32_t behavior_state_capacity;
    uint32_t behavior_node_capacity;
    uint32_t range_capacity;
    uint32_t text_edit_capacity;
    uint32_t text_bytes, text_scratch_bytes;
    uint32_t overlay_capacity;
    uint32_t timer_capacity;
    uint32_t chart_capacity;
    uint32_t chart_sample_capacity;
#if VK_ENABLE_SERIES
    uint32_t series_count, sample_count;
#endif
    uint32_t asset_capacity;
    uint32_t layout_bytes;
    size_t   total_bytes;
} vk_component_workspace_plan_t;

/* Apply host extensions once to a compiler plan. Uses target sizes and alignment. */
bool vk_component_workspace_finish(vk_component_workspace_plan_t *plan,
                                   const vk_component_workspace_config_t *cfg);

/* Slices of one caller-owned arena */
typedef struct {
    vk_component_policy_storage_t policy;
    vk_component_paint_entry_t   *paint_entries;
    uint32_t                      paint_capacity;
    vk_component_track_t         *anim_tracks;
    uint32_t                      anim_track_capacity;
    vk_component_binding_state_t *anim_bindings;
    uint32_t                      anim_binding_capacity;
    int32_t                      *behavior_states;
    uint32_t                      behavior_state_capacity;
    vk_gui_node_ref_t            *behavior_nodes;
    uint32_t                      behavior_node_capacity;
    vk_component_range_t         *ranges;
    uint32_t                      range_capacity;
    vk_component_text_edit_t     *text_edits;
    uint32_t                      text_edit_capacity;
    vk_component_chart_t         *charts;
    uint32_t                      chart_capacity;
    int16_t                      *chart_samples;
    uint32_t                      chart_sample_capacity;
#if VK_ENABLE_SERIES
    vk_series_t *series;
    vk_sample_t *samples;
    uint32_t series_count;
#endif
    size_t                        used_bytes;
} vk_component_workspace_slices_t;

/* Calculate storage before binding */
bool vk_component_workspace_measure(const uint8_t *uib, uint32_t uib_size,
                                    const uint8_t *vkb, uint32_t vkb_size,
                                    const uint8_t *vka, uint32_t vka_size,
                                    const vk_component_workspace_config_t *cfg,
                                    vk_component_workspace_plan_t *out);

/* Bind caller-owned storage */
bool vk_component_workspace_measure_ex(const uint8_t *uib, uint32_t uib_size,
                                       const uint8_t *vkb, uint32_t vkb_size,
                                       const uint8_t *vka, uint32_t vka_size,
                                       const uint8_t *vkc, uint32_t vkc_size,
                                       const vk_component_workspace_config_t *cfg,
                                       vk_component_workspace_plan_t *out);

/* Workspace views */
bool vk_component_workspace_measure_bundle(const uint8_t *vkp, uint32_t vkp_size,
                                           const vk_component_workspace_config_t *cfg,
                                           vk_component_workspace_plan_t *out);

/* Workspace lifecycle */
bool vk_component_workspace_layout(void *arena, size_t arena_size,
                                   const vk_component_workspace_plan_t *plan,
                                   vk_component_workspace_slices_t *out);

#endif
