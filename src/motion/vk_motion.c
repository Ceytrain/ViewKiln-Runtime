#include <string.h>
#include "viewkiln/asset/vk_policy_blob.h"
#include "viewkiln/asset/vk_wire.h"
#include "viewkiln/motion/vk_motion.h"
#include "vk_animator_internal.h"

enum {
    VK_MOTION_VKA2_HEADER = 16,
    VK_MOTION_RECORD = 32,
    VK_MOTION_BINDING = 12,
    VK_MOTION_POINT = 8,
    VK_MOTION_STOPS = 10000,
    VK_MOTION_CURVE_SEGMENTS = 16,
    VK_MOTION_ONE = 65535,
    VK_CURVE_ONE = 1 << 27,
    VK_SCALAR_ONE = 1 << 14,
    VK_MOTION_CURVE_MARK_U16 = 0xFFFFu,
    VK_MOTION_CURVE_MARK_Q13 = 0x2000u
};

enum {
    VK_MOTION_HDR_OFF_COUNT         = 4,
    VK_MOTION_HDR_OFF_BINDING_COUNT = 8,
    VK_MOTION_HDR_OFF_BINDING_OFF   = 12
};

enum {
    VK_MOTION_REC_OFF_ID          = 0,
    VK_MOTION_REC_OFF_DURATION    = 4,
    VK_MOTION_REC_OFF_DELAY       = 8,
    VK_MOTION_REC_OFF_ITERATIONS  = 12,
    VK_MOTION_REC_OFF_KIND        = 16,
    VK_MOTION_REC_OFF_FRAMES      = 20,
    VK_MOTION_REC_OFF_POINT_COUNT = 24,
    VK_MOTION_REC_OFF_CURVE       = 28
};

enum {
    VK_MOTION_BIND_OFF_NODE    = 0,
    VK_MOTION_BIND_OFF_TRACK   = 4,
    VK_MOTION_BIND_OFF_TRIGGER = 8
};

enum {
    VK_MOTION_PT_OFF_STOP  = 0,
    VK_MOTION_PT_OFF_VALUE = 4
};

typedef struct {
    uint32_t tracks_off, track_count;
    uint32_t bindings_off, binding_count;
    uint32_t payload_min;
} vk_motion_table_t;

typedef struct {
    uint32_t id;
    uint32_t duration_ms;
    uint32_t delay_ms;
    uint32_t iterations;
    uint32_t kind;
    uint32_t frames_off;
    uint32_t point_count;
    uint32_t curve_off;
} vk_motion_record_raw_t;

typedef struct {
    uint32_t stop;
    int32_t value;
} vk_motion_point_raw_t;

static inline vk_motion_record_raw_t vk_motion_decode_record(const uint8_t *record)
{
    return (vk_motion_record_raw_t){
        .id          = vk_wire_read_u32(record + VK_MOTION_REC_OFF_ID),
        .duration_ms = vk_wire_read_u32(record + VK_MOTION_REC_OFF_DURATION),
        .delay_ms    = vk_wire_read_u32(record + VK_MOTION_REC_OFF_DELAY),
        .iterations  = vk_wire_read_u32(record + VK_MOTION_REC_OFF_ITERATIONS),
        .kind        = vk_wire_read_u32(record + VK_MOTION_REC_OFF_KIND),
        .frames_off  = vk_wire_read_u32(record + VK_MOTION_REC_OFF_FRAMES),
        .point_count = vk_wire_read_u32(record + VK_MOTION_REC_OFF_POINT_COUNT),
        .curve_off   = vk_wire_read_u32(record + VK_MOTION_REC_OFF_CURVE)
    };
}

static inline vk_motion_point_raw_t vk_motion_decode_point(const uint8_t *point)
{
    return (vk_motion_point_raw_t){
        .stop  = vk_wire_read_u32(point + VK_MOTION_PT_OFF_STOP),
        .value = vk_wire_read_i32(point + VK_MOTION_PT_OFF_VALUE)
    };
}

static inline vk_component_motion_binding_t vk_motion_decode_binding(const uint8_t *rec)
{
    return (vk_component_motion_binding_t){
        .node_index  = vk_wire_read_u32(rec + VK_MOTION_BIND_OFF_NODE),
        .track_index = vk_wire_read_u32(rec + VK_MOTION_BIND_OFF_TRACK),
        .trigger     = vk_wire_read_u32(rec + VK_MOTION_BIND_OFF_TRIGGER)
    };
}

static uint32_t vk_motion_hash(const char *name)
{
    uint32_t hash = 2166136261u;
    for(; *name; name++) hash = (hash ^ (uint8_t)*name) * 16777619u;
    return hash;
}

static bool vk_motion_open(const uint8_t *data, uint32_t size, vk_motion_table_t *out)
{
    if(data == NULL || out == NULL || size < VK_MOTION_VKA2_HEADER ||
       memcmp(data, "VKA2", 4) != 0)
        return false;
    uint32_t count = vk_wire_read_u32(data + VK_MOTION_HDR_OFF_COUNT);
    uint32_t binding_count = vk_wire_read_u32(data + VK_MOTION_HDR_OFF_BINDING_COUNT);
    uint32_t binding_off = vk_wire_read_u32(data + VK_MOTION_HDR_OFF_BINDING_OFF);
    if((uint64_t)count * VK_MOTION_RECORD > (uint64_t)(size - VK_MOTION_VKA2_HEADER))
        return false;
    uint32_t tracks_end = VK_MOTION_VKA2_HEADER + count * VK_MOTION_RECORD;
    if(binding_off < tracks_end || binding_off > size) return false;
    if((uint64_t)binding_count * VK_MOTION_BINDING > (uint64_t)(size - binding_off))
        return false;
    uint32_t bindings_end = binding_off + binding_count * VK_MOTION_BINDING;
    *out = (vk_motion_table_t){
        .tracks_off = VK_MOTION_VKA2_HEADER, .track_count = count,
        .bindings_off = binding_off, .binding_count = binding_count,
        .payload_min = bindings_end
    };
    return true;
}

static bool vk_motion_decode_track(const uint8_t *data, uint32_t size,
                                   const vk_motion_table_t *table, uint32_t index,
                                   vk_component_motion_plan_t *plan)
{
    if(plan == NULL || index >= table->track_count) return false;
    vk_motion_record_raw_t rec = vk_motion_decode_record(
        data + table->tracks_off + index * VK_MOTION_RECORD);
    bool transition = (rec.kind >> 31) != 0;
    bool layout = (rec.kind & VK_GUI_VIEWPORT_MOTION) != 0;
    bool inputs = (rec.kind & VK_GUI_MOTION_INPUTS) != 0;
    uint32_t property = rec.kind & ~(UINT32_C(0x80000000) | VK_GUI_VIEWPORT_MOTION | VK_GUI_MOTION_INPUTS);
    if(property >= VK_COMPONENT_PROPERTY_COUNT ||
       !vk_component_property_supported((vk_component_property_t)property) ||
       (!transition && !rec.duration_ms) ||
       rec.duration_ms > VK_COMPONENT_MAX_DURATION_MS || rec.delay_ms > VK_COMPONENT_MAX_DURATION_MS ||
       rec.frames_off < table->payload_min || rec.frames_off > size || rec.point_count < 2 ||
       (uint64_t)rec.point_count * VK_MOTION_POINT > (uint64_t)(size - rec.frames_off) ||
       (transition && (rec.point_count != 2 || rec.iterations != 1))) return false;
    if(layout) {
        if(!transition || !rec.duration_ms ||
           (property != VK_COMPONENT_WIDTH && property != VK_COMPONENT_HEIGHT)) return false;
        /* Linear rules use elapsed milliseconds. With Q27 easing the two
         * endpoints instead span a normalized integer geometry domain. */
        uint32_t limit = rec.duration_ms;
        if(rec.curve_off) {
            if(vk_motion_decode_point(data + rec.frames_off).value != 0) return false;
            limit = (uint32_t)vk_motion_decode_point(data + rec.frames_off + VK_MOTION_POINT).value;
        }
        if(!limit || limit > UINT16_MAX) return false;
        uint32_t off = rec.frames_off + 2u * VK_MOTION_POINT;
        if(size - off < 4u) return false;
        uint32_t count = vk_wire_read_u32(data + off);
        if(count > (size - off - 4u) / sizeof(vk_gui_viewport_rule_t)) return false;
        uint32_t start = 0, last = 0;
        for(uint32_t j = 0; j < count; j++) {
            vk_gui_viewport_rule_t rule;
            memcpy(&rule, data + off + 4u + j*sizeof(rule), sizeof(rule));
            if((j && (rule.slot < last || ((rule.slot == last) != (start != 0)))) ||
               rule.end < start || rule.end > limit ||
               !rule.divisor || rule.phase >= rule.divisor) return false;
            int32_t end = vk_layout_value(&rule, (int32_t)(rule.end - start));
            if(end > INT16_MAX || end < INT16_MIN ||
               ((rule.slot & 2u) && (rule.base < 0 || end < 0))) return false;
            last = rule.slot;
            start = rule.end == limit ? 0u : rule.end + 1u;
        }
        if(start) return false;
    }
    if(rec.curve_off != 0) {
        if(rec.curve_off < table->payload_min || rec.curve_off > size ||
           size - rec.curve_off < (VK_MOTION_CURVE_SEGMENTS + 1u) * 2u ||
           vk_wire_read_u16(data + rec.curve_off) != 0) return false;
        uint16_t end_mark = vk_wire_read_u16(data + rec.curve_off + VK_MOTION_CURVE_SEGMENTS * 2u);
        if(layout && end_mark != VK_GUI_MOTION_BEZIER_Q27) return false;
        if(end_mark == VK_GUI_MOTION_BEZIER_Q27) {
            const uint8_t *curve = data + rec.curve_off;
            if(!transition || vk_component_property_is_color((vk_component_property_t)property) ||
               vk_wire_read_u32(curve) || vk_wire_read_u32(curve + 28))
                return false;
            for(unsigned j = 0; j < 2; ++j) {
                const uint8_t *p = curve + 4 + j * 12;
                int64_t a = (int32_t)vk_wire_read_u32(p);
                int64_t b = (int32_t)vk_wire_read_u32(p + 4);
                int64_t c = (int32_t)vk_wire_read_u32(p + 8);
                /* Both control points must be in [0,1]. This also bounds
                 * intermediate products in the fixed-point evaluator. */
                if(c < 0 || c > 3 * VK_CURVE_ONE || b + 2 * c < 0 || b + 2 * c > 3 * VK_CURVE_ONE ||
                   a + b + c != VK_CURVE_ONE)
                    return false;
                int32_t v = vk_motion_decode_point(data + rec.frames_off + j * VK_MOTION_POINT).value;
                if(v < -131072 || v > 131071) return false;
            }
        } else if(end_mark != VK_MOTION_CURVE_MARK_U16 && end_mark != VK_MOTION_CURVE_MARK_Q13)
            return false;
    }
    const uint8_t *refs = data + rec.frames_off + rec.point_count * VK_MOTION_POINT;
    if(inputs && (transition || layout || rec.iterations ||
       size - (uint32_t)(refs - data) < VK_GUI_MOTION_INPUT_BYTES)) return false;
    bool linear = false;
    uint32_t previous = 0;
    for(uint32_t j = 0; j < rec.point_count; j++) {
        vk_motion_point_raw_t pt = vk_motion_decode_point(
            data + rec.frames_off + j * VK_MOTION_POINT);
        if(pt.stop & VK_GUI_MOTION_LINEAR_STOP) {
            if(!inputs || (property != VK_COMPONENT_OFFSET_X && property != VK_COMPONENT_OFFSET_Y)) return false;
            pt.stop &= ~VK_GUI_MOTION_LINEAR_STOP;
            linear = true;
        } else if(!vk_component_property_is_color((vk_component_property_t)property) &&
                  !vk_component_property_valid((vk_component_property_t)property, pt.value)) return false;
        if((j == 0 && pt.stop != 0) || (j && pt.stop <= previous) || pt.stop > VK_MOTION_STOPS) return false;
        previous = pt.stop;
    }
    if(previous != VK_MOTION_STOPS) return false;
    if(inputs && ((!linear && !vk_wire_read_u32(refs)) ||
       linear != (vk_wire_read_u32(refs + 4) != 0) || linear != (vk_wire_read_u32(refs + 8) != 0))) return false;
    *plan = (vk_component_motion_plan_t){
        data + rec.frames_off, rec.curve_off ? data + rec.curve_off : NULL,
        rec.duration_ms, rec.delay_ms, rec.iterations, rec.point_count,
        (vk_component_property_t)property, transition, layout, inputs
    };
    return true;
}

uint32_t vk_component_motion_count(const uint8_t *data, uint32_t size)
{
    vk_motion_table_t table;
    if(!vk_motion_open(data, size, &table)) return 0;
    return table.track_count;
}

bool vk_component_motion_get(const uint8_t *data, uint32_t size, uint32_t index,
                             vk_component_motion_plan_t *plan)
{
    vk_motion_table_t table;
    if(!vk_motion_open(data, size, &table)) return false;
    return vk_motion_decode_track(data, size, &table, index, plan);
}

static bool vk_motion_is_transition(const uint8_t *data, const vk_motion_table_t *table, uint32_t index)
{
    const uint8_t *record = data + table->tracks_off + index * VK_MOTION_RECORD;
    return (vk_wire_read_u32(record + VK_MOTION_REC_OFF_KIND) >> 31) != 0u;
}

#define VK_MOTION_PLAYBACK (VK_GUI_MOTION_PAUSE_WHEN | VK_GUI_MOTION_RUN_WHEN | VK_GUI_MOTION_CANCEL_WHEN)

static bool vk_motion_read_binding(const uint8_t *data, const vk_motion_table_t *table,
                                   uint32_t index, vk_component_motion_binding_t *out)
{
    if(index >= table->binding_count) return false;
    vk_component_motion_binding_t binding = vk_motion_decode_binding(
        data + table->bindings_off + index * VK_MOTION_BINDING);
    uint32_t flags = binding.trigger & VK_MOTION_PLAYBACK;
    uint32_t condition = binding.trigger ^ flags;
    if(binding.track_index >= table->track_count || condition > VK_COMPONENT_MOTION_TRIGGER_FOCUS) return false;
    if(flags && (vk_motion_is_transition(data, table, binding.track_index) ||
       (flags != VK_GUI_MOTION_PAUSE_WHEN &&
        (!condition || (flags != VK_GUI_MOTION_RUN_WHEN && flags != VK_GUI_MOTION_CANCEL_WHEN))))) return false;
    if(out != NULL) *out = binding;
    return true;
}

bool vk_component_motion_channels(const uint8_t *data, uint32_t size, uint64_t properties,
                                  uint32_t *bits, size_t words, uint32_t *out)
{
    vk_motion_table_t table;
    if(!bits || !out || words > SIZE_MAX / sizeof(*bits) ||
       !vk_motion_open(data, size, &table)) return false;
    uint32_t count = 0;
    for(unsigned property=0; properties; ++property, properties >>= 1) {
        if(!(properties & 1u)) continue;
        memset(bits, 0, words * sizeof(*bits));
        for(uint32_t i=0; i<table.binding_count; ++i) {
            vk_component_motion_binding_t b;
            if(!vk_motion_read_binding(data,&table,i,&b) || b.node_index / 32u >= words) return false;
            const uint8_t *rec = data + table.tracks_off + b.track_index * VK_MOTION_RECORD;
            if((vk_motion_decode_record(rec).kind & ~(UINT32_C(0x80000000) | VK_GUI_VIEWPORT_MOTION | VK_GUI_MOTION_INPUTS)) != property) continue;
            uint32_t *word = &bits[b.node_index >> 5];
            uint32_t mask = UINT32_C(1) << (b.node_index & 31u);
            if(!(*word & mask)) count++;
            *word |= mask;
        }
    }
    *out = count;
    return true;
}

uint32_t vk_component_motion_binding_count(const uint8_t *data, uint32_t size)
{
    vk_motion_table_t table;
    if(!vk_motion_open(data, size, &table)) return 0;
    for(uint32_t i = 0; i < table.binding_count; i++)
        if(!vk_motion_read_binding(data, &table, i, NULL)) return 0;
    return table.binding_count;
}

bool vk_component_motion_binding_get(const uint8_t *data, uint32_t size, uint32_t index,
                                     vk_component_motion_binding_t *out)
{
    vk_motion_table_t table;
    if(out == NULL || !vk_motion_open(data, size, &table)) return false;
    return vk_motion_read_binding(data, &table, index, out);
}

bool vk_component_motion_find(const uint8_t *data, uint32_t size, const char *name,
                              vk_component_motion_plan_t *plan)
{
    vk_motion_table_t table;
    if(!name || !plan || !vk_motion_open(data, size, &table)) return false;
    uint32_t id = vk_motion_hash(name);
    for(uint32_t i = 0; i < table.track_count; i++) {
        vk_motion_record_raw_t rec = vk_motion_decode_record(
            data + table.tracks_off + i * VK_MOTION_RECORD);
        if(rec.id != id) continue;
        return vk_motion_decode_track(data, size, &table, i, plan);
    }
    return false;
}

static int32_t vk_motion_value(const vk_component_motion_plan_t *plan, uint32_t index)
{
    return vk_motion_decode_point(plan->frames + index * VK_MOTION_POINT).value;
}

static int32_t vk_motion_curve(const uint8_t *curve, uint32_t fraction)
{
    if(!curve || fraction == VK_MOTION_ONE) return (int32_t)fraction;
    uint32_t scaled = fraction * VK_MOTION_CURVE_SEGMENTS;
    uint32_t index = scaled / VK_MOTION_ONE;
    uint32_t delta = scaled % VK_MOTION_ONE;
    const uint8_t *pair = curve + index * 2;
    uint16_t end_mark = vk_wire_read_u16(curve + VK_MOTION_CURVE_SEGMENTS * 2u);
    if(end_mark == VK_MOTION_CURVE_MARK_Q13) {
        int32_t left = vk_wire_read_i16(pair);
        int32_t right = vk_wire_read_i16(pair + 2);
        int64_t val_q13 = (int64_t)left * (int64_t)(VK_MOTION_ONE - delta) +
                          (int64_t)right * (int64_t)delta;
        int64_t half_d = val_q13 < 0 ? -(int64_t)VK_MOTION_ONE / 2 : (int64_t)VK_MOTION_ONE / 2;
        int64_t q13 = (val_q13 + half_d) / (int64_t)VK_MOTION_ONE;
        return (int32_t)(q13 * (int64_t)VK_MOTION_ONE / 8192);
    }
    uint32_t left = vk_wire_read_u16(pair);
    uint32_t right = vk_wire_read_u16(pair + 2);
    return (int32_t)((left * (VK_MOTION_ONE - delta) + right * delta) / VK_MOTION_ONE);
}

static int32_t vk_motion_clamp_scalar(vk_component_property_t property, int64_t value)
{
    switch(property) {
        case VK_COMPONENT_OFFSET_X:
        case VK_COMPONENT_OFFSET_Y:
        case VK_COMPONENT_SHADOW_X:
        case VK_COMPONENT_SHADOW_Y:
        case VK_COMPONENT_SHADOW_SPREAD:
            if(value < -32768) return -32768;
            if(value > 32767) return 32767;
            return (int32_t)value;
        case VK_COMPONENT_WIDTH:
        case VK_COMPONENT_HEIGHT:
            if(value < 0) return 0;
            if(value > 1073741823) return 1073741823;
            return (int32_t)value;
        case VK_COMPONENT_HIDDEN:
            return value != 0 ? 1 : 0;
        case VK_COMPONENT_RADIUS_TOP_LEFT:
        case VK_COMPONENT_RADIUS_TOP_RIGHT:
        case VK_COMPONENT_RADIUS_BOTTOM_RIGHT:
        case VK_COMPONENT_RADIUS_BOTTOM_LEFT:
        case VK_COMPONENT_SHADOW_SOFTNESS:
        case VK_COMPONENT_BACKDROP_BLUR:
            if(value < 0) return 0;
            if(value > 65535) return 65535;
            return (int32_t)value;
        case VK_COMPONENT_SHADOW_OPACITY:
        case VK_COMPONENT_SHADOW_RED:
        case VK_COMPONENT_SHADOW_GREEN:
        case VK_COMPONENT_SHADOW_BLUE:
        case VK_COMPONENT_OPACITY:
            if(value < 0) return 0;
            if(value > 255) return 255;
            return (int32_t)value;
        case VK_COMPONENT_SCALE_X:
        case VK_COMPONENT_SCALE_Y:
            if(value < 0) return 0;
            if(value > 4096) return 4096;
            return (int32_t)value;
        case VK_COMPONENT_ROTATE_X:
        case VK_COMPONENT_ROTATE_Y:
        case VK_COMPONENT_ROTATE:
            if(value < -36000) return -36000;
            if(value > 36000) return 36000;
            return (int32_t)value;
        default:
            return (int32_t)value;
    }
}

static int32_t vk_motion_mix(const uint8_t *curve, vk_component_property_t property,
                             int32_t from, int32_t to, uint32_t fraction)
{
    int32_t t = vk_motion_curve(curve, fraction);
    if(vk_component_property_is_color(property)) {
        uint32_t ct = t < 0 ? 0u : (t > (int32_t)VK_MOTION_ONE ? VK_MOTION_ONE : (uint32_t)t);
        uint32_t a = (uint32_t)from, b = (uint32_t)to, out = 0;
        uint32_t remain = VK_MOTION_ONE - ct;
        for(unsigned shift = 0; shift < 32u; shift += 8u) {
            uint32_t ca = (a >> shift) & 0xffu;
            uint32_t cb = (b >> shift) & 0xffu;
            uint32_t ch = (ca * remain + cb * ct + VK_MOTION_ONE / 2u) / VK_MOTION_ONE;
            out |= ch << shift;
        }
        return out <= INT32_MAX ? (int32_t)out
                                : INT32_MIN + (int32_t)(out - ((uint32_t)INT32_MAX + 1u));
    }
    int64_t scaled = (int64_t)((int64_t)to - from) * (int64_t)t;
    int64_t half = scaled < 0 ? -(int64_t)VK_MOTION_ONE / 2 : (int64_t)VK_MOTION_ONE / 2;
    return vk_motion_clamp_scalar(property, (int64_t)from + (scaled + half) / (int64_t)VK_MOTION_ONE);
}

/* Bounded scalar clock. Keep the original handoff value through reversals,
 * rounding only at the final property write. Legacy tables, keyframes and
 * layout timelines retain their original time domain. */
static bool vk_scalar_range(int32_t a)
{
    return a >= -131072 && a <= 131071;
}

static bool vk_scalar_eligible(const vk_component_motion_plan_t *p, int32_t current)
{
    return p->transition && (!p->layout || p->curve) && !vk_component_property_is_color(p->property) &&
           vk_scalar_range(current) && vk_scalar_range(vk_motion_value(p, 0)) &&
           vk_scalar_range(vk_motion_value(p, 1)) &&
           (!p->curve || vk_wire_read_u16(p->curve + 32) == VK_GUI_MOTION_BEZIER_Q27);
}

static int32_t vk_scalar_target(const vk_component_motion_t *m)
{
    return vk_motion_value(m->plan, m->reverse ? 0 : 1) * VK_SCALAR_ONE;
}

static inline int32_t vk_scalar_mul(int32_t a, int32_t b)
{
    int64_t p = (int64_t)a * b;
    return (int32_t)((p + (p < 0 ? -VK_CURVE_ONE / 2 : VK_CURVE_ONE / 2)) / VK_CURVE_ONE);
}

static inline int32_t vk_scalar_poly(int32_t a, int32_t b, int32_t c, int32_t t)
{
    return vk_scalar_mul(t, c + vk_scalar_mul(t, b + vk_scalar_mul(t, a)));
}

static int32_t vk_scalar_ease(const uint8_t *curve, int32_t f)
{
    if(!curve || f <= 0 || f >= VK_CURVE_ONE) return f;
    const int32_t a = (int32_t)vk_wire_read_u32(curve + 4), b = (int32_t)vk_wire_read_u32(curve + 8),
                  c = (int32_t)vk_wire_read_u32(curve + 12);
    int32_t l = 0, h = VK_CURVE_ONE, t = 0;
    for(unsigned i = 0; i < 27; i++) {
        t = l + (h - l) / 2;
        int32_t x = vk_scalar_poly(a, b, c, t);
        if(x < f)
            l = t;
        else if(x > f)
            h = t;
        else
            break;
    }
    int32_t y =
        vk_scalar_poly((int32_t)vk_wire_read_u32(curve + 16), (int32_t)vk_wire_read_u32(curve + 20),
                       (int32_t)vk_wire_read_u32(curve + 24), t);
    return y < 0 ? 0 : (y > VK_CURVE_ONE ? VK_CURVE_ONE : y);
}

static int32_t vk_scalar_progress(const vk_component_motion_t *m)
{
    const vk_component_motion_plan_t *p = m->plan;
    if(!m->u.scalar.factor) return VK_CURVE_ONE;
    if(m->u.scalar.elapsed < p->delay_ms) return 0;
    uint64_t elapsed = (uint64_t)(m->u.scalar.elapsed - p->delay_ms) * VK_CURVE_ONE;
    if(elapsed >= (uint64_t)p->duration_ms * m->u.scalar.factor) return VK_CURVE_ONE;
    uint64_t fraction = (elapsed + p->duration_ms / 2u) / p->duration_ms;
    if(m->u.scalar.factor != VK_CURVE_ONE)
        fraction = (fraction * VK_CURVE_ONE + m->u.scalar.factor / 2u) / m->u.scalar.factor;
    /* Only the exact elapsed-time comparison above may finish a track. */
    return fraction >= VK_CURVE_ONE ? VK_CURVE_ONE - 1 : (int32_t)fraction;
}

static int32_t vk_scalar_value(const vk_component_motion_t *m, int32_t progress)
{
    const int32_t from = m->u.scalar.from, target = vk_scalar_target(m);
    int64_t scaled = ((int64_t)target - from) * progress;
    return (int32_t)(from +
                     (scaled + (scaled < 0 ? -VK_CURVE_ONE / 2 : VK_CURVE_ONE / 2)) / VK_CURVE_ONE);
}

static int32_t vk_scalar_step(vk_component_motion_t *m, uint32_t now)
{
    if(!m->active) return vk_scalar_target(m);
    const uint32_t dt = now - m->last_ms;
    m->last_ms = now;
    m->u.scalar.elapsed = dt > UINT32_MAX - m->u.scalar.elapsed ? UINT32_MAX : m->u.scalar.elapsed + dt;
    int32_t f = vk_scalar_progress(m);
    if(f == VK_CURVE_ONE) {
        m->active = false;
        return vk_scalar_target(m);
    }
    return vk_scalar_value(m, vk_scalar_ease(m->plan->curve, f));
}

static void vk_scalar_takeover(vk_component_motion_t *m, int32_t from, int32_t previous, int32_t adjusted,
                               uint32_t remaining)
{
    m->u.scalar.from = from;
    m->u.scalar.adjusted = from;
    /* Reversing shortening factor: 1 - old_factor * (1 - eased_progress).
     * A new destination starts a full transition from the sampled value. */
    if(vk_scalar_target(m) == adjusted) {
        m->u.scalar.adjusted = previous;
        m->u.scalar.factor = VK_CURVE_ONE - remaining;
    }
    if(from == vk_scalar_target(m)) m->u.scalar.factor = 0;
}

void vk_component_motion_start(vk_component_motion_t *m, const vk_component_motion_plan_t *plan,
                               int32_t current, bool reversed, uint32_t now_ms)
{
    if(!plan->transition && reversed) {
        *m = (vk_component_motion_t){.plan = plan, .last_ms = now_ms, .active = false, .reverse = true};
        m->u.basic.from = current;
        m->u.basic.to = vk_motion_value(plan, 0);
        return;
    }
    *m = (vk_component_motion_t){.plan = plan, .last_ms = now_ms, .active = true, .reverse = reversed};
    m->precise = vk_scalar_eligible(plan, current);
    if(m->precise) {
        m->u.scalar.from = m->u.scalar.adjusted = current * VK_SCALAR_ONE;
        m->u.scalar.factor = VK_CURVE_ONE;
    } else {
        m->u.basic.from = current;
        m->u.basic.to = vk_motion_value(plan, plan->transition && reversed ? 0 : plan->frame_count - 1);
    }
}

bool vk_component_motion_inputs_fit(const vk_component_motion_plan_t *plan, uint32_t count)
{
    if(!plan->inputs) return true;
    const uint8_t *refs = plan->frames + plan->frame_count * VK_MOTION_POINT;
    for(unsigned i = 0; i < VK_GUI_MOTION_INPUT_BYTES; i += 4)
        if(vk_wire_read_u32(refs + i) > count) return false;
    return true;
}

static int32_t vk_motion_endpoint(vk_motion_point_raw_t pt, const uint8_t *refs, const int32_t *states)
{
    if(!(pt.stop & VK_GUI_MOTION_LINEAR_STOP)) return pt.value;
    int32_t n = states[vk_wire_read_u32(refs + 4) - 1u];
    int32_t d = states[vk_wire_read_u32(refs + 8) - 1u];
    int32_t a = (int16_t)pt.value, b = (int16_t)((uint32_t)pt.value >> 16);
    if(n <= 0 || d <= 0) return a;
    if(n >= d) return b;
    int64_t dx = (int64_t)(b - a) * n;
    return a + (int32_t)((dx + (dx < 0 ? -d / 2 : d / 2)) / d);
}

static bool vk_motion_sample(vk_component_motion_t *motion, uint32_t now_ms, int32_t *value, const int32_t *states)
{
    const vk_component_motion_plan_t *plan = motion->plan;
    if(!plan || !value) return false;
    if(motion->precise) {
        int32_t q = vk_scalar_step(motion, now_ms);
        /* Layout keys mark the start of each interval. Rounding an index
         * like a display property would enter the next interval early. */
        if(plan->layout) {
            *value = q / VK_SCALAR_ONE;
            return true;
        }
        int64_t rounded = (int64_t)q + (q < 0 ? -VK_SCALAR_ONE / 2 : VK_SCALAR_ONE / 2);
        *value = vk_motion_clamp_scalar(plan->property, rounded / VK_SCALAR_ONE);
        return true;
    }
    if(plan->curve && vk_wire_read_u16(plan->curve+32) == VK_GUI_MOTION_BEZIER_Q27) return false;
    if(!motion->active) {
        *value = motion->u.basic.to;
        return true;
    }
    motion->u.basic.elapsed_ms += (uint32_t)(now_ms - motion->last_ms);
    motion->last_ms = now_ms;
    if(motion->u.basic.elapsed_ms < plan->delay_ms) {
        *value = motion->u.basic.from;
        return plan->transition;
    }
    uint64_t time = motion->u.basic.elapsed_ms - plan->delay_ms;
    uint32_t duration = plan->duration_ms;
    const uint8_t *refs = NULL;
    if(plan->inputs) {
        if(!states) return false;
        refs = plan->frames + plan->frame_count * VK_MOTION_POINT;
        uint32_t slot = vk_wire_read_u32(refs);
        if(slot) {
            duration = (uint32_t)states[slot - 1u];
            if(!duration || duration > VK_COMPONENT_MAX_DURATION_MS) return false;
        }
    }
    if(!duration || (plan->iterations && time >= (uint64_t)plan->iterations * duration)) {
        motion->active = false;
        *value = motion->u.basic.to;
        return true;
    }
    uint32_t phase = (uint32_t)(time % duration);
    if(plan->transition) {
        uint32_t fraction = (uint32_t)((uint64_t)phase * VK_MOTION_ONE / plan->duration_ms);
        *value = vk_motion_mix(plan->curve, plan->property, motion->u.basic.from, motion->u.basic.to, fraction);
        return true;
    }

    uint64_t position = (uint64_t)phase * VK_MOTION_STOPS;
    uint32_t segment = 0;
    uint64_t start = 0;
    vk_motion_point_raw_t right = vk_motion_decode_point(plan->frames + VK_MOTION_POINT);
    uint64_t end = (uint64_t)(right.stop & ~VK_GUI_MOTION_LINEAR_STOP) * duration;
    while(position >= end) {
        start = end;
        segment++;
        right = vk_motion_decode_point(plan->frames + (segment + 1) * VK_MOTION_POINT);
        end = (uint64_t)(right.stop & ~VK_GUI_MOTION_LINEAR_STOP) * duration;
    }
    uint32_t fraction = (uint32_t)((position - start) * VK_MOTION_ONE / (end - start));
    vk_motion_point_raw_t left = vk_motion_decode_point(plan->frames + segment * VK_MOTION_POINT);
    *value = vk_motion_mix(plan->curve, plan->property, refs ? vk_motion_endpoint(left, refs, states) : left.value,
                           refs ? vk_motion_endpoint(right, refs, states) : right.value, fraction);
    return true;
}

bool vk_component_motion_sample(vk_component_motion_t *motion, uint32_t now_ms, int32_t *value)
{
    return vk_motion_sample(motion, now_ms, value, NULL);
}

/* One clock and one override per affected node, including the driver.
 * Property updates invalidate the previous and current subtree bounds.
 * Painting and hit testing consume the same overrides after the tick. */
static uint32_t vk_motion_layout_time(const vk_component_motion_t *m)
{
    uint32_t duration = m->plan->duration_ms;
    uint64_t elapsed = m->u.basic.elapsed_ms > m->plan->delay_ms ? m->u.basic.elapsed_ms - m->plan->delay_ms : 0;
    uint32_t t = elapsed < duration ? (uint32_t)elapsed : duration;
    return m->u.basic.to == vk_motion_value(m->plan, 0) ? duration - t : t;
}

static bool vk_motion_layout_apply(vk_gui_ctx_t *ctx, const vk_component_motion_t *m, int32_t sample)
{
    const uint8_t *data = m->plan->frames + 2u * VK_MOTION_POINT;
    uint32_t count = vk_wire_read_u32(data);
    uint32_t t = m->precise ? (uint32_t)sample : vk_motion_layout_time(m);
    uint32_t limit = m->precise ? (uint32_t)vk_motion_value(m->plan, 1) : m->plan->duration_ms;
    uint32_t node = VK_GUI_NONE32, start = 0;
    vk_gui_node_properties_t props;
    for(uint32_t i = 0; i < count; i++) {
        vk_gui_viewport_rule_t r;
        memcpy(&r, data + 4u + i*sizeof(r), sizeof(r));
        if(start <= t && t <= r.end) {
            uint32_t next = r.slot / 4u;
            if(node != next) {
                if(node != VK_GUI_NONE32 && !vk_gui_node_set_properties(ctx,node,&props)) return false;
                node = next;
                if(!vk_gui_node_get_properties(ctx,node,&props)) return false;
            }
            int32_t v = vk_layout_value(&r, (int32_t)(t - start));
            switch(r.slot & 3u) {
                case 0: props.offset_x = (int16_t)v; break;
                case 1: props.offset_y = (int16_t)v; break;
                case 2: props.width = v; props.width_enabled = true; break;
                case 3: props.height = v; props.height_enabled = true; break;
            }
        }
        start = r.end == limit ? 0u : r.end + 1u;
    }
    return node == VK_GUI_NONE32 || vk_gui_node_set_properties(ctx,node,&props);
}

static bool vk_motion_apply_bound(vk_component_motion_t *motion, uint32_t now_ms, vk_gui_ctx_t *ctx,
                                  vk_gui_node_ref_t target, vk_component_paint_t *paint, const int32_t *states)
{
    int32_t value;
    if(!motion->active) return true;
    if(!vk_motion_sample(motion, now_ms, &value, states))
        return motion->u.basic.elapsed_ms < motion->plan->delay_ms;
    if(motion->plan->layout ? vk_motion_layout_apply(ctx, motion, value)
       : vk_component_property_set(ctx, target, paint, motion->plan->property, value)) return true;
    motion->active = false;
    return false;
}

bool vk_component_motion_apply(vk_component_motion_t *motion, uint32_t now_ms, vk_gui_ctx_t *ctx,
                               vk_gui_node_ref_t target, vk_component_paint_t *paint)
{
    return vk_motion_apply_bound(motion, now_ms, ctx, target, paint, NULL);
}

static bool vk_motion_start_track(vk_component_animator_t *anim, vk_gui_ctx_t *ctx,
                                        vk_component_paint_t *paint, vk_gui_node_ref_t target,
                                        const vk_component_motion_plan_t *plan,
                                        bool reversed, uint32_t now_ms, uint8_t binding_state)
{
    if(anim == NULL || anim->tracks == NULL || anim->track_capacity == 0 ||
       plan == NULL || plan->frames == NULL || plan->frame_count < 2 ||
       (plan->inputs && (!anim->inputs || !vk_component_motion_inputs_fit(plan, anim->input_count))) ||
       (vk_component_property_uses_paint(plan->property) && (paint == NULL || paint->entries == NULL)))
        return false;

    /* Acquire samples the previous direction at now_ms. Keep its exact
     * timeline position instead of reading a rounded pixel width back. */
    vk_component_track_t *prior = NULL;
    if(plan->transition) {
        for(uint32_t i = 0; i < anim->track_capacity; ++i) {
            vk_component_track_t *p = &anim->tracks[i];
            if(p->active && p->is_motion && p->property == plan->property &&
               (plan->layout ? p->plan.frames == plan->frames : p->u.motion.precise) &&
               vk_gui_node_resolve(ctx, p->target) == vk_gui_node_resolve(ctx, target)) {
                prior = p;
                break;
            }
        }
    }
    vk_component_track_t *slot =
        vk_component_animator_acquire(anim, ctx, paint, target, plan->property, now_ms);
    if(slot == NULL) return false;
    int32_t current;
    if(!vk_component_property_get(ctx, target, paint, plan->property, &current)) {
        slot->active = false;
        return false;
    }
    uint32_t resume = 0;
    if(plan->layout && plan->curve) {
        /* Geometry has already been projected to integer pixels. Never
         * recover a shared progress value from a single rendered side. */
        current = vk_motion_value(plan, reversed ? 1 : 0);
    } else if(plan->layout && slot == prior) {
        uint32_t t = vk_motion_layout_time(&slot->u.motion);
        resume = reversed ? plan->duration_ms - t : t;
    }
    int32_t start = 0, previous = 0, adjusted = 0;
    uint32_t remaining = 0;
    bool eligible = vk_scalar_eligible(plan, current);
    if(!eligible && plan->curve && vk_wire_read_u16(plan->curve + 32) == VK_GUI_MOTION_BEZIER_Q27) {
        slot->active = false;
        return false;
    }
    bool take = slot == prior && slot->u.motion.active && eligible;
    if(take) {
        const vk_component_motion_t *old = &slot->u.motion;
        previous = vk_scalar_target(old);
        if(previous == vk_motion_value(plan, reversed ? 0 : 1) * VK_SCALAR_ONE) {
            slot->active = true;
            return true;
        }
        int32_t eased = vk_scalar_ease(old->plan->curve, vk_scalar_progress(old));
        start = vk_scalar_value(old, eased);
        adjusted = old->u.scalar.adjusted;
        remaining = (uint32_t)vk_scalar_mul(old->u.scalar.factor, VK_CURVE_ONE - eased);
    }
    slot->target = target;
    slot->property = plan->property;
    slot->is_motion = true;
    slot->bound = binding_state != 0;
    slot->plan = *plan;
    slot->motion_apply = vk_motion_apply_bound;
    vk_component_motion_start(&slot->u.motion, &slot->plan, current, reversed, now_ms);
    if(plan->layout && !plan->curve) slot->u.motion.u.basic.elapsed_ms = resume;
    if(take) vk_scalar_takeover(&slot->u.motion, start, previous, adjusted, remaining);
    slot->active = true;
    if((!plan->transition && (reversed || !plan->delay_ms)) ||
       (plan->transition && ((!plan->duration_ms && !plan->delay_ms) ||
                             (slot->u.motion.precise && !slot->u.motion.u.scalar.factor)))) {
        if(!vk_component_animator_sample_one(anim, slot, ctx, paint, now_ms)) return false;
    }
    slot->paused = binding_state == 2u;
    return true;
}

bool vk_component_animator_start_motion(vk_component_animator_t *anim, vk_gui_ctx_t *ctx,
                                        vk_component_paint_t *paint, vk_gui_node_ref_t target,
                                        const vk_component_motion_plan_t *plan,
                                        bool reversed, uint32_t now_ms)
{
    return vk_motion_start_track(anim, ctx, paint, target, plan, reversed, now_ms, 0u);
}

typedef struct {
    const uint8_t *states;
    uint32_t count;
} vk_motion_slice_query_t;

static uint8_t vk_motion_query_slice(const void *user, uint32_t node)
{
    const vk_motion_slice_query_t *q = (const vk_motion_slice_query_t *)user;
    if(q == NULL || q->states == NULL || node >= q->count) return 0u;
    return q->states[node];
}

static bool vk_motion_binding_matched(vk_component_state_query_fn query, const void *user,
                                      uint32_t node, uint32_t trigger)
{
    if(query == NULL) return false;
    return (query(user, node) & vk_component_state_flag(trigger)) != 0u;
}

/* A script or a transition may have taken the property since mount.
 * Only retire the particular CSS track that is leaving the tree. */
static bool vk_motion_control(vk_component_animator_t *anim, vk_gui_ctx_t *ctx,
                              vk_component_paint_t *paint, uint32_t node, const uint8_t *frames,
                              uint8_t state, uint32_t now_ms)
{
    for(uint32_t i = 0; i < anim->track_capacity; ++i) {
        vk_component_track_t *slot = &anim->tracks[i];
        if(slot->bound && slot->plan.frames == frames &&
           vk_gui_node_resolve(ctx, slot->target) == node) {
            if(!state) {
                /* Keyframes use the basic clock. Its starting value is the
                 * underlying style, which can differ from the first stop. */
                if(!vk_component_property_set(ctx, slot->target, paint, slot->property,
                                              slot->u.motion.u.basic.from)) return false;
                slot->active = slot->bound = slot->paused = false;
            } else if(slot->active) {
                if(slot->paused && slot->plan.inputs) {
                    slot->u.motion.last_ms = now_ms;
                    slot->paused = false;
                }
                if(!vk_component_animator_sample_one(anim, slot, ctx, paint, now_ms)) return false;
                slot->u.motion.last_ms = now_ms;
                slot->paused = state == 2u;
            }
            break;
        }
    }
    return true;
}

bool vk_component_animator_sync_state(vk_component_animator_t *anim, vk_gui_ctx_t *ctx,
                                      vk_component_state_query_fn query, const void *user,
                                      const uint8_t *vka, uint32_t vka_size,
                                      vk_component_paint_t *paint, uint32_t now_ms)
{
    vk_motion_table_t table;
    if(anim == NULL || ctx == NULL || ctx->h == NULL || !vk_motion_open(vka, vka_size, &table))
        return false;

    if(ctx->revision != anim->mounted_revision) {
        if(anim->bindings != NULL && anim->binding_capacity != 0)
            memset(anim->bindings, 0, anim->binding_capacity * sizeof(*anim->bindings));
        if(anim->tracks != NULL) {
            for(uint32_t i = 0; i < anim->track_capacity; i++) {
                vk_component_track_t *slot = &anim->tracks[i];
                if((slot->active || slot->bound) && vk_gui_node_resolve(ctx, slot->target) == VK_GUI_NONE32)
                    slot->active = slot->bound = slot->paused = false;
            }
        }
        anim->mounted_revision = ctx->revision;
    }

    if(table.binding_count == 0) return true;
    if(anim->bindings == NULL || table.binding_count > anim->binding_capacity) return false;

    /* Multi-property keyframes share the same visibility check. */
    uint32_t last_node = VK_GUI_NONE32;
    bool shown = false;

    for(uint32_t i = 0; i < table.binding_count; i++) {
        vk_component_motion_binding_t binding;
        if(!vk_motion_read_binding(vka, &table, i, &binding)) return false;
        if(binding.node_index >= ctx->h->node_count) return false;

        vk_component_binding_state_t *bstate = &anim->bindings[i];
        vk_gui_node_ref_t ref = vk_gui_node_ref(ctx, binding.node_index);

        bool transition = vk_motion_is_transition(vka, &table, binding.track_index);
        if(!transition || binding.trigger == VK_COMPONENT_MOTION_TRIGGER_ALWAYS) {
            /* Initial property writes use the transition bit and must run
             * exactly once, including on initially hidden nodes. */
            if(!transition && last_node != binding.node_index) {
                last_node = binding.node_index;
                shown = !vk_gui_node_is_hidden(ctx, last_node);
            }
            uint32_t flags = binding.trigger & VK_MOTION_PLAYBACK;
            uint32_t condition = binding.trigger ^ flags;
            bool hit = !condition || vk_motion_binding_matched(query, user, binding.node_index, condition);
            uint8_t state = 1u;
            if(!transition && (!shown || (!flags && !hit) || (flags == VK_GUI_MOTION_CANCEL_WHEN && hit)))
                state = 0u;
            else if((flags == VK_GUI_MOTION_PAUSE_WHEN && hit) || (flags == VK_GUI_MOTION_RUN_WHEN && !hit))
                state = 2u;
            if(bstate->initialized && bstate->active_state == state) {
                if(state != 2u) continue;
                const uint8_t *rec = vka + table.tracks_off + binding.track_index * VK_MOTION_RECORD;
                if(!(vk_wire_read_u32(rec + VK_MOTION_REC_OFF_KIND) & VK_GUI_MOTION_INPUTS)) continue;
            }
            vk_component_motion_plan_t plan;
            if(!vk_motion_decode_track(vka, vka_size, &table, binding.track_index, &plan))
                return false;
            if(bstate->active_state) {
                if(!vk_motion_control(anim, ctx, paint, binding.node_index, plan.frames, state, now_ms))
                    return false;
            } else if(state) {
                if(!vk_motion_start_track(anim, ctx, paint, ref, &plan, false, now_ms, transition ? 0u : state))
                    return false;
            }
            bstate->initialized = 1u;
            bstate->active_state = state;
            continue;
        }

        bool matched = vk_motion_binding_matched(query, user, binding.node_index, binding.trigger);
        uint8_t next_state = matched ? 1u : 0u;
        if(bstate->initialized && next_state == 0u && bstate->active_state == 1u) {
            bstate->active_state = 0u;
            vk_component_motion_plan_t plan;
            if(!vk_motion_decode_track(vka, vka_size, &table, binding.track_index, &plan))
                return false;
            bool cascaded = false;
            uint32_t cascade_idx = 0u;
            for(uint32_t j = 0; j < table.binding_count; j++) {
                if(j == i) continue;
                vk_component_motion_binding_t alt;
                if(!vk_motion_read_binding(vka, &table, j, &alt)) return false;
                if(alt.node_index != binding.node_index) continue;
                if(alt.trigger == VK_COMPONENT_MOTION_TRIGGER_ALWAYS) continue;
                if(!vk_motion_is_transition(vka, &table, alt.track_index)) continue;
                if(!vk_motion_binding_matched(query, user, alt.node_index, alt.trigger)) continue;
                vk_component_motion_plan_t alt_plan;
                if(!vk_motion_decode_track(vka, vka_size, &table, alt.track_index, &alt_plan))
                    return false;
                if(alt_plan.property == plan.property) {
                    cascade_idx = j;
                    cascaded = true;
                }
            }
            if(cascaded) {
                vk_component_motion_binding_t alt;
                vk_component_motion_plan_t alt_plan;
                if(!vk_motion_read_binding(vka, &table, cascade_idx, &alt) ||
                   !vk_motion_decode_track(vka, vka_size, &table, alt.track_index, &alt_plan))
                    return false;
                if(!vk_component_animator_start_motion(anim, ctx, paint, ref, &alt_plan, false, now_ms))
                    return false;
            }
            else if(!vk_component_animator_start_motion(anim, ctx, paint, ref, &plan, true, now_ms)) {
                return false;
            }
        }
    }

    for(uint32_t i = 0; i < table.binding_count; i++) {
        vk_component_motion_binding_t binding;
        if(!vk_motion_read_binding(vka, &table, i, &binding)) return false;
        if(binding.trigger == VK_COMPONENT_MOTION_TRIGGER_ALWAYS) continue;
        if(!vk_motion_is_transition(vka, &table, binding.track_index)) continue;

        vk_component_binding_state_t *bstate = &anim->bindings[i];
        vk_gui_node_ref_t ref = vk_gui_node_ref(ctx, binding.node_index);
        bool matched = vk_motion_binding_matched(query, user, binding.node_index, binding.trigger);
        uint8_t next_state = matched ? 1u : 0u;
        if(!bstate->initialized) {
            bstate->initialized = 1u;
            bstate->active_state = next_state;
            if(matched) {
                vk_component_motion_plan_t plan;
                if(!vk_motion_decode_track(vka, vka_size, &table, binding.track_index, &plan))
                    return false;
                if(!vk_component_animator_start_motion(anim, ctx, paint, ref, &plan, false, now_ms))
                    return false;
            }
        }
        else if(next_state != bstate->active_state) {
            bstate->active_state = next_state;
            vk_component_motion_plan_t plan;
            if(!vk_motion_decode_track(vka, vka_size, &table, binding.track_index, &plan))
                return false;
            if(!vk_component_animator_start_motion(anim, ctx, paint, ref, &plan, false, now_ms))
                return false;
        }
    }
    return true;
}

bool vk_component_animator_sync_states(vk_component_animator_t *anim, vk_gui_ctx_t *ctx,
                                       const uint8_t *states, uint32_t state_count,
                                       const uint8_t *vka, uint32_t vka_size,
                                       vk_component_paint_t *paint, uint32_t now_ms)
{
    const vk_motion_slice_query_t q = { .states = states, .count = state_count };
    return vk_component_animator_sync_state(anim, ctx, vk_motion_query_slice, &q,
                                            vka, vka_size, paint, now_ms);
}
