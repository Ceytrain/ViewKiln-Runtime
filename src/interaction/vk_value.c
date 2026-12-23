#include <stddef.h>
#include <string.h>
#include "viewkiln/asset/vk_controls_blob.h"
#include "vk_state_internal.h"

static vk_component_value_t *vk_component_value_slot(vk_component_policy_t *policy, uint32_t slot)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return NULL;
    vk_gui_ctx_t *ctx = policy->gui;
    if(policy->storage.values == NULL || policy->storage.value_capacity == 0) {
        ctx->last_error = VK_GUI_E_TOOMANY;
        return NULL;
    }
    vk_component_value_t *free_slot = NULL;
    for(uint32_t i = 0; i < policy->storage.value_capacity; i++) {
        vk_component_value_t *entry = &policy->storage.values[i];
        if(entry->used && entry->slot == slot) return entry;
        if(!entry->used && free_slot == NULL) free_slot = entry;
    }
    if(free_slot == NULL) ctx->last_error = VK_GUI_E_TOOMANY;
    return free_slot;
}

static uint32_t vk_component_slot_format(const vk_gui_ctx_t *ctx, uint32_t slot)
{
    for(uint32_t i = 0; i < ctx->h->node_count; i++) {
        const vk_gui_node_t *node = &ctx->nodes[i];
        if((node->flags & VK_GUI_NODE_FLAG_DYNAMIC) && node->text == slot)
            return (node->flags & VK_GUI_NODE_FMT_MASK) >> VK_GUI_NODE_FMT_SHIFT;
    }
    return VK_GUI_NONE32;
}

static void vk_component_format_int(char *out, int32_t value, bool percent)
{
    char *p = out;
    uint32_t mag;
    if(value < 0) {
        *p++ = '-';
        mag = (uint32_t)(-(value + 1)) + 1u;
    }
    else {
        mag = (uint32_t)value;
    }
    char digits[12];
    unsigned n = 0;
    do {
        digits[n++] = (char)('0' + (mag % 10u));
        mag /= 10u;
    } while(mag != 0);
    while(n > 0) *p++ = digits[--n];
    if(percent) *p++ = '%';
    *p = '\0';
}

/* VKC1 borrows literal slices from the immutable UIB1 string pool.
 * No format parser, floating point, or per-label mutable buffers. */


bool vk_component_policy_load_values(vk_component_policy_t *policy, const uint8_t *data, uint32_t size)
{
    if(!policy || !policy->gui || !policy->gui->h) return false;
    vk_gui_ctx_t *ctx = policy->gui;
    if(!vk_controls_blob_validate(data, size, ctx->h->node_count)) return false;
    policy->value_controls = NULL;
    policy->value_controls_size = 0;
    for(uint32_t i = 0; i < vk_wire_read_u32(data + 8u); ++i) {
        vk_ctrl_record_t r;
        if(!vk_controls_blob_get(data, size, i, &r)) return false;
        if(r.kind == VK_CTRL_KIND_INIT_DISABLED) {
            (void)vk_component_policy_set_disabled(policy, r.track_node, true);
            continue;
        }
        if(r.kind != VK_CTRL_KIND_NUMBER_LABEL && r.kind != VK_CTRL_KIND_CHOICE_LABEL) continue;
        const vk_gui_node_t *node = &ctx->nodes[r.track_node];
        if(!(node->flags & VK_GUI_NODE_FLAG_DYNAMIC) || node->text != r.value_slot ||
           !vk_gui_string(ctx, r.min_val) || !vk_gui_string(ctx, r.max_val)) return false;
        uint64_t left = vk_gui_strings(ctx)[r.min_val].len, right = vk_gui_strings(ctx)[r.max_val].len;
        uint64_t need=r.kind==VK_CTRL_KIND_NUMBER_LABEL ? left+right+12u : (left>right?left:right);
        if(!policy->storage.text_scratch || need>=policy->storage.text_scratch_bytes) return false;
        policy->value_controls = data;
        policy->value_controls_size = size;
    }
    return true;
}

static char *vk_copy_literal(const vk_gui_ctx_t *ctx, char *dst, uint32_t idx)
{
    size_t len = vk_gui_strings(ctx)[idx].len;
    memcpy(dst, vk_gui_string(ctx, idx), len);
    return dst + len;
}

static bool vk_format_label(const vk_component_policy_t *policy, uint32_t slot, int32_t value, char *out)
{
    const uint8_t *data = policy->value_controls;
    if(!data) return false;
    const vk_gui_ctx_t *ctx = policy->gui;
    for(uint32_t i = 0; i < vk_wire_read_u32(data + 8u); ++i) {
        vk_ctrl_record_t r;
        if(!vk_controls_blob_get(data, policy->value_controls_size, i, &r)) return false;
        if(r.value_slot != slot) continue;
        if(r.kind == VK_CTRL_KIND_CHOICE_LABEL) {
            *vk_copy_literal(ctx, out, value ? r.max_val : r.min_val) = 0;
            return true;
        }
        if(r.kind != VK_CTRL_KIND_NUMBER_LABEL) continue;
        char *p = vk_copy_literal(ctx, out, r.min_val);
        uint32_t mag = (uint32_t)value;
        if(value < 0) { *p++ = '-'; mag = 0u - mag; }
        if(r.flags == VK_NUMBER_FLAG_MMSS) {
            uint32_t mins = mag / 60u;
            uint32_t secs = mag % 60u;
            char digits[10];
            int n = 0;
            do {
                digits[n++] = (char)('0' + mins % 10u);
                mins /= 10u;
            } while(mins);
            while(n > 0) *p++ = digits[--n];
            *p++ = ':';
            *p++ = (char)('0' + (secs / 10u));
            *p++ = (char)('0' + (secs % 10u));
            *vk_copy_literal(ctx, p, r.max_val) = 0;
            return true;
        }
        char digits[12];
        int n = 0;
        int min_int = r.flags == VK_NUMBER_FLAG_PAD2 ? 2 : 1;
        do {
            digits[n++] = (char)('0' + mag % 10u);
            mag /= 10u;
        } while(mag || n <= r.step || (r.step == 0 && n < min_int));
        while(n > r.step) *p++ = digits[--n];
        int skip = 0;
        while(skip < n - r.init_val && digits[skip] == '0') ++skip;
        if(n > skip) *p++ = '.';
        while(n > skip) *p++ = digits[--n];
        *vk_copy_literal(ctx, p, r.max_val) = 0;
        return true;
    }
    return false;
}

static bool vk_component_apply_value(vk_component_policy_t *policy, vk_component_value_t *entry,
                                     uint32_t slot, int32_t value)
{
    vk_gui_ctx_t *ctx = policy->gui;
    char text[sizeof("-2147483648%")];
    const char *str = text;
    if(vk_format_label(policy,slot,value,policy->storage.text_scratch)) str=policy->storage.text_scratch;
    else switch(vk_component_slot_format(ctx, slot)) {
        case VK_GUI_FMT_INT: {
            vk_component_format_int(text, value, false);
            const vk_gui_text_span_t *span = vk_gui_text_span(vk_gui_text_plan(ctx->h), slot);
            if(span && span->capacity < sizeof("-2147483648") - 1 && strlen(text) > span->capacity) {
                ctx->last_error = VK_GUI_E_TRUNCATED;
                return false;
            }
            break;
        }
        case VK_GUI_FMT_PERCENT: vk_component_format_int(text, value, true); break;
        case VK_GUI_FMT_BOOL: str = value ? "On" : "Off"; break;
        case VK_GUI_FMT_TEXT: str = ""; break;
        default:
            ctx->last_error = VK_GUI_E_TOOMANY;
            return false;
    }
    vk_gui_set_text(ctx, slot, str);
    if(vk_gui_last_error(ctx) != VK_GUI_OK && vk_gui_last_error(ctx) != VK_GUI_E_TRUNCATED)
        return false;
    entry->slot = slot;
    entry->value = value;
    entry->used = true;
    entry->has_value = true;
    return true;
}

bool vk_component_policy_set_value(vk_component_policy_t *policy, uint32_t slot, int32_t value)
{
    vk_component_value_t *entry = vk_component_value_slot(policy, slot);
    if(entry == NULL || (entry->has_value && entry->value == value)) return false;
    return vk_component_apply_value(policy, entry, slot, value);
}

bool vk_component_policy_bind_int(vk_component_policy_t *policy, uint32_t slot, const int32_t *var)
{
    vk_component_value_t *entry = vk_component_value_slot(policy, slot);
    if(entry == NULL) return false;
    if(var != NULL && !vk_component_apply_value(policy, entry, slot, *var)) return false;
    if(entry->used) entry->var = var;
    return true;
}

bool vk_component_policy_poll_values(vk_component_policy_t *policy)
{
    if(policy == NULL || policy->gui == NULL || policy->gui->h == NULL ||
       policy->storage.values == NULL) return false;
    bool changed = false;
    for(uint32_t i = 0; i < policy->storage.value_capacity; i++) {
        const vk_component_value_t *entry = &policy->storage.values[i];
        if(entry->used && entry->var != NULL &&
           vk_component_policy_set_value(policy, entry->slot, *entry->var))
            changed = true;
    }
    return changed;
}
