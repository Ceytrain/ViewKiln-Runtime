#ifndef VK_CONTROLS_BLOB_H
#define VK_CONTROLS_BLOB_H

#include <stdbool.h>
#include <stdint.h>
#include "viewkiln/asset/vk_blob.h"
#include "viewkiln/asset/vk_wire.h"

#ifndef VK_ENABLE_SERIES
#define VK_ENABLE_SERIES 1
#endif

#define VK_CTRL_MAGIC       UINT32_C(0x31434B56) /* "VKC1" */
#define VK_CTRL_VERSION     UINT32_C(1)
#define VK_CTRL_HEADER_SIZE UINT32_C(16)
#define VK_CTRL_RECORD_SIZE UINT32_C(40)
#define VK_CTRL_MAX_RECORDS UINT32_C(4096)

/* High-bit event kind mask distinguishing change/submit/longpress/swipe events from click events (uid). */
#define VK_EVENT_KIND_CHANGE     UINT32_C(0x40000000)
#define VK_EVENT_CHANGE(uid)     ((uint32_t)(uid) | VK_EVENT_KIND_CHANGE)
#define VK_EVENT_KIND_SUBMIT     UINT32_C(0x20000000)
#define VK_EVENT_SUBMIT(uid)     ((uint32_t)(uid) | VK_EVENT_KIND_SUBMIT)
#define VK_EVENT_KIND_LONG_PRESS UINT32_C(0x10000000)
#define VK_EVENT_LONG_PRESS(uid) ((uint32_t)(uid) | VK_EVENT_KIND_LONG_PRESS)
#define VK_EVENT_KIND_SWIPE      UINT32_C(0x80000000)
#define VK_EVENT_SWIPE(uid)      ((uint32_t)(uid) | VK_EVENT_KIND_SWIPE)
#define VK_EVENT_KIND_DBLCLICK   UINT32_C(0x08000000)
#define VK_EVENT_DBLCLICK(uid)   ((uint32_t)(uid) | VK_EVENT_KIND_DBLCLICK)

enum {
    VK_CTRL_KIND_RANGE       = 1u, /* A1: continuous integer range (slider / knob) */
    VK_CTRL_KIND_TEXT_EDIT   = 2u, /* A2: reserved for editable text input */
    VK_CTRL_KIND_SCROLL_SNAP = 3u, /* Scroll container snap grid (min_val=snap_x, max_val=snap_y) */
    VK_CTRL_KIND_NUMBER_LABEL = 5u, /* min/max = prefix/suffix STRS, step = decimal places */
    VK_CTRL_KIND_CHOICE_LABEL = 6u, /* min/max = false/true STRS */
    VK_CTRL_KIND_INIT_DISABLED = 7u,
    VK_CTRL_KIND_VALUE_PATH = 8u,
    VK_CTRL_KIND_VALUE_SIZE = 9u,
    VK_CTRL_KIND_VALUE_FOLLOW = 10u,
    VK_CTRL_KIND_SERIES = 11u,
    VK_CTRL_KIND_SERIES_VIEW = 12u,
    VK_CTRL_KIND_COLLECTION = 13u,
    VK_CTRL_KIND_COLLECTION_ROW = 14u,
    VK_CTRL_KIND_COLLECTION_FIELD = 15u,
    VK_CTRL_KIND_DEVICE_SOURCE = 16u,
    VK_CTRL_KIND_CHART       = 4u, /* R1: 2D real-time line/area/bar geometry chart */
};

enum {
    VK_RANGE_FLAG_VERTICAL = 1u << 0, /* Vertical bottom-to-top (default 0 = horizontal left-to-right) */
    VK_RANGE_FLAG_INVERTED = 1u << 1, /* Invert progression direction */
    VK_RANGE_FLAG_MASK     = VK_RANGE_FLAG_VERTICAL | VK_RANGE_FLAG_INVERTED,
};

enum {
    VK_NUMBER_FLAG_MMSS    = 1u << 0, /* Format integer seconds as M:SS */
    VK_NUMBER_FLAG_PAD2    = 1u << 1, /* Zero-pad integer to at least 2 digits */
    VK_NUMBER_FLAG_MASK    = VK_NUMBER_FLAG_MMSS | VK_NUMBER_FLAG_PAD2,
};

enum {
    VK_TEXT_EDIT_FLAG_PASSWORD = 1u << 0, /* Mask displayed characters with '*' */
    VK_TEXT_EDIT_FLAG_NUMERIC  = 1u << 1, /* Accept digits, '-', '.' only */
    VK_TEXT_EDIT_FLAG_READONLY = 1u << 2, /* Focusable & caret-movable, no text mutation */
    VK_TEXT_EDIT_FLAG_MASK     = VK_TEXT_EDIT_FLAG_PASSWORD |
                                 VK_TEXT_EDIT_FLAG_NUMERIC |
                                 VK_TEXT_EDIT_FLAG_READONLY,
};

enum {
    VK_CHART_MODE_MASK      = 0x3u,      /* 0=LINE, 1=AREA, 2=BAR */
    VK_CHART_FLAG_AUTOSCALE = 1u << 4,
    VK_CHART_FLAG_MASK      = VK_CHART_MODE_MASK | VK_CHART_FLAG_AUTOSCALE,
};

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t count;
    uint32_t flags;
} vk_ctrl_header_t;

typedef struct {
    uint32_t kind;
    uint32_t flags;
    uint32_t track_node;
    uint32_t fill_node;
    uint32_t thumb_node;
    uint32_t value_slot;
    int32_t  min_val;
    int32_t  max_val;
    int32_t  step;
    int32_t  init_val;
} vk_ctrl_record_t;

VK_GUI_STATIC_ASSERT(sizeof(vk_ctrl_header_t) == 16u, vk_ctrl_header_size);
VK_GUI_STATIC_ASSERT(sizeof(vk_ctrl_record_t) == 40u, vk_ctrl_record_size);

static inline bool vk_controls_blob_get(const uint8_t *data, uint32_t size,
                                        uint32_t index, vk_ctrl_record_t *out)
{
    if(data == NULL || out == NULL || size < VK_CTRL_HEADER_SIZE) return false;
    uint32_t count = vk_wire_read_u32(data + 8u);
    if(index >= count) return false;
    uint64_t off = (uint64_t)VK_CTRL_HEADER_SIZE + (uint64_t)index * (uint64_t)VK_CTRL_RECORD_SIZE;
    if(off + (uint64_t)VK_CTRL_RECORD_SIZE > (uint64_t)size) return false;
    const uint8_t *p = data + (size_t)off;
    out->kind       = vk_wire_read_u32(p + 0u);
    out->flags      = vk_wire_read_u32(p + 4u);
    out->track_node = vk_wire_read_u32(p + 8u);
    out->fill_node  = vk_wire_read_u32(p + 12u);
    out->thumb_node = vk_wire_read_u32(p + 16u);
    out->value_slot = vk_wire_read_u32(p + 20u);
    out->min_val    = vk_wire_read_i32(p + 24u);
    out->max_val    = vk_wire_read_i32(p + 28u);
    out->step       = vk_wire_read_i32(p + 32u);
    out->init_val   = vk_wire_read_i32(p + 36u);
    return true;
}

static inline bool vk_ctrl_is_mapping(uint32_t kind)
{
    return kind == VK_CTRL_KIND_VALUE_PATH || kind == VK_CTRL_KIND_VALUE_SIZE ||
           kind == VK_CTRL_KIND_VALUE_FOLLOW;
}

static inline bool vk_controls_blob_validate(const uint8_t *data, uint32_t size,
                                             uint32_t node_count)
{
    if(data == NULL || size < VK_CTRL_HEADER_SIZE) return false;
    if(vk_wire_read_u32(data + 0u) != VK_CTRL_MAGIC) return false;
    if(vk_wire_read_u32(data + 4u) != VK_CTRL_VERSION) return false;
    uint32_t count = vk_wire_read_u32(data + 8u);
    uint32_t flags = vk_wire_read_u32(data + 12u);
    if(flags != 0u) return false;
    if(count > VK_CTRL_MAX_RECORDS) return false;

    uint64_t expected = (uint64_t)VK_CTRL_HEADER_SIZE +
                        (uint64_t)count * (uint64_t)VK_CTRL_RECORD_SIZE;
    if(expected != (uint64_t)size) return false;

    uint32_t owner = VK_GUI_NONE32, target = VK_GUI_NONE32, remaining = 0;
    int32_t last_x = 0, last_y = 0;
    bool input = false;
#if VK_ENABLE_SERIES
    uint32_t sources = 0;
#endif
    for(uint32_t i = 0u; i < count; i++) {
        vk_ctrl_record_t rec;
        if(!vk_controls_blob_get(data, size, i, &rec)) return false;
        if(rec.track_node >= node_count) return false;
        if(rec.fill_node != VK_GUI_NONE32 && rec.fill_node >= node_count) return false;
        if(rec.thumb_node != VK_GUI_NONE32 && rec.thumb_node >= node_count) return false;

        /* A contiguous plan starts with exactly one inverse path. Each output
         * group has its own countdown. Never allow a jump into another plan. */
        if(vk_ctrl_is_mapping(rec.kind)) {
            bool inverse = rec.fill_node == VK_GUI_NONE32;
            if(owner != rec.track_node || rec.thumb_node != VK_GUI_NONE32 ||
               rec.fill_node == owner || rec.value_slot == 0 ||
               rec.flags > ((inverse && !remaining) ? 32767u : 0u) ||
               rec.value_slot > 64 || rec.min_val < -32767 || rec.min_val > 32767 ||
               rec.max_val < -32767 || rec.max_val > 32767 ||
               rec.step < -32767 || rec.step > 32767 ||
               rec.init_val < -32767 || rec.init_val > 32767) return false;
            if(remaining) {
                if(rec.kind != VK_CTRL_KIND_VALUE_PATH || rec.value_slot != remaining ||
                   target != rec.fill_node || last_x != rec.min_val || last_y != rec.max_val)
                    return false;
            } else {
                if(inverse == input || (inverse && rec.kind != VK_CTRL_KIND_VALUE_PATH)) return false;
                input = true;
                target = rec.fill_node;
            }
            if(inverse && rec.min_val == rec.step && rec.max_val == rec.init_val) return false;
            if(rec.kind != VK_CTRL_KIND_VALUE_PATH && rec.value_slot != 1) return false;
            if(rec.kind == VK_CTRL_KIND_VALUE_SIZE &&
               (rec.min_val < 0 || rec.max_val < 0 || rec.step < 0 || rec.init_val < 0)) return false;
            if(rec.kind == VK_CTRL_KIND_VALUE_FOLLOW && (rec.step || rec.init_val)) return false;
            last_x = rec.step;
            last_y = rec.init_val;
            remaining = rec.value_slot - 1;
            continue;
        }
        if(remaining) return false;
        owner = VK_GUI_NONE32;
        input = false;
        if(rec.kind == VK_CTRL_KIND_DEVICE_SOURCE) {
            if(rec.track_node || rec.flags > 1 || !rec.value_slot || !rec.min_val ||
               rec.fill_node != VK_GUI_NONE32 || rec.thumb_node != VK_GUI_NONE32 ||
               rec.init_val || (rec.flags && (rec.max_val || rec.step))) return false;
        }
        else if(rec.kind == VK_CTRL_KIND_COLLECTION) {
            if(rec.flags || !rec.value_slot || !rec.min_val || rec.step < 1 || rec.step > 32 ||
               rec.init_val < 0 || rec.init_val > 2 || rec.max_val < rec.step + rec.init_val || rec.max_val > 4096 ||
               (uint32_t)(rec.step + rec.max_val) > count - i - 1) return false;
            for(int32_t j = 0; j < rec.step + rec.max_val; ++j) {
                vk_ctrl_record_t item;
                if(!vk_controls_blob_get(data, size, ++i, &item) || item.track_node >= node_count ||
                   item.fill_node != VK_GUI_NONE32 || item.thumb_node != VK_GUI_NONE32) return false;
                if(j < rec.step) {
                    if(item.kind != VK_CTRL_KIND_COLLECTION_ROW || item.flags ||
                       item.value_slot != (uint32_t)j || (!j && item.track_node != rec.track_node)) return false;
                } else if(item.kind != VK_CTRL_KIND_COLLECTION_FIELD) return false;
                else if(j < rec.step + rec.init_val) {
                    if((item.flags != 4 && item.flags != 5) || !item.value_slot || item.step) return false;
                } else if(item.flags == 6) {
                    if(item.step || item.value_slot || item.min_val) return false;
                } else if((item.flags > 3 && !(item.flags == 7 && rec.init_val)) ||
                          item.value_slot == VK_GUI_NONE32 || item.step < 0 || item.step >= rec.step ||
                          (item.flags < 2 ? !item.min_val : (item.min_val || item.step))) return false;
            }
        }
        else if(rec.kind == VK_CTRL_KIND_RANGE) {
            if(rec.fill_node == VK_GUI_NONE32 && rec.thumb_node == VK_GUI_NONE32)
                owner = rec.track_node;
            if((rec.flags & ~VK_RANGE_FLAG_MASK) != 0u) return false;
            if(rec.min_val >= rec.max_val) return false;
            if(rec.step < 1) return false;
            if(rec.init_val < rec.min_val || rec.init_val > rec.max_val) return false;
        }
        else if(rec.kind == VK_CTRL_KIND_TEXT_EDIT) {
            if((rec.flags & ~VK_TEXT_EDIT_FLAG_MASK) != 0u) return false;
            if(rec.max_val < 0) return false;
            if(rec.step >= 0 && (uint32_t)rec.step >= node_count) return false;
        }
        else if(rec.kind == VK_CTRL_KIND_SCROLL_SNAP) {
            if(rec.flags != 0u) return false;
            if(rec.min_val < 0 || rec.max_val < 0) return false;
        }
        else if(rec.kind == VK_CTRL_KIND_NUMBER_LABEL || rec.kind == VK_CTRL_KIND_CHOICE_LABEL) {
            if(rec.min_val < 0 || rec.max_val < 0 ||
               rec.step < 0 || rec.step > 6 || rec.init_val < 0 || rec.init_val > rec.step) return false;
            if(rec.kind == VK_CTRL_KIND_CHOICE_LABEL) {
                if(rec.flags != 0u || rec.step != 0) return false;
            } else {
                if((rec.flags & ~VK_NUMBER_FLAG_MASK) != 0u) return false;
                if(rec.flags != 0u && (rec.step != 0 || rec.init_val != 0 ||
                   rec.flags == VK_NUMBER_FLAG_MASK)) return false;
            }
        }
        else if(rec.kind == VK_CTRL_KIND_INIT_DISABLED) {
            if(rec.flags != 0u) return false;
        }
#if VK_ENABLE_SERIES
        else if(rec.kind == VK_CTRL_KIND_SERIES) {
            if(i != sources || sources >= 32 || rec.flags || rec.init_val ||
               !rec.value_slot || rec.value_slot == VK_GUI_NONE32 ||
               rec.fill_node != VK_GUI_NONE32 || rec.thumb_node != VK_GUI_NONE32 ||
               rec.min_val < -1 || rec.max_val <= 0 || rec.step < 2 || rec.step > 1024) return false;
            for(uint32_t j = 0; j < sources; ++j) {
                vk_ctrl_record_t other;
                if(!vk_controls_blob_get(data, size, j, &other) ||
                   other.value_slot == rec.value_slot ||
                   (rec.min_val >= 0 && other.min_val == rec.min_val)) return false;
            }
            ++sources;
        }
        else if(rec.kind == VK_CTRL_KIND_CHART || rec.kind == VK_CTRL_KIND_SERIES_VIEW) {
            if(rec.kind == VK_CTRL_KIND_SERIES_VIEW) {
                vk_ctrl_record_t history;
                if(rec.value_slot >= sources || !vk_controls_blob_get(data, size, rec.value_slot, &history) ||
                   rec.fill_node != VK_GUI_NONE32 || rec.thumb_node != VK_GUI_NONE32 ||
                   rec.step != history.step || rec.init_val < 1 || rec.init_val > 16) return false;
            }
#else
        else if(rec.kind == VK_CTRL_KIND_CHART) {
#endif
            if((rec.flags & ~VK_CHART_FLAG_MASK) != 0u) return false;
            if((rec.flags & VK_CHART_MODE_MASK) > 2u) return false;
            if(rec.step < 2 || rec.step > 1024) return false;
            if((rec.flags & VK_CHART_FLAG_AUTOSCALE) == 0u && rec.min_val >= rec.max_val) return false;
        }
        else {
            return false;
        }
    }
    return remaining == 0;
}

static inline uint32_t vk_controls_blob_count_kind(const uint8_t *data, uint32_t size,
                                                   uint32_t kind)
{
    if(data == NULL || size < VK_CTRL_HEADER_SIZE) return 0u;
    uint32_t count = vk_wire_read_u32(data + 8u);
    uint32_t matched = 0u;
    for(uint32_t i = 0u; i < count; i++) {
        vk_ctrl_record_t rec;
        if(!vk_controls_blob_get(data, size, i, &rec)) return 0u;
        if(rec.kind == kind) matched++;
    }
    return matched;
}

#endif /* VK_CONTROLS_BLOB_H */
