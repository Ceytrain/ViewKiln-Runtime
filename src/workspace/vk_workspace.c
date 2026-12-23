#include <string.h>
#include "viewkiln/asset/vk_bundle.h"
#include "viewkiln/asset/vk_controls_blob.h"
#include "viewkiln/workspace/vk_workspace.h"
#include "viewkiln/interaction/vk_effects.h"

enum {
    VK_WS_ALIGN = 8u
};

static uint32_t vk_ws_read32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool vk_ws_add_u32(uint32_t a, uint32_t b, uint32_t *out)
{
    uint64_t sum = (uint64_t)a + (uint64_t)b;
    if(sum > UINT32_MAX) return false;
    *out = (uint32_t)sum;
    return true;
}

static bool vk_ws_bitset_test_and_set(uint32_t *bits, uint32_t idx)
{
    uint32_t word = idx >> 5;
    uint32_t mask = UINT32_C(1) << (idx & 31u);
    bool was_set = (bits[word] & mask) != 0u;
    bits[word] |= mask;
    return !was_set;
}

static bool vk_ws_step(uint8_t *base, uint64_t *cursor, uint32_t count,
                       size_t elem_size, void **out_ptr)
{
    if(count == 0u) {
        if(out_ptr != NULL) *out_ptr = NULL;
        return true;
    }
    if(elem_size == 0u) return false;

    uint64_t pos = *cursor;
    uint64_t rem = pos & ((uint64_t)VK_WS_ALIGN - 1u);
    if(rem != 0u) {
        uint64_t pad = (uint64_t)VK_WS_ALIGN - rem;
        if(pos > UINT64_MAX - pad) return false;
        pos += pad;
    }

    uint64_t esize = (uint64_t)elem_size;
    if((uint64_t)count > UINT64_MAX / esize) return false;
    uint64_t bytes = (uint64_t)count * esize;
    if(pos > (uint64_t)SIZE_MAX || bytes > (uint64_t)SIZE_MAX - pos) return false;

    if(out_ptr != NULL) {
        *out_ptr = base != NULL ? (void *)(base + (size_t)pos) : NULL;
    }
    *cursor = pos + bytes;
    return true;
}

static bool vk_ws_compute_slices(uint8_t *base, const vk_component_workspace_plan_t *plan,
                                 vk_component_workspace_slices_t *out, size_t *out_bytes)
{
    uint64_t cursor = 0u;
    void *p_anim_tracks = NULL;
    void *p_paint = NULL;
    void *p_overrides = NULL;
    void *p_dyn = NULL;
    void *p_dyn_glyphs = NULL;
    void *p_scroll = NULL;
    void *p_values = NULL;
    void *p_repaint = NULL;
    void *p_b_nodes = NULL;
    void *p_b_states = NULL;
    void *p_anim_bindings = NULL;
    void *p_dyn_nodes = NULL;
    void *p_ranges = NULL;
    void *p_text_edits = NULL, *p_text_pool = NULL, *p_scratch = NULL;
    void *p_overlays = NULL;
    void *p_timers = NULL;
    void *p_charts = NULL;
    void *p_chart_samples = NULL;
#if VK_ENABLE_SERIES
    void *series = NULL, *samples = NULL;
    if(plan->series_count > 32 || plan->sample_count > plan->series_count * 1024u) return false;
#endif
    void *p_asset_overrides = NULL;
    void *p_layout = NULL;
    void *p_state = NULL;
    uint32_t asset_ov_cap = plan->asset_capacity;

    if(plan->state_capacity == 0u || asset_ov_cap > VK_GUI_MAX_NODES ||
       plan->state_capacity > VK_GUI_MAX_NODES ||
       plan->text_capacity > VK_GUI_MAX_NODES ||
       plan->dyn_node_capacity > VK_GUI_MAX_NODES ||
       plan->scroll_capacity > VK_GUI_MAX_NODES ||
       plan->value_capacity > VK_GUI_MAX_NODES ||
       plan->override_capacity > VK_GUI_MAX_NODES ||
       plan->repaint_capacity > VK_GUI_MAX_NODES ||
       plan->range_capacity > VK_GUI_MAX_NODES ||
       plan->text_edit_capacity > VK_GUI_MAX_NODES ||
       plan->overlay_capacity > VK_GUI_MAX_NODES ||
       plan->timer_capacity > VK_GUI_MAX_NODES ||
       plan->chart_capacity > VK_GUI_MAX_NODES ||
       plan->chart_sample_capacity > (uint32_t)VK_GUI_MAX_NODES * 1024u)
        return false;

    if(!vk_ws_step(base, &cursor, plan->layout_bytes, 1, &p_layout) ||
       !vk_ws_step(base, &cursor, plan->anim_track_capacity, sizeof(vk_component_track_t), &p_anim_tracks) ||
       !vk_ws_step(base, &cursor, plan->paint_capacity, sizeof(vk_component_paint_entry_t), &p_paint) ||
       !vk_ws_step(base, &cursor, plan->override_capacity, sizeof(vk_gui_node_override_t), &p_overrides) ||
       !vk_ws_step(base, &cursor, plan->text_capacity, sizeof(vk_gui_dyn_t), &p_dyn) ||
       !vk_ws_step(base, &cursor, plan->dyn_glyph_capacity, sizeof(vk_gui_dyn_glyph_t), &p_dyn_glyphs) ||
       !vk_ws_step(base, &cursor, plan->scroll_capacity, sizeof(vk_component_scroll_t), &p_scroll) ||
       !vk_ws_step(base, &cursor, plan->value_capacity, sizeof(vk_component_value_t), &p_values) ||
       !vk_ws_step(base, &cursor, plan->repaint_capacity, sizeof(vk_gui_rect_t), &p_repaint) ||
       !vk_ws_step(base, &cursor, plan->behavior_node_capacity, sizeof(vk_gui_node_ref_t), &p_b_nodes) ||
       !vk_ws_step(base, &cursor, plan->behavior_state_capacity, sizeof(int32_t), &p_b_states) ||
       !vk_ws_step(base, &cursor, plan->anim_binding_capacity, sizeof(vk_component_binding_state_t), &p_anim_bindings) ||
       !vk_ws_step(base, &cursor, plan->dyn_node_capacity, sizeof(vk_gui_dyn_node_t), &p_dyn_nodes) ||
       !vk_ws_step(base, &cursor, plan->range_capacity, sizeof(vk_component_range_t), &p_ranges) ||
       !vk_ws_step(base, &cursor, plan->text_edit_capacity, sizeof(vk_component_text_edit_t), &p_text_edits) ||
       !vk_ws_step(base, &cursor, plan->text_bytes, sizeof(uint8_t), &p_text_pool) ||
       !vk_ws_step(base, &cursor, plan->text_scratch_bytes, sizeof(uint8_t), &p_scratch) ||
       !vk_ws_step(base, &cursor, plan->overlay_capacity, sizeof(vk_component_overlay_t), &p_overlays) ||
       !vk_ws_step(base, &cursor, plan->timer_capacity, sizeof(vk_component_timer_t), &p_timers) ||
#if VK_ENABLE_SERIES
       !vk_ws_step(base, &cursor, plan->series_count, sizeof(vk_series_t), &series) ||
       !vk_ws_step(base, &cursor, plan->sample_count, sizeof(vk_sample_t), &samples) ||
#endif
       !vk_ws_step(base, &cursor, plan->chart_capacity, sizeof(vk_component_chart_t), &p_charts) ||
       !vk_ws_step(base, &cursor, plan->chart_sample_capacity, sizeof(int16_t), &p_chart_samples) ||
       !vk_ws_step(base, &cursor, asset_ov_cap, sizeof(vk_gui_asset_override_t), &p_asset_overrides) ||
       !vk_ws_step(base, &cursor, plan->state_capacity, sizeof(uint8_t), &p_state))
        return false;

    if(cursor > (uint64_t)SIZE_MAX) return false;
    *out_bytes = (size_t)cursor;

    if(out != NULL) {
        memset(out, 0, sizeof(*out));
        out->policy.layout.memory = p_layout;
        out->policy.layout.bytes = plan->layout_bytes;
        out->policy.state = (uint8_t *)p_state;
        out->policy.state_capacity = plan->state_capacity;
        out->policy.text = (vk_gui_dyn_t *)p_dyn;
        out->policy.text_capacity = plan->text_capacity;
        out->policy.dyn_glyphs = (vk_gui_dyn_glyph_t *)p_dyn_glyphs;
        out->policy.dyn_glyph_capacity = plan->dyn_glyph_capacity;
        out->policy.dyn_nodes = (vk_gui_dyn_node_t *)p_dyn_nodes;
        out->policy.dyn_node_capacity = plan->dyn_node_capacity;
        out->policy.scroll = (vk_component_scroll_t *)p_scroll;
        out->policy.scroll_capacity = plan->scroll_capacity;
        out->policy.values = (vk_component_value_t *)p_values;
        out->policy.value_capacity = plan->value_capacity;
        out->policy.overrides = (vk_gui_node_override_t *)p_overrides;
        out->policy.override_capacity = plan->override_capacity;
        out->policy.repaint = (vk_gui_rect_t *)p_repaint;
        out->policy.repaint_capacity = plan->repaint_capacity;
        out->policy.overlays = (vk_component_overlay_t *)p_overlays;
        out->policy.overlay_capacity = plan->overlay_capacity;
        out->policy.timers = (vk_component_timer_t *)p_timers;
        out->policy.timer_capacity = plan->timer_capacity;
        out->policy.asset_overrides = (vk_gui_asset_override_t *)p_asset_overrides;
        out->policy.asset_override_capacity = asset_ov_cap;

        out->paint_entries = (vk_component_paint_entry_t *)p_paint;
        out->paint_capacity = plan->paint_capacity;
        out->anim_tracks = (vk_component_track_t *)p_anim_tracks;
        out->anim_track_capacity = plan->anim_track_capacity;
        out->anim_bindings = (vk_component_binding_state_t *)p_anim_bindings;
        out->anim_binding_capacity = plan->anim_binding_capacity;
        out->behavior_states = (int32_t *)p_b_states;
        out->behavior_state_capacity = plan->behavior_state_capacity;
        out->behavior_nodes = (vk_gui_node_ref_t *)p_b_nodes;
        out->behavior_node_capacity = plan->behavior_node_capacity;
        out->ranges = (vk_component_range_t *)p_ranges;
        out->range_capacity = plan->range_capacity;
        out->text_edits = (vk_component_text_edit_t *)p_text_edits;
        out->text_edit_capacity = plan->text_edit_capacity;
        out->policy.text_pool = (char *)p_text_pool;
        out->policy.text_bytes = plan->text_bytes;
        out->policy.text_scratch = (char *)p_scratch;
        out->policy.text_scratch_bytes = plan->text_scratch_bytes;
#if VK_ENABLE_SERIES
        out->series = (vk_series_t *)series;
        out->samples = (vk_sample_t *)samples;
        out->series_count = plan->series_count;
#endif
        out->charts = (vk_component_chart_t *)p_charts;
        out->chart_capacity = plan->chart_capacity;
        out->chart_samples = (int16_t *)p_chart_samples;
        out->chart_sample_capacity = plan->chart_sample_capacity;
        out->used_bytes = (size_t)cursor;
    }
    return true;
}

bool vk_component_workspace_finish(vk_component_workspace_plan_t *plan,
                                   const vk_component_workspace_config_t *cfg)
{
    if(!plan) return false;
    if(cfg) {
#define ADD(field, extra) if(!vk_ws_add_u32(plan->field, cfg->extra, &plan->field)) return false
        ADD(state_capacity, extra_dyn_nodes);
        ADD(dyn_node_capacity, extra_dyn_nodes);
        ADD(override_capacity, extra_overrides);
        ADD(paint_capacity, extra_paint);
        ADD(anim_track_capacity, extra_tracks);
        ADD(value_capacity, extra_values);
        ADD(overlay_capacity, extra_overlays);
        ADD(timer_capacity, extra_timers);
        ADD(asset_capacity, extra_assets);
        ADD(text_capacity, extra_text_slots);
        ADD(dyn_glyph_capacity, extra_glyphs);
#undef ADD
        if(cfg->repaint_capacity != VK_REPAINT_AUTO)
            plan->repaint_capacity = cfg->repaint_capacity;
    }
    return vk_ws_compute_slices(NULL, plan, NULL, &plan->total_bytes);
}

bool vk_component_workspace_measure_ex(const uint8_t *uib, uint32_t uib_size,
                                       const uint8_t *vkb, uint32_t vkb_size,
                                       const uint8_t *vka, uint32_t vka_size,
                                       const uint8_t *vkc, uint32_t vkc_size,
                                       const vk_component_workspace_config_t *cfg,
                                       vk_component_workspace_plan_t *out)
{
    if(uib == NULL || out == NULL) return false;
    if(vk_component_state_audit(uib, uib_size) != VK_GUI_OK) return false;

    const vk_gui_blob_header_t *h = (const vk_gui_blob_header_t *)uib;
    const vk_gui_node_t *nodes = (const vk_gui_node_t *)vk_gui_blob_section(h, VK_GUI_SEC_NODES);

    uint32_t slot_bits[((VK_GUI_MAX_NODES < 256u ? 256u : VK_GUI_MAX_NODES) + 31u) / 32u];
    uint32_t paint_bits[(VK_GUI_MAX_NODES + 31u) / 32u];
    uint32_t geom_bits[(VK_GUI_MAX_NODES + 31u) / 32u];
    memset(slot_bits, 0, sizeof(slot_bits));
    memset(paint_bits, 0, sizeof(paint_bits));
    memset(geom_bits, 0, sizeof(geom_bits));

    uint32_t scroll_count = 0u;
    bool interactive = false;
    uint32_t clip_override_count = 0u;
    uint32_t text_count = 0u;
    for(uint32_t i = 0u; i < h->node_count; i++) {
        uint32_t flags = nodes[i].flags;
        if(flags & (VK_GUI_NODE_FLAG_HIT | VK_GUI_NODE_FLAG_FOCUSABLE)) interactive = true;
        bool has_scroll = (flags & (VK_GUI_NODE_FLAG_SCROLL | VK_GUI_NODE_FLAG_SCROLL_X)) != 0u;
        bool has_clip = has_scroll || ((flags & VK_GUI_NODE_FLAG_CLIP) != 0u);
        if(has_scroll) scroll_count++;
        if(has_clip && vk_ws_bitset_test_and_set(geom_bits, i)) clip_override_count++;
        if((flags & VK_GUI_NODE_FLAG_SCROLL_THUMB) != 0u && vk_ws_bitset_test_and_set(geom_bits, i))
            clip_override_count++;
        if(has_scroll && (flags & VK_GUI_NODE_FLAG_SCROLL_LOOP) != 0u) {
            uint32_t end = i + nodes[i].subtree;
            if(end > h->node_count) end = h->node_count;
            uint32_t ch = i + 1u;
            while(ch < end) {
                if(vk_ws_bitset_test_and_set(geom_bits, ch)) clip_override_count++;
                uint32_t sub = nodes[ch].subtree;
                ch += sub > 0u ? sub : 1u;
            }
        }
        if((flags & VK_GUI_NODE_FLAG_INIT_HIDDEN) != 0u) {
            if(vk_ws_bitset_test_and_set(geom_bits, i)) clip_override_count++;
        }
        if((flags & VK_GUI_NODE_FLAG_AUTO_REFLOW) != 0u) {
            if(vk_ws_bitset_test_and_set(geom_bits, i)) clip_override_count++;
            uint32_t end = i + nodes[i].subtree;
            if(end > h->node_count) end = h->node_count;
            uint32_t ch = i + 1u;
            while(ch < end) {
                if(vk_ws_bitset_test_and_set(geom_bits, ch)) clip_override_count++;
                uint32_t sub = nodes[ch].subtree;
                ch += sub > 0u ? sub : 1u;
            }
        }
        if((flags & VK_GUI_NODE_FLAG_DYNAMIC) != 0u) {
            uint32_t slot = nodes[i].text;
            if(slot < VK_GUI_MAX_NODES) {
                if(vk_ws_bitset_test_and_set(slot_bits, slot)) text_count++;
            }
            else {
                bool dup = false;
                for(uint32_t j = 0u; j < i; j++) {
                    if((nodes[j].flags & VK_GUI_NODE_FLAG_DYNAMIC) != 0u &&
                       nodes[j].text == slot) {
                        dup = true;
                        break;
                    }
                }
                if(!dup) text_count++;
            }
        }
    }

    uint32_t values = text_count;
    vk_component_behavior_capacity_t bcap = {0};
    uint32_t vkb_overlay_slots = 0u;
    uint32_t vkb_timer_slots = 0u;
    if(vkb != NULL || vkb_size != 0u) {
        if(!VK_ENABLE_VM || vkb == NULL || vkb_size == 0u || !vk_component_behavior_capacity(vkb, vkb_size, &bcap))
            return false;
        uint32_t st_cnt = vk_ws_read32(vkb + VK_BEHAVIOR_HEADER_STATE_COUNT);
        uint32_t nd_cnt = vk_ws_read32(vkb + VK_BEHAVIOR_HEADER_NODE_COUNT);
        uint32_t hd_cnt = vk_ws_read32(vkb + VK_BEHAVIOR_HEADER_HANDLER_COUNT);
        uint32_t in_cnt = vk_ws_read32(vkb + VK_BEHAVIOR_HEADER_INSTRUCTION_COUNT);
        uint32_t code_off = VK_BEHAVIOR_HEADER_SIZE +
                            VK_BEHAVIOR_NODE_SIZE * nd_cnt +
                            VK_BEHAVIOR_STATE_SIZE * st_cnt +
                            VK_BEHAVIOR_HANDLER_SIZE * hd_cnt;
        for(uint32_t pc = 0u; pc < in_cnt; pc++) {
            const uint8_t *ins = vkb + code_off + pc * VK_BEHAVIOR_INSTRUCTION_SIZE;
            uint8_t op = ins[VK_BEHAVIOR_INSTRUCTION_OPCODE];
            uint8_t id = ins[VK_BEHAVIOR_INSTRUCTION_PROPERTY];
            uint32_t slot = ins[VK_BEHAVIOR_INSTRUCTION_SLOT];
            uint32_t param = vk_ws_read32(ins + VK_BEHAVIOR_INSTRUCTION_IMMEDIATE);
            bool geometry = (op == VK_BEHAVIOR_SET_PROPERTY || op == VK_BEHAVIOR_ANIMATE_PROPERTY) &&
                            !vk_component_property_uses_paint((vk_component_property_t)id);
            bool children = false;
            if(op == VK_BEHAVIOR_EFFECT) {
                if(id == VK_COMPONENT_EFFECT_SET_VALUE && !ins[VK_BEHAVIOR_INSTRUCTION_RESERVED] &&
                   vk_ws_bitset_test_and_set(slot_bits, slot)) values++;
                if(id == VK_COMPONENT_EFFECT_OVERLAY && param != VK_COMPONENT_OVERLAY_CLOSE_TOP) {
                    geometry = true;
                    if(param != VK_COMPONENT_OVERLAY_CLOSE) vkb_overlay_slots++;
                }
                if(id == VK_COMPONENT_EFFECT_TIMER && slot <= VK_COMPONENT_TIMER_REPEAT) vkb_timer_slots++;
                children = id == VK_COMPONENT_EFFECT_SELECT_CHILD && param == VK_COMPONENT_SELECT_VISIBLE;
            }
            if(!geometry && !children) continue;
            if(slot >= nd_cnt) return false;
            uint32_t uid = vk_ws_read32(vkb + VK_BEHAVIOR_HEADER_SIZE + slot * VK_BEHAVIOR_NODE_SIZE);
            for(uint32_t i=0; i<h->node_count; ++i) {
                if(nodes[i].user_id != uid) continue;
                if(geometry && vk_ws_bitset_test_and_set(geom_bits,i)) clip_override_count++;
                if(children) {
                    for(uint32_t j=i+1; j<i+nodes[i].subtree && j<h->node_count; ) {
                        if(vk_ws_bitset_test_and_set(geom_bits,j)) clip_override_count++;
                        j += nodes[j].subtree ? nodes[j].subtree : 1;
                    }
                }
            }
        }
    }

    uint32_t range_count = 0u;
    uint32_t text_edit_count = 0u;
#if VK_ENABLE_SERIES
    uint32_t series_count = 0, sample_count = 0;
#endif
    uint32_t chart_count = 0u;
    uint32_t chart_sample_count = 0u;
    uint32_t vkc_geom_nodes = 0u;
    if(vkc != NULL || vkc_size != 0u) {
        if(!vk_controls_blob_validate(vkc, vkc_size, h->node_count)) return false;
        uint32_t ctrl_count = vk_ws_read32(vkc + 8u);
        for(uint32_t i = 0u; i < ctrl_count; i++) {
            vk_ctrl_record_t rec;
            if(!vk_controls_blob_get(vkc, vkc_size, i, &rec)) return false;
            if(rec.kind == VK_CTRL_KIND_RANGE) {
                range_count++;
                if(rec.value_slot != VK_GUI_NONE32 &&
                   (rec.value_slot >= VK_GUI_MAX_NODES || vk_ws_bitset_test_and_set(slot_bits,rec.value_slot)))
                    values++;
                if(rec.fill_node != VK_GUI_NONE32 && vk_ws_bitset_test_and_set(geom_bits, rec.fill_node))
                    vkc_geom_nodes++;
                if(rec.thumb_node != VK_GUI_NONE32 && vk_ws_bitset_test_and_set(geom_bits, rec.thumb_node))
                    vkc_geom_nodes++;
            } else if(rec.kind == VK_CTRL_KIND_COLLECTION_ROW ||
                      (rec.kind == VK_CTRL_KIND_COLLECTION_FIELD && rec.flags == 6)) {
                if(vk_ws_bitset_test_and_set(geom_bits,rec.track_node)) vkc_geom_nodes++;
            } else if(vk_ctrl_is_mapping(rec.kind)) {
                if(rec.fill_node != VK_GUI_NONE32 && vk_ws_bitset_test_and_set(geom_bits, rec.fill_node))
                    vkc_geom_nodes++;
            } else if(rec.kind == VK_CTRL_KIND_TEXT_EDIT) {
                text_edit_count++;
                if(rec.fill_node != VK_GUI_NONE32 && vk_ws_bitset_test_and_set(geom_bits, rec.fill_node))
                    vkc_geom_nodes++;
                if(rec.thumb_node != VK_GUI_NONE32 && vk_ws_bitset_test_and_set(geom_bits, rec.thumb_node))
                    vkc_geom_nodes++;
                if(rec.step >= 0 && vk_ws_bitset_test_and_set(geom_bits, (uint32_t)rec.step))
                    vkc_geom_nodes++;
#if VK_ENABLE_SERIES
            } else if(rec.kind == VK_CTRL_KIND_SERIES) {
                ++series_count;
                sample_count += (uint32_t)rec.step; /* validated <= 32 x 1024 */
            } else if(rec.kind == VK_CTRL_KIND_SERIES_VIEW) {
                ++chart_count;
#endif
            } else if(rec.kind == VK_CTRL_KIND_CHART) {
                chart_count++;
                if(!vk_ws_add_u32(chart_sample_count, (uint32_t)rec.step, &chart_sample_count))
                    return false;
            }
        }
    }

    /* Value slots are final. Reuse their scratch bitmap for animation targets. */
    uint32_t animated = bcap.tracks != 0u;
    uint32_t triggers = 0u;
    uint32_t vka_bindings = 0u, vka_tracks = 0u;
    uint32_t vka_paint_nodes = 0u;
    uint32_t vka_geom_nodes = 0u;
    if(vka != NULL || vka_size != 0u) {
        if(vka == NULL || vka_size < 16u) return false;
        if(memcmp(vka, "VKA2", 4) != 0) return false;

        uint32_t declared_tracks = vk_ws_read32(vka + 4);
        if(vk_component_motion_count(vka, vka_size) != declared_tracks) return false;
        for(uint32_t t = 0u; t < declared_tracks; t++) {
            vk_component_motion_plan_t mplan;
            if(!vk_component_motion_get(vka, vka_size, t, &mplan) ||
               !vk_component_motion_inputs_fit(&mplan, bcap.states)) return false;
        }

        vka_bindings = vk_ws_read32(vka + 8);
        if(vk_component_motion_binding_count(vka, vka_size) != vka_bindings) return false;
        uint64_t properties = 0;
        memset(slot_bits, 0, sizeof(slot_bits));
        for(uint32_t i = 0u; i < vka_bindings; i++) {
            vk_component_motion_binding_t binding;
            vk_component_motion_plan_t mplan;
            if(!vk_component_motion_binding_get(vka, vka_size, i, &binding)) return false;
            if(binding.node_index >= h->node_count) return false;
            if(!vk_component_motion_get(vka, vka_size, binding.track_index, &mplan)) return false;
            /* Continuous keyframes can run together. Share one pair per
             * input condition across transitions (including release). */
            uint32_t condition = binding.trigger & ~(VK_GUI_MOTION_PAUSE_WHEN |
                                  VK_GUI_MOTION_RUN_WHEN | VK_GUI_MOTION_CANCEL_WHEN);
            if(!condition && !mplan.transition) {
                if(vk_ws_bitset_test_and_set(slot_bits, binding.node_index)) animated++;
            } else if(vk_ws_bitset_test_and_set(&triggers, condition)) animated++;

            if(mplan.layout) {
                const uint8_t *extra = mplan.frames + 16u;
                uint32_t count = vk_ws_read32(extra);
                for(uint32_t j = 0; j < count; j++) {
                    const uint8_t *rule = extra + 4u + j * sizeof(vk_gui_viewport_rule_t);
                    uint32_t node = (vk_ws_read32(rule) & UINT16_MAX) / 4u;
                    if(node >= h->node_count) return false;
                    if(vk_ws_bitset_test_and_set(geom_bits,node)) vka_geom_nodes++;
                }
            }
            properties |= UINT64_C(1) << mplan.property;
            if(vk_component_property_uses_paint(mplan.property)) {
                if(vk_ws_bitset_test_and_set(paint_bits, binding.node_index))
                    vka_paint_nodes++;
            }
            else {
                if(vk_ws_bitset_test_and_set(geom_bits, binding.node_index))
                    vka_geom_nodes++;
            }
        }
        /* The shared animator retargets by (node, property). Reuse the paint
         * bitmap after counting nodes, with no node x property matrix. */
        if(!vk_component_motion_channels(vka,vka_size,properties,paint_bits,
                                         sizeof(paint_bits)/sizeof(*paint_bits),&vka_tracks)) return false;
    }

    /* All triggered bindings can be live, including release transitions.
     * No host reserve may be needed for a package's own interactions. */
    uint32_t tracks;
    if(!vk_ws_add_u32(vka_tracks,bcap.tracks,&tracks)) return false;
    /* Each animated target may expose old and new bounds. Other input
     * shares one pair. This is a working set, never a correctness limit. */
    uint32_t sources = animated + (interactive || text_count || scroll_count || vkb || vkc);
    uint32_t repaint = sources > h->node_count / 2u ? h->node_count : sources * 2u;
    uint32_t overrides = clip_override_count + vka_geom_nodes + vkc_geom_nodes;
    const vk_gui_text_plan_t *text_plan=vk_gui_text_plan(h);
    if((text_count || text_edit_count) && (!text_plan || text_plan->slots!=text_count)) return false;

    vk_component_workspace_plan_t plan = {
        .layout_bytes = vk_gui_layout_bytes(h),
        .state_capacity = h->node_count,
        .text_capacity = text_count,
        .dyn_glyph_capacity = text_plan ? text_plan->glyphs : 0,
        .text_bytes = text_plan ? text_plan->bytes : 0,
        .text_scratch_bytes = text_plan ? text_plan->scratch : 0,
        .dyn_node_capacity = 0,
        .scroll_capacity = scroll_count,
        .value_capacity = values,
        .override_capacity = overrides,
        .repaint_capacity = repaint,
        .paint_capacity = bcap.paint_nodes + vka_paint_nodes,
        .anim_track_capacity = tracks,
        .anim_binding_capacity = vka_bindings,
        .behavior_state_capacity = bcap.states,
        .behavior_node_capacity = bcap.nodes,
        .range_capacity = range_count,
        .text_edit_capacity = text_edit_count,
        .overlay_capacity = vkb_overlay_slots,
        .timer_capacity = vkb_timer_slots,
#if VK_ENABLE_SERIES
        .series_count = series_count,
        .sample_count = sample_count,
#endif
        .chart_capacity = chart_count,
        .chart_sample_capacity = chart_sample_count,
        .total_bytes = 0u,
    };

    if(!vk_component_workspace_finish(&plan,cfg)) return false;
    *out = plan;
    return true;
}

bool vk_component_workspace_measure(const uint8_t *uib, uint32_t uib_size,
                                    const uint8_t *vkb, uint32_t vkb_size,
                                    const uint8_t *vka, uint32_t vka_size,
                                    const vk_component_workspace_config_t *cfg,
                                    vk_component_workspace_plan_t *out)
{
    return vk_component_workspace_measure_ex(uib, uib_size, vkb, vkb_size,
                                             vka, vka_size, NULL, 0u, cfg, out);
}

bool vk_component_workspace_measure_bundle(const uint8_t *vkp, uint32_t vkp_size,
                                           const vk_component_workspace_config_t *cfg,
                                           vk_component_workspace_plan_t *out)
{
    vk_component_bundle_entry_t uib, vkb, vka, vkc;
    if(!vk_component_bundle_app(vkp,vkp_size,&uib,&vkb,&vka,&vkc)) return false;
    return vk_component_workspace_measure_ex(uib.bytes, uib.size,
                                             vkb.bytes, vkb.size,
                                             vka.bytes, vka.size,
                                             vkc.bytes, vkc.size,
                                             cfg, out);
}

bool vk_component_workspace_layout(void *arena, size_t arena_size,
                                   const vk_component_workspace_plan_t *plan,
                                   vk_component_workspace_slices_t *out)
{
    if(arena == NULL || plan == NULL || out == NULL) return false;

    size_t expected = 0u;
    if(!vk_ws_compute_slices(NULL, plan, NULL, &expected) || expected != plan->total_bytes)
        return false;

    uintptr_t addr = (uintptr_t)arena;
    size_t rem = (size_t)(addr & ((uintptr_t)VK_WS_ALIGN - 1u));
    size_t base_pad = rem != 0u ? (size_t)VK_WS_ALIGN - rem : 0u;
    if(base_pad > arena_size || expected > arena_size - base_pad) return false;

    uint8_t *aligned = (uint8_t *)arena + base_pad;
    memset(aligned, 0, expected);

    size_t actual = 0u;
    if(!vk_ws_compute_slices(aligned, plan, out, &actual) || actual != expected)
        return false;
    out->used_bytes = base_pad + actual;
    return true;
}
