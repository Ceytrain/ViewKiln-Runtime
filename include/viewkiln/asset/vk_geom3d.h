/* Generated from protocol/schemas/uib1.json by vk abi --regen. */
#ifndef VK_GUI_GEOM3D_H
#define VK_GUI_GEOM3D_H

#include <stddef.h>
#include <stdint.h>

#define VK_GUI_MAX_NODES 4096

enum {
    VK_GUI_MOTION_BEZIER_Q27 = 49532,
    VK_GUI_MOTION_PAUSE_WHEN = 256,
    VK_GUI_MOTION_RUN_WHEN = 512,
    VK_GUI_MOTION_CANCEL_WHEN = 1024,
    VK_GUI_MOTION_INPUTS = 536870912,
    VK_GUI_MOTION_LINEAR_STOP = 1073741824,
    VK_GUI_MOTION_INPUT_BYTES = 12,
    VK_GUI_VIEWPORT_SWAP = 32768,
    VK_GUI_VIEWPORT_DIFFERENCE = 65535,
    VK_GUI_VIEWPORT_MOTION = 1073741824,
    VK_GUI_ASSET_GEOM3D = 7,
    VK_GUI_VIS_GEOM3D = 5,
    VK_GUI_GEOM3D_VERSION = 1,
    VK_GUI_GEOM3D_PHASE_VERSION = 2,
    VK_GUI_GEOM3D_UV_VERSION = 3,
    VK_GUI_GEOM3D_SPAN_VERSION = 4,
    VK_GUI_GEOM3D_PASS_VERSION = 5,
    VK_GUI_GEOM3D_TILE_SIDE = 4,
    VK_GUI_GEOM3D_MAX_BLUR = 12,
    VK_GUI_GEOM3D_COORD_SHIFT = 14,
    VK_GUI_GEOM3D_POINT = 0,
    VK_GUI_GEOM3D_LINE = 1,
    VK_GUI_GEOM3D_TRIANGLE = 2,
    VK_GUI_GEOM3D_SPHERE = 3,
    VK_GUI_GEOM3D_POINT_RUN = 4,
    VK_GUI_ANCHOR_3D_OFFSET_X = 1,
    VK_GUI_ANCHOR_3D_OFFSET_Y = 2,
    VK_GUI_ANCHOR_3D_OPACITY = 4,
    VK_GUI_NODE_FLAG_TEXT_INTRINSIC = 524288,
    VK_GUI_NODE_FLAG_REFLOW_CENTER = 1048576,
    VK_GUI_NODE_FLAG_REFLOW_END = 2097152,
    VK_GUI_REFLOW_ALIGNED_VERSION = 65536,
};

typedef struct {
    uint16_t min_w;
    uint16_t max_w;
    uint16_t min_h;
    uint16_t max_h;
} vk_gui_viewport_header_t;
typedef char vk_gui_viewport_header_t_size[(sizeof(vk_gui_viewport_header_t) == 8) ? 1 : -1];
typedef char vk_gui_viewport_header_t_min_w_offset[(offsetof(vk_gui_viewport_header_t, min_w) == 0) ? 1 : -1];
typedef char vk_gui_viewport_header_t_max_w_offset[(offsetof(vk_gui_viewport_header_t, max_w) == 2) ? 1 : -1];
typedef char vk_gui_viewport_header_t_min_h_offset[(offsetof(vk_gui_viewport_header_t, min_h) == 4) ? 1 : -1];
typedef char vk_gui_viewport_header_t_max_h_offset[(offsetof(vk_gui_viewport_header_t, max_h) == 6) ? 1 : -1];

typedef struct {
    uint16_t end_width;
    uint16_t count;
} vk_gui_viewport_band_t;
typedef char vk_gui_viewport_band_t_size[(sizeof(vk_gui_viewport_band_t) == 4) ? 1 : -1];
typedef char vk_gui_viewport_band_t_end_width_offset[(offsetof(vk_gui_viewport_band_t, end_width) == 0) ? 1 : -1];
typedef char vk_gui_viewport_band_t_count_offset[(offsetof(vk_gui_viewport_band_t, count) == 2) ? 1 : -1];

typedef struct {
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
    uint16_t first;
    uint16_t count;
} vk_gui_layout_box_t;
typedef char vk_gui_layout_box_t_size[(sizeof(vk_gui_layout_box_t) == 12) ? 1 : -1];
typedef char vk_gui_layout_box_t_x_offset[(offsetof(vk_gui_layout_box_t, x) == 0) ? 1 : -1];
typedef char vk_gui_layout_box_t_y_offset[(offsetof(vk_gui_layout_box_t, y) == 2) ? 1 : -1];
typedef char vk_gui_layout_box_t_w_offset[(offsetof(vk_gui_layout_box_t, w) == 4) ? 1 : -1];
typedef char vk_gui_layout_box_t_h_offset[(offsetof(vk_gui_layout_box_t, h) == 6) ? 1 : -1];
typedef char vk_gui_layout_box_t_first_offset[(offsetof(vk_gui_layout_box_t, first) == 8) ? 1 : -1];
typedef char vk_gui_layout_box_t_count_offset[(offsetof(vk_gui_layout_box_t, count) == 10) ? 1 : -1];

typedef struct {
    uint16_t node;
    uint16_t end_width;
    uint16_t first;
    uint16_t count;
} vk_gui_viewport_choice_t;
typedef char vk_gui_viewport_choice_t_size[(sizeof(vk_gui_viewport_choice_t) == 8) ? 1 : -1];
typedef char vk_gui_viewport_choice_t_node_offset[(offsetof(vk_gui_viewport_choice_t, node) == 0) ? 1 : -1];
typedef char vk_gui_viewport_choice_t_end_width_offset[(offsetof(vk_gui_viewport_choice_t, end_width) == 2) ? 1 : -1];
typedef char vk_gui_viewport_choice_t_first_offset[(offsetof(vk_gui_viewport_choice_t, first) == 4) ? 1 : -1];
typedef char vk_gui_viewport_choice_t_count_offset[(offsetof(vk_gui_viewport_choice_t, count) == 6) ? 1 : -1];

typedef struct {
    uint16_t slot;
    uint16_t end;
    int16_t base;
    int16_t step;
    uint16_t divisor;
    uint16_t phase;
} vk_gui_viewport_rule_t;
typedef char vk_gui_viewport_rule_t_size[(sizeof(vk_gui_viewport_rule_t) == 12) ? 1 : -1];
typedef char vk_gui_viewport_rule_t_slot_offset[(offsetof(vk_gui_viewport_rule_t, slot) == 0) ? 1 : -1];
typedef char vk_gui_viewport_rule_t_end_offset[(offsetof(vk_gui_viewport_rule_t, end) == 2) ? 1 : -1];
typedef char vk_gui_viewport_rule_t_base_offset[(offsetof(vk_gui_viewport_rule_t, base) == 4) ? 1 : -1];
typedef char vk_gui_viewport_rule_t_step_offset[(offsetof(vk_gui_viewport_rule_t, step) == 6) ? 1 : -1];
typedef char vk_gui_viewport_rule_t_divisor_offset[(offsetof(vk_gui_viewport_rule_t, divisor) == 8) ? 1 : -1];
typedef char vk_gui_viewport_rule_t_phase_offset[(offsetof(vk_gui_viewport_rule_t, phase) == 10) ? 1 : -1];

typedef struct {
    uint16_t version;
    uint16_t vertex_count;
    uint16_t primitive_count;
    uint16_t palette_count;
    uint16_t anchor_count;
    uint16_t phase_count;
} vk_gui_geom3d_header_t;
typedef char vk_gui_geom3d_header_t_size[(sizeof(vk_gui_geom3d_header_t) == 12) ? 1 : -1];
typedef char vk_gui_geom3d_header_t_version_offset[(offsetof(vk_gui_geom3d_header_t, version) == 0) ? 1 : -1];
typedef char vk_gui_geom3d_header_t_vertex_count_offset[(offsetof(vk_gui_geom3d_header_t, vertex_count) == 2) ? 1 : -1];
typedef char vk_gui_geom3d_header_t_primitive_count_offset[(offsetof(vk_gui_geom3d_header_t, primitive_count) == 4) ? 1 : -1];
typedef char vk_gui_geom3d_header_t_palette_count_offset[(offsetof(vk_gui_geom3d_header_t, palette_count) == 6) ? 1 : -1];
typedef char vk_gui_geom3d_header_t_anchor_count_offset[(offsetof(vk_gui_geom3d_header_t, anchor_count) == 8) ? 1 : -1];
typedef char vk_gui_geom3d_header_t_phase_count_offset[(offsetof(vk_gui_geom3d_header_t, phase_count) == 10) ? 1 : -1];

typedef struct {
    int8_t dx;
    int8_t dy;
    uint8_t opacity;
    uint8_t blur;
} vk_gui_anchor_pose_t;
typedef char vk_gui_anchor_pose_t_size[(sizeof(vk_gui_anchor_pose_t) == 4) ? 1 : -1];
typedef char vk_gui_anchor_pose_t_dx_offset[(offsetof(vk_gui_anchor_pose_t, dx) == 0) ? 1 : -1];
typedef char vk_gui_anchor_pose_t_dy_offset[(offsetof(vk_gui_anchor_pose_t, dy) == 1) ? 1 : -1];
typedef char vk_gui_anchor_pose_t_opacity_offset[(offsetof(vk_gui_anchor_pose_t, opacity) == 2) ? 1 : -1];
typedef char vk_gui_anchor_pose_t_blur_offset[(offsetof(vk_gui_anchor_pose_t, blur) == 3) ? 1 : -1];

typedef struct {
    uint16_t width;
    uint16_t height;
    uint16_t tiles;
    uint16_t filters;
    uint16_t views;
    uint16_t scale;
} vk_gui_pass_grid_t;
typedef char vk_gui_pass_grid_t_size[(sizeof(vk_gui_pass_grid_t) == 12) ? 1 : -1];
typedef char vk_gui_pass_grid_t_width_offset[(offsetof(vk_gui_pass_grid_t, width) == 0) ? 1 : -1];
typedef char vk_gui_pass_grid_t_height_offset[(offsetof(vk_gui_pass_grid_t, height) == 2) ? 1 : -1];
typedef char vk_gui_pass_grid_t_tiles_offset[(offsetof(vk_gui_pass_grid_t, tiles) == 4) ? 1 : -1];
typedef char vk_gui_pass_grid_t_filters_offset[(offsetof(vk_gui_pass_grid_t, filters) == 6) ? 1 : -1];
typedef char vk_gui_pass_grid_t_views_offset[(offsetof(vk_gui_pass_grid_t, views) == 8) ? 1 : -1];
typedef char vk_gui_pass_grid_t_scale_offset[(offsetof(vk_gui_pass_grid_t, scale) == 10) ? 1 : -1];

typedef struct {
    uint16_t x;
    uint16_t y;
    uint16_t count;
    uint16_t color_index;
} vk_gui_color_span_t;
typedef char vk_gui_color_span_t_size[(sizeof(vk_gui_color_span_t) == 8) ? 1 : -1];
typedef char vk_gui_color_span_t_x_offset[(offsetof(vk_gui_color_span_t, x) == 0) ? 1 : -1];
typedef char vk_gui_color_span_t_y_offset[(offsetof(vk_gui_color_span_t, y) == 2) ? 1 : -1];
typedef char vk_gui_color_span_t_count_offset[(offsetof(vk_gui_color_span_t, count) == 4) ? 1 : -1];
typedef char vk_gui_color_span_t_color_index_offset[(offsetof(vk_gui_color_span_t, color_index) == 6) ? 1 : -1];

typedef struct {
    uint16_t width;
    uint16_t height;
    uint16_t span_count;
    uint16_t sample_count;
} vk_gui_uv_surface_t;
typedef char vk_gui_uv_surface_t_size[(sizeof(vk_gui_uv_surface_t) == 8) ? 1 : -1];
typedef char vk_gui_uv_surface_t_width_offset[(offsetof(vk_gui_uv_surface_t, width) == 0) ? 1 : -1];
typedef char vk_gui_uv_surface_t_height_offset[(offsetof(vk_gui_uv_surface_t, height) == 2) ? 1 : -1];
typedef char vk_gui_uv_surface_t_span_count_offset[(offsetof(vk_gui_uv_surface_t, span_count) == 4) ? 1 : -1];
typedef char vk_gui_uv_surface_t_sample_count_offset[(offsetof(vk_gui_uv_surface_t, sample_count) == 6) ? 1 : -1];

typedef struct {
    uint16_t x;
    uint16_t y;
    uint16_t count;
} vk_gui_uv_span_t;
typedef char vk_gui_uv_span_t_size[(sizeof(vk_gui_uv_span_t) == 6) ? 1 : -1];
typedef char vk_gui_uv_span_t_x_offset[(offsetof(vk_gui_uv_span_t, x) == 0) ? 1 : -1];
typedef char vk_gui_uv_span_t_y_offset[(offsetof(vk_gui_uv_span_t, y) == 2) ? 1 : -1];
typedef char vk_gui_uv_span_t_count_offset[(offsetof(vk_gui_uv_span_t, count) == 4) ? 1 : -1];

typedef struct {
    uint16_t u;
    uint8_t v;
    uint8_t coverage;
} vk_gui_uv_sample_t;
typedef char vk_gui_uv_sample_t_size[(sizeof(vk_gui_uv_sample_t) == 4) ? 1 : -1];
typedef char vk_gui_uv_sample_t_u_offset[(offsetof(vk_gui_uv_sample_t, u) == 0) ? 1 : -1];
typedef char vk_gui_uv_sample_t_v_offset[(offsetof(vk_gui_uv_sample_t, v) == 2) ? 1 : -1];
typedef char vk_gui_uv_sample_t_coverage_offset[(offsetof(vk_gui_uv_sample_t, coverage) == 3) ? 1 : -1];

typedef struct {
    int16_t x;
    int16_t y;
    int16_t z;
} vk_gui_geom3d_vertex_t;
typedef char vk_gui_geom3d_vertex_t_size[(sizeof(vk_gui_geom3d_vertex_t) == 6) ? 1 : -1];
typedef char vk_gui_geom3d_vertex_t_x_offset[(offsetof(vk_gui_geom3d_vertex_t, x) == 0) ? 1 : -1];
typedef char vk_gui_geom3d_vertex_t_y_offset[(offsetof(vk_gui_geom3d_vertex_t, y) == 2) ? 1 : -1];
typedef char vk_gui_geom3d_vertex_t_z_offset[(offsetof(vk_gui_geom3d_vertex_t, z) == 4) ? 1 : -1];

typedef struct {
    uint8_t kind;
    uint8_t color_index;
    uint16_t a;
    uint16_t b;
    uint16_t c;
    uint16_t size;
    uint8_t highlight;
    uint8_t shadow;
} vk_gui_geom3d_primitive_t;
typedef char vk_gui_geom3d_primitive_t_size[(sizeof(vk_gui_geom3d_primitive_t) == 12) ? 1 : -1];
typedef char vk_gui_geom3d_primitive_t_kind_offset[(offsetof(vk_gui_geom3d_primitive_t, kind) == 0) ? 1 : -1];
typedef char vk_gui_geom3d_primitive_t_color_index_offset[(offsetof(vk_gui_geom3d_primitive_t, color_index) == 1) ? 1 : -1];
typedef char vk_gui_geom3d_primitive_t_a_offset[(offsetof(vk_gui_geom3d_primitive_t, a) == 2) ? 1 : -1];
typedef char vk_gui_geom3d_primitive_t_b_offset[(offsetof(vk_gui_geom3d_primitive_t, b) == 4) ? 1 : -1];
typedef char vk_gui_geom3d_primitive_t_c_offset[(offsetof(vk_gui_geom3d_primitive_t, c) == 6) ? 1 : -1];
typedef char vk_gui_geom3d_primitive_t_size_offset[(offsetof(vk_gui_geom3d_primitive_t, size) == 8) ? 1 : -1];
typedef char vk_gui_geom3d_primitive_t_highlight_offset[(offsetof(vk_gui_geom3d_primitive_t, highlight) == 10) ? 1 : -1];
typedef char vk_gui_geom3d_primitive_t_shadow_offset[(offsetof(vk_gui_geom3d_primitive_t, shadow) == 11) ? 1 : -1];

typedef struct {
    uint16_t node_delta;
    int16_t x;
    int16_t y;
    int16_t z;
    uint16_t flags;
} vk_gui_anchor_3d_t;
typedef char vk_gui_anchor_3d_t_size[(sizeof(vk_gui_anchor_3d_t) == 10) ? 1 : -1];
typedef char vk_gui_anchor_3d_t_node_delta_offset[(offsetof(vk_gui_anchor_3d_t, node_delta) == 0) ? 1 : -1];
typedef char vk_gui_anchor_3d_t_x_offset[(offsetof(vk_gui_anchor_3d_t, x) == 2) ? 1 : -1];
typedef char vk_gui_anchor_3d_t_y_offset[(offsetof(vk_gui_anchor_3d_t, y) == 4) ? 1 : -1];
typedef char vk_gui_anchor_3d_t_z_offset[(offsetof(vk_gui_anchor_3d_t, z) == 6) ? 1 : -1];
typedef char vk_gui_anchor_3d_t_flags_offset[(offsetof(vk_gui_anchor_3d_t, flags) == 8) ? 1 : -1];

#endif
