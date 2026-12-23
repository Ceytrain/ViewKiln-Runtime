#include <string.h>
#include "viewkiln/asset/vk_wire.h"
#include "viewkiln/vm/vk_behavior.h"

typedef struct {
    uint8_t operands, pop, push;
} vk_component_behavior_rule_t;

#define VK_BEHAVIOR_RULE(op, operands, pop, push) [op] = {operands, pop, push},
static const vk_component_behavior_rule_t vk_component_behavior_rules[VK_BEHAVIOR_OPCODE_COUNT] = {
    VK_BEHAVIOR_OPCODE_RULES(VK_BEHAVIOR_RULE)
};
#undef VK_BEHAVIOR_RULE

typedef struct {
    const uint8_t *uids, *initial, *handlers, *code;
    uint32_t states, nodes, handler_count, instructions;
#if VK_ENABLE_ASYNC
    uint32_t tail;
#endif
} vk_component_behavior_program_t;

/* Pack 5-bit stack depths (0..16, or 0x1f unvisited) so 4096 instructions
 * use 2561 B of temporary validation stack, shared with track bitmasks. */
#define VK_BEHAVIOR_DEPTH_UNVISITED 0x1fu
#define VK_BEHAVIOR_DEPTH_BYTES (((VK_BEHAVIOR_MAX_INSTRUCTIONS * 5u) + 7u) / 8u + 1u)
typedef char vk_behavior_depth_fit_check[VK_BEHAVIOR_MAX_STACK < VK_BEHAVIOR_DEPTH_UNVISITED ? 1 : -1];

typedef union {
    uint8_t depths[VK_BEHAVIOR_DEPTH_BYTES];
    uint64_t properties[VK_BEHAVIOR_MAX_NODES];
} vk_behavior_scratch_t;

typedef struct {
    uint32_t magic;
    uint32_t states;
    uint32_t nodes;
    uint32_t handlers;
    uint32_t instructions;
} vk_behavior_header_t;

typedef struct {
    uint32_t event_id;
    uint32_t entry_pc;
} vk_behavior_handler_t;

typedef struct {
    uint8_t opcode;
    uint8_t slot;
    uint8_t property;
    uint8_t reserved;
    uint32_t imm_u32;
    int32_t imm_i32;
} vk_behavior_inst_t;

static inline vk_behavior_header_t vk_behavior_decode_header(const uint8_t *program)
{
    return (vk_behavior_header_t){
        .magic        = vk_wire_read_u32(program + VK_BEHAVIOR_HEADER_MAGIC),
        .states       = vk_wire_read_u32(program + VK_BEHAVIOR_HEADER_STATE_COUNT),
        .nodes        = vk_wire_read_u32(program + VK_BEHAVIOR_HEADER_NODE_COUNT),
        .handlers     = vk_wire_read_u32(program + VK_BEHAVIOR_HEADER_HANDLER_COUNT),
        .instructions = vk_wire_read_u32(program + VK_BEHAVIOR_HEADER_INSTRUCTION_COUNT)
    };
}

static inline vk_behavior_handler_t vk_behavior_decode_handler(const uint8_t *handlers, uint32_t index)
{
    const uint8_t *entry = handlers + index * VK_BEHAVIOR_HANDLER_SIZE;
    return (vk_behavior_handler_t){
        .event_id = vk_wire_read_u32(entry + VK_BEHAVIOR_HANDLER_EVENT),
        .entry_pc = vk_wire_read_u32(entry + VK_BEHAVIOR_HANDLER_ENTRY)
    };
}

static inline vk_behavior_inst_t vk_behavior_decode_inst(const uint8_t *code, uint32_t pc)
{
    const uint8_t *ins = code + pc * VK_BEHAVIOR_INSTRUCTION_SIZE;
    uint32_t raw = vk_wire_read_u32(ins + VK_BEHAVIOR_INSTRUCTION_IMMEDIATE);
    return (vk_behavior_inst_t){
        .opcode   = ins[VK_BEHAVIOR_INSTRUCTION_OPCODE],
        .slot     = ins[VK_BEHAVIOR_INSTRUCTION_SLOT],
        .property = ins[VK_BEHAVIOR_INSTRUCTION_PROPERTY],
        .reserved = ins[VK_BEHAVIOR_INSTRUCTION_RESERVED],
        .imm_u32  = raw,
        .imm_i32  = vk_wire_i32_from_u32(raw)
    };
}

#if VK_ENABLE_ASYNC
#include "vk_async_internal.h"
#endif

static bool vk_component_behavior_open(vk_component_behavior_program_t *out,
                                       const uint8_t *program, uint32_t size)
{
    if(program == NULL || size < VK_BEHAVIOR_HEADER_SIZE) return false;
    vk_behavior_header_t hdr = vk_behavior_decode_header(program);
    if(hdr.magic != VK_BEHAVIOR_MAGIC ||
       hdr.states > VK_BEHAVIOR_MAX_STATES || hdr.nodes > VK_BEHAVIOR_MAX_NODES ||
       hdr.handlers == 0 || hdr.handlers > VK_BEHAVIOR_MAX_HANDLERS ||
       hdr.instructions == 0 || hdr.instructions > VK_BEHAVIOR_MAX_INSTRUCTIONS) return false;
    uint32_t required = VK_BEHAVIOR_HEADER_SIZE + VK_BEHAVIOR_NODE_SIZE * hdr.nodes +
        VK_BEHAVIOR_STATE_SIZE * hdr.states +
        VK_BEHAVIOR_HANDLER_SIZE * hdr.handlers + VK_BEHAVIOR_INSTRUCTION_SIZE * hdr.instructions;
#if VK_ENABLE_ASYNC
    if(size < required) return false;
#else
    if(size != required) return false;
#endif
    const uint8_t *uids = program + VK_BEHAVIOR_HEADER_SIZE;
    const uint8_t *initial = uids + VK_BEHAVIOR_NODE_SIZE * hdr.nodes;
    const uint8_t *entries = initial + VK_BEHAVIOR_STATE_SIZE * hdr.states;
    *out = (vk_component_behavior_program_t){
        uids, initial, entries, entries + VK_BEHAVIOR_HANDLER_SIZE * hdr.handlers,
        hdr.states, hdr.nodes, hdr.handlers, hdr.instructions
#if VK_ENABLE_ASYNC
        , size - required
#endif
    };
    return true;
}

static bool vk_component_behavior_operands(const vk_component_behavior_program_t *program,
                                           vk_behavior_inst_t ins, uint32_t pc, uint32_t end)
{
#if VK_ENABLE_ASYNC
    if(ins.opcode >= VK_BEHAVIOR_OPCODE_COUNT ||
       (ins.opcode >= VK_BEHAVIOR_AWAIT && !program->tail) ||
       (ins.opcode == VK_BEHAVIOR_REVOKE && !ins.imm_u32)) return false;
#else
    if(ins.opcode >= VK_BEHAVIOR_AWAIT) return false;
#endif
    switch(vk_component_behavior_rules[ins.opcode].operands) {
        case VK_BEHAVIOR_OPERAND_NONE:
            return ins.reserved == 0 && ins.slot == 0 && ins.property == 0 && ins.imm_u32 == 0;
        case VK_BEHAVIOR_OPERAND_LITERAL:
            return ins.reserved == 0 && ins.slot == 0 && ins.property == 0;
        case VK_BEHAVIOR_OPERAND_STATE:
            return ins.reserved == 0 && ins.slot < program->states && ins.property == 0 && ins.imm_u32 == 0;
        case VK_BEHAVIOR_OPERAND_BRANCH:
            return ins.reserved == 0 && ins.slot == 0 && ins.property == 0 &&
                   ins.imm_u32 > pc && ins.imm_u32 < end;
        case VK_BEHAVIOR_OPERAND_PROPERTY:
            return ins.reserved == 0 && ins.slot < program->nodes &&
                   ins.property < VK_COMPONENT_PROPERTY_COUNT && ins.imm_u32 == 0;
        case VK_BEHAVIOR_OPERAND_ANIMATION:
            return ins.reserved == 0 && ins.slot < program->nodes &&
                   ins.property < VK_COMPONENT_PROPERTY_COUNT &&
                   ins.imm_u32 <= VK_BEHAVIOR_MAX_DURATION_MS;
        case VK_BEHAVIOR_OPERAND_EFFECT:
            return (ins.reserved & ~VK_BEHAVIOR_EFFECT_NODE_TARGET) == 0 &&
                   ((ins.reserved & VK_BEHAVIOR_EFFECT_NODE_TARGET) == 0 || ins.slot < program->nodes);
        default:
            return false;
    }
}

static inline uint8_t vk_behavior_depth_get(const uint8_t *buf, uint32_t pc)
{
    uint32_t bit = pc * 5u, idx = bit >> 3, shift = bit & 7u;
    uint32_t word = (uint32_t)buf[idx] | ((uint32_t)buf[idx + 1u] << 8);
    return (uint8_t)((word >> shift) & 0x1fu);
}

static inline void vk_behavior_depth_set(uint8_t *buf, uint32_t pc, uint8_t val)
{
    uint32_t bit = pc * 5u, idx = bit >> 3, shift = bit & 7u;
    uint32_t mask = 0x1fu << shift;
    uint32_t word = (((uint32_t)buf[idx] | ((uint32_t)buf[idx + 1u] << 8)) & ~mask) |
                    (((uint32_t)val & 0x1fu) << shift);
    buf[idx] = (uint8_t)word;
    buf[idx + 1u] = (uint8_t)(word >> 8);
}

static bool vk_component_behavior_merge(uint8_t *depths, uint32_t pc, uint8_t next)
{
    uint8_t cur = vk_behavior_depth_get(depths, pc);
    if(cur != VK_BEHAVIOR_DEPTH_UNVISITED && cur != next) return false;
    vk_behavior_depth_set(depths, pc, next);
    return true;
}

static bool vk_component_behavior_valid(const vk_component_behavior_program_t *program,
                                        bool require_runtime, uint8_t *depths)
{
    for(uint32_t i = 0; i < program->nodes; i++) {
        uint32_t uid = vk_wire_read_u32(program->uids + i * VK_BEHAVIOR_NODE_SIZE + VK_BEHAVIOR_NODE_UID);
        if(uid == 0) return false;
        for(uint32_t j = 0; j < i; j++)
            if(vk_wire_read_u32(program->uids + j * VK_BEHAVIOR_NODE_SIZE + VK_BEHAVIOR_NODE_UID) == uid)
                return false;
    }

#if VK_ENABLE_ASYNC
    if(program->tail && !async_validate(program, NULL, false)) return false;
#endif
    memset(depths, 0xff, ((program->instructions * 5u) + 7u) / 8u + 1u);
    uint32_t first = 0;
    uint32_t input_index = vk_behavior_decode_handler(program->handlers, 0).entry_pc == VK_BEHAVIOR_COMMIT_ENTRY;
    for(uint32_t handler = 0; handler < program->handler_count; handler++) {
        vk_behavior_handler_t cur = vk_behavior_decode_handler(program->handlers, handler);
        /* Entry tags fail validation on old readers. Numeric application events
         * with the same ID and an ordinary PC keep their existing meaning. */
        bool key = handler == input_index && cur.event_id == VK_BEHAVIOR_KEY_EVENT &&
                   cur.entry_pc == (first | VK_BEHAVIOR_KEY_ENTRY_BIT);
        if(key && !program->states) return false;
        if(!key && cur.entry_pc != first &&
           !(handler == 0 && cur.event_id == 0 && cur.entry_pc == VK_BEHAVIOR_COMMIT_ENTRY))
            return false;
        uint32_t end = handler + 1 == program->handler_count ? program->instructions
            : vk_behavior_decode_handler(program->handlers, handler + 1).entry_pc;
        if(handler + 1 == input_index) end &= ~VK_BEHAVIOR_KEY_ENTRY_BIT;
        if(end <= first || end > program->instructions) return false;
        for(uint32_t previous = 0; previous < handler; previous++)
            if(vk_behavior_decode_handler(program->handlers, previous).event_id == cur.event_id)
                return false;
        if(vk_behavior_decode_inst(program->code, end - 1).opcode != VK_BEHAVIOR_RETURN)
            return false;

        vk_behavior_depth_set(depths, first, 0);
        for(uint32_t pc = first; pc < end; pc++) {
            vk_behavior_inst_t ins = vk_behavior_decode_inst(program->code, pc);
            if(!vk_component_behavior_operands(program, ins, pc, end)) return false;
            if(!key && ins.opcode == VK_BEHAVIOR_PAYLOAD && ins.imm_u32) return false;
            if(require_runtime &&
               (ins.opcode == VK_BEHAVIOR_SET_PROPERTY || ins.opcode == VK_BEHAVIOR_ANIMATE_PROPERTY) &&
               !vk_component_property_supported((vk_component_property_t)ins.property)) return false;
            uint8_t depth = vk_behavior_depth_get(depths, pc);
            if(depth == VK_BEHAVIOR_DEPTH_UNVISITED) continue;
            vk_component_behavior_rule_t rule = vk_component_behavior_rules[ins.opcode];
            if(depth < rule.pop) return false;
#if VK_ENABLE_ASYNC
            if(ins.opcode >= VK_BEHAVIOR_AWAIT) {
                bool commit = cur.entry_pc == VK_BEHAVIOR_COMMIT_ENTRY;
                if(commit != (ins.opcode == VK_BEHAVIOR_REVOKE) ||
                   (ins.opcode == VK_BEHAVIOR_AWAIT && depth != 1)) return false;
            }
#endif
            unsigned next = depth - rule.pop + rule.push;
            if(next > VK_BEHAVIOR_MAX_STACK) return false;
            if(ins.opcode == VK_BEHAVIOR_RETURN) {
                if(next != 0) return false;
                continue;
            }
            if(rule.operands == VK_BEHAVIOR_OPERAND_BRANCH &&
               !vk_component_behavior_merge(depths, ins.imm_u32, (uint8_t)next)) return false;
            if(ins.opcode != VK_BEHAVIOR_JUMP &&
               !vk_component_behavior_merge(depths, pc + 1, (uint8_t)next)) return false;
        }
        first = end;
    }
    return true;
}

static vk_component_behavior_capacity_t vk_component_behavior_requirements(
    const vk_component_behavior_program_t *format, uint64_t *properties)
{
    memset(properties, 0, format->nodes * sizeof(*properties));
    bool paint_nodes[VK_BEHAVIOR_MAX_NODES] = {0};
    vk_component_behavior_capacity_t needs = {
        .states = format->states, .nodes = format->nodes, .events = format->handler_count
    };
    for(uint32_t i = 0; i < format->instructions; i++) {
        vk_behavior_inst_t ins = vk_behavior_decode_inst(format->code, i);
        if(ins.opcode == VK_BEHAVIOR_EFFECT) {
            needs.uses_effects = true;
            continue;
        }
        if(ins.opcode != VK_BEHAVIOR_SET_PROPERTY && ins.opcode != VK_BEHAVIOR_ANIMATE_PROPERTY) continue;
        vk_component_property_t property = (vk_component_property_t)ins.property;
        uint64_t mask = UINT64_C(1) << (unsigned)property;
        if(ins.opcode == VK_BEHAVIOR_ANIMATE_PROPERTY && !(properties[ins.slot] & mask)) {
            properties[ins.slot] |= mask;
            needs.tracks++;
        }
        if(vk_component_property_uses_paint(property) && !paint_nodes[ins.slot]) {
            paint_nodes[ins.slot] = true;
            needs.paint_nodes++;
        }
    }
    return needs;
}

bool vk_component_behavior_capacity(const uint8_t *program, uint32_t size,
                                    vk_component_behavior_capacity_t *out)
{
    vk_component_behavior_program_t format;
    vk_behavior_scratch_t scratch;
    if(out == NULL || !vk_component_behavior_open(&format, program, size) ||
       !vk_component_behavior_valid(&format, false, scratch.depths)) return false;
    *out = vk_component_behavior_requirements(&format, scratch.properties);
    return true;
}

static bool vk_component_behavior_resolve(const vk_component_behavior_program_t *format,
                                          vk_gui_ctx_t *ctx, uint32_t root, bool uses_effects,
                                          const vk_behavior_effect_host_t *host, vk_gui_node_ref_t *nodes)
{
#if VK_ENABLE_ASYNC
    if(format->tail && !async_validate(format, host->async_port, true)) return false;
#endif
    if(uses_effects) {
        if(host->ops == NULL || host->ops->validate == NULL || host->ops->invoke == NULL)
            return false;
        for(uint32_t i = 0; i < format->instructions; i++) {
            vk_behavior_inst_t ins = vk_behavior_decode_inst(format->code, i);
            if(ins.opcode != VK_BEHAVIOR_EFFECT) continue;
            if(!host->ops->validate(host->self, ins.property, ins.reserved, ins.slot, ins.imm_u32))
                return false;
        }
    }

    for(uint32_t i = 0; i < format->nodes; i++) {
        uint32_t uid = vk_wire_read_u32(format->uids + VK_BEHAVIOR_NODE_SIZE * i + VK_BEHAVIOR_NODE_UID);
        uint32_t node = vk_gui_node_by_uid_in(ctx, root, uid);
        if(node == VK_GUI_NONE32 && root == 0u) node = vk_gui_node_by_uid(ctx, uid);
        if(node == VK_GUI_NONE32) return false;
        if(nodes != NULL) nodes[i] = vk_gui_node_ref(ctx, node);
    }

    return true;
}

bool vk_component_behavior_check_bindings(vk_gui_ctx_t *ctx, uint32_t root, const uint8_t *program,
                                         uint32_t size, const vk_behavior_effect_host_t *host)
{
    vk_component_behavior_program_t format;
    if(!host || !vk_component_behavior_open(&format, program, size)) return false;
    {
        uint8_t depths[VK_BEHAVIOR_DEPTH_BYTES];
        if(!vk_component_behavior_valid(&format, true, depths)) return false;
    }
    if(vk_gui_node_get(ctx, root) == NULL) return false;
    for(uint32_t i = 0; i < format.instructions; i++) {
        if(vk_behavior_decode_inst(format.code, i).opcode == VK_BEHAVIOR_EFFECT)
            return vk_component_behavior_resolve(&format, ctx, root, true, host, NULL);
    }
    return vk_component_behavior_resolve(&format, ctx, root, false, host, NULL);
}

bool vk_component_behavior_mount(vk_component_behavior_t *behavior, vk_gui_ctx_t *ctx,
                                 uint32_t root, const uint8_t *program, uint32_t size,
                                 const vk_component_behavior_storage_t *storage)
{
    vk_component_behavior_program_t format;
    vk_behavior_scratch_t scratch;
    if(!vk_component_behavior_open(&format, program, size) ||
       !vk_component_behavior_valid(&format, true, scratch.depths) || storage == NULL) return false;
    uint64_t *properties = scratch.properties;
    vk_component_behavior_capacity_t needs = vk_component_behavior_requirements(&format, properties);
    vk_gui_node_ref_t root_ref = vk_gui_node_ref(ctx, root);
    bool shared_anim = storage->animator != NULL;
    if(root_ref.session == NULL || needs.states > storage->state_capacity ||
       needs.nodes > storage->node_capacity || (needs.states != 0 && storage->states == NULL) ||
       (needs.nodes != 0 && storage->nodes == NULL) ||
       (!shared_anim && (needs.tracks > storage->track_capacity ||
                         (needs.tracks != 0 && storage->tracks == NULL))) ||
       (shared_anim && needs.tracks != 0 &&
        (storage->animator->tracks == NULL || storage->animator->track_capacity == 0)) ||
       (needs.paint_nodes != 0 && (storage->paint == NULL || storage->paint->entries == NULL ||
                                   needs.paint_nodes > storage->paint->capacity))) return false;

    if(!vk_component_behavior_resolve(&format, ctx, root, needs.uses_effects,
                                      &storage->effect_host, storage->nodes)) return false;

    for(uint32_t i = 0; i < format.states; i++)
        storage->states[i] = vk_wire_read_i32(format.initial + VK_BEHAVIOR_STATE_SIZE * i + VK_BEHAVIOR_STATE_INITIAL);
    uint32_t track = 0;
    for(uint32_t i = 0; i < format.nodes; i++) {
        vk_gui_node_ref_t target = storage->nodes[i];
        if(!shared_anim) {
            for(uint32_t property = 0; property < VK_COMPONENT_PROPERTY_COUNT; property++)
                if(properties[i] & (UINT64_C(1) << property))
                    storage->tracks[track++] = (vk_component_animation_t){
                        .target = target, .property = (vk_component_property_t)property
                    };
        }
    }

    if(shared_anim) {
        storage->animator->inputs = storage->states;
        storage->animator->input_count = format.states;
    }
    *behavior = (vk_component_behavior_t){
        .handlers = format.handlers, .code = format.code, .handler_count = format.handler_count,
        .instruction_count = format.instructions, .track_count = shared_anim ? 0 : needs.tracks,
        .root = root_ref, .states = storage->states, .nodes = storage->nodes,
        .tracks = shared_anim ? NULL : storage->tracks, .paint = storage->paint,
        .effect_host = storage->effect_host, .animator = storage->animator
    };
#if VK_ENABLE_ASYNC
    if(!format.tail) behavior->effect_host.async_port = NULL;
#endif
    return true;
}

void vk_component_behavior_unmount(vk_component_behavior_t *behavior)
{
#if VK_ENABLE_ASYNC
    vk_component_behavior_retire(behavior);
#endif
    for(uint32_t i = 0; i < behavior->track_count; i++)
        behavior->tracks[i].active = false;
    if(behavior->animator && behavior->animator->inputs == behavior->states) {
        /* Bound tracks must not reuse slots from a later VM mount. */
        for(uint32_t i = 0; i < behavior->animator->track_capacity; i++) {
            vk_component_track_t *slot = &behavior->animator->tracks[i];
            if(slot->is_motion && slot->plan.inputs)
                slot->active = slot->bound = slot->paused = false;
        }
        behavior->animator->inputs = NULL;
        behavior->animator->input_count = 0;
    }
    *behavior = (vk_component_behavior_t){0};
}

static void vk_component_behavior_event(vk_gui_ctx_t *ctx, uint32_t target, vk_gui_event_id_t id,
                                         const void *data, size_t size, void *user)
{
    vk_component_behavior_t *behavior = user;
    if(behavior->clock == NULL || target != vk_gui_node_resolve(ctx, behavior->root) ||
       (size != 0 && (data == NULL || size != sizeof(int32_t)))) return;
    int32_t payload = VK_BEHAVIOR_ABSENT_PAYLOAD;
    if(size != 0) memcpy(&payload, data, sizeof(payload));
    uint32_t now = behavior->clock(behavior->clock_user);
    vk_component_behavior_dispatch(behavior, ctx, id, payload, now);
}

bool vk_component_behavior_bindings(vk_component_behavior_t *behavior,
                                    vk_component_behavior_clock_t clock, void *user,
                                    vk_gui_event_binding_t *out, uint32_t capacity)
{
    if(behavior->root.session == NULL || clock == NULL ||
       out == NULL || capacity < behavior->handler_count) return false;
    behavior->clock = clock;
    behavior->clock_user = user;
    for(uint32_t i = 0; i < behavior->handler_count; i++) {
        vk_behavior_handler_t h = vk_behavior_decode_handler(behavior->handlers, i);
        out[i] = (vk_gui_event_binding_t){behavior->root.index, h.event_id, vk_component_behavior_event, behavior};
    }
    return true;
}

static bool vk_component_behavior_draw(vk_component_behavior_t *behavior, vk_gui_ctx_t *ctx,
                                       vk_behavior_inst_t ins, int32_t offset, uint32_t now)
{
    vk_gui_node_ref_t target = behavior->nodes[ins.slot];
    vk_component_property_t property = (vk_component_property_t)ins.property;
    if(behavior->animator != NULL) {
        if(ins.opcode == VK_BEHAVIOR_ANIMATE_PROPERTY) {
            return vk_component_animator_start_linear(behavior->animator, ctx, behavior->paint,
                                                      target, property, offset, ins.imm_u32, now);
        }
        return vk_component_animator_set_property(behavior->animator, ctx, behavior->paint,
                                                  target, property, offset);
    }
    vk_component_animation_t *track = NULL;
    for(uint32_t i = 0; i < behavior->track_count; i++) {
        if(behavior->tracks[i].target.index == target.index && behavior->tracks[i].property == property) {
            track = &behavior->tracks[i];
            break;
        }
    }
    if(ins.opcode == VK_BEHAVIOR_ANIMATE_PROPERTY) {
        return track != NULL && vk_component_animation_start(ctx, behavior->paint, track,
                                                             target, property, offset, ins.imm_u32, now);
    }
    if(!vk_component_property_set(ctx, target, behavior->paint, property, offset)) return false;
    if(track != NULL) track->active = false;
    return true;
}

static bool vk_component_behavior_execute(vk_component_behavior_t *behavior, vk_gui_ctx_t *ctx,
                                          uint32_t pc, int32_t payload, uint32_t now
#if VK_ENABLE_ASYNC
                                          , vk_async_frame_t *frame
#endif
                                          )
{
    int32_t stack[VK_BEHAVIOR_MAX_STACK];
    uint32_t depth = 0;
    while(pc < behavior->instruction_count) {
        vk_behavior_inst_t ins = vk_behavior_decode_inst(behavior->code, pc++);
        switch(ins.opcode) {
            case VK_BEHAVIOR_RETURN: return depth == 0;
#if VK_ENABLE_ASYNC
            case VK_BEHAVIOR_AWAIT:
                return depth == 1 && async_suspend(behavior, frame, pc, ins.imm_u32, stack[0]);
            case VK_BEHAVIOR_REVOKE:
                if(!behavior->effect_host.async_port || behavior->effect_host.async_port->bound != behavior) return false;
                async_revoke(behavior->effect_host.async_port, ins.imm_u32);
                break;
            case VK_BEHAVIOR_CAPTURE:
            case VK_BEHAVIOR_OUTCOME:
            case VK_BEHAVIOR_RESULT:
                if(!frame || depth == VK_BEHAVIOR_MAX_STACK) return false;
                stack[depth++] = ins.opcode == VK_BEHAVIOR_CAPTURE ? frame->capture :
                    ins.opcode == VK_BEHAVIOR_RESULT ? frame->value : frame->outcome;
                break;
#endif
            case VK_BEHAVIOR_PUSH:
            case VK_BEHAVIOR_LOAD:
            case VK_BEHAVIOR_PAYLOAD: {
                if(depth == VK_BEHAVIOR_MAX_STACK) return false;
                int32_t value = ins.imm_i32;
                if(ins.opcode == VK_BEHAVIOR_LOAD) value = behavior->states[ins.slot];
                if(ins.opcode == VK_BEHAVIOR_PAYLOAD)
                    value = ins.imm_u32 ? (int32_t)((uint32_t)payload & ins.imm_u32) : payload;
                stack[depth++] = value;
                break;
            }
            case VK_BEHAVIOR_NOT:
                if(depth == 0) return false;
                stack[depth - 1] = !stack[depth - 1];
                break;
            case VK_BEHAVIOR_ADD:
            case VK_BEHAVIOR_SUBTRACT:
            case VK_BEHAVIOR_EQUAL:
            case VK_BEHAVIOR_LESS: {
                if(depth < 2) return false;
                int32_t right = stack[--depth], left = stack[depth - 1];
                int64_t result;
                if(ins.opcode == VK_BEHAVIOR_ADD) result = (int64_t)left + right;
                else if(ins.opcode == VK_BEHAVIOR_SUBTRACT) result = (int64_t)left - right;
                else if(ins.opcode == VK_BEHAVIOR_EQUAL) result = left == right;
                else result = left < right;
                if(result < INT32_MIN || result > INT32_MAX) return false;
                stack[depth - 1] = (int32_t)result;
                break;
            }
            case VK_BEHAVIOR_JUMP:
                pc = ins.imm_u32;
                break;
            case VK_BEHAVIOR_IF_FALSE:
            case VK_BEHAVIOR_STORE:
            case VK_BEHAVIOR_SET_PROPERTY:
            case VK_BEHAVIOR_ANIMATE_PROPERTY:
            case VK_BEHAVIOR_EFFECT: {
                if(depth == 0) return false;
                int32_t operand = stack[--depth];
                if(ins.opcode == VK_BEHAVIOR_IF_FALSE) {
                    if(!operand) pc = ins.imm_u32;
                }
                else if(ins.opcode == VK_BEHAVIOR_STORE) behavior->states[ins.slot] = operand;
                else if(ins.opcode == VK_BEHAVIOR_EFFECT) {
                    if(behavior->effect_host.ops == NULL || behavior->effect_host.ops->invoke == NULL)
                        return false;
                    vk_gui_node_ref_t target_node = (ins.reserved & VK_BEHAVIOR_EFFECT_NODE_TARGET)
                        ? behavior->nodes[ins.slot] : (vk_gui_node_ref_t){0};
                    if(!behavior->effect_host.ops->invoke(behavior->effect_host.self, ctx,
                                                          ins.property, ins.reserved, target_node,
                                                          ins.slot, ins.imm_u32, operand))
                        return false;
                }
                else if(!vk_component_behavior_draw(behavior, ctx, ins, operand, now)) return false;
                break;
            }
            default: return false;
        }
    }
    return false;
}

#if VK_ENABLE_ASYNC
void vk_component_behavior_pump(vk_component_behavior_t *b, vk_gui_ctx_t *ctx, uint32_t now)
{
    vk_async_port_t *p = b->effect_host.async_port;
    if(!p || p->bound != b) return;
    /* Freeze the ready prefix. Even immediate completions yield to the caller. */
    uint32_t last = p->last;
    while(p->first) {
        uint32_t index = p->first;
        vk_async_frame_t *f = &p->frames[index - 1];
        p->first = f->next;
        if(!p->first) p->last = 0;
        if(f->state == AS_DISCARD) f->state = AS_FREE;
        else if(f->state == AS_READY) {
            f->state = AS_RESUMING;
            bool ok = vk_component_behavior_execute(b, ctx, f->pc, 0, now, f);
            if(f->state == AS_RESUMING) {
                f->state = AS_FREE;
                p->finish(p->user, async_key(f), false);
            }
            if(!ok || !vk_component_behavior_commit(b, ctx, now)) ++p->failed;
        }
        if(f->state == AS_NEW || f->state == AS_NEXT) {
            vk_behavior_inst_t ins = vk_behavior_decode_inst(b->code, f->pc - 1u);
            const uint8_t *op = async_data(b->code, b->instruction_count) + ins.imm_u32;
            f->state = AS_WAITING;
            p->start(p->user, async_key(f), (const char *)(op + VK_BEHAVIOR_ASYNC_OPERATION_SIZE));
        }
        if(index == last) break;
    }
}
#endif

static bool vk_behavior_enter(vk_component_behavior_t *b, vk_gui_ctx_t *ctx,
                              uint32_t pc, int32_t payload, uint32_t now)
{
#if VK_ENABLE_ASYNC
    return vk_component_behavior_execute(b, ctx, pc, payload, now, NULL);
#else
    return vk_component_behavior_execute(b, ctx, pc, payload, now);
#endif
}

bool vk_component_behavior_has_commit(const vk_component_behavior_t *behavior)
{
    return behavior && behavior->handler_count &&
           vk_behavior_decode_handler(behavior->handlers, 0).entry_pc == VK_BEHAVIOR_COMMIT_ENTRY;
}

bool vk_component_behavior_commit(vk_component_behavior_t *behavior, vk_gui_ctx_t *ctx, uint32_t now_ms)
{
    if(!vk_component_behavior_has_commit(behavior)) return true;
    return vk_gui_node_resolve(ctx, behavior->root) != VK_GUI_NONE32 &&
           vk_behavior_enter(behavior, ctx, 0, 0, now_ms);
}

bool vk_component_behavior_keydown(vk_component_behavior_t *b, vk_gui_ctx_t *ctx,
                                   uint32_t key, uint32_t mods, uint32_t now_ms)
{
    uint32_t i = vk_component_behavior_has_commit(b) ? 1u : 0u;
    if(i >= b->handler_count) return false;
    vk_behavior_handler_t h = vk_behavior_decode_handler(b->handlers, i);
    if(h.event_id != VK_BEHAVIOR_KEY_EVENT || !(h.entry_pc & VK_BEHAVIOR_KEY_ENTRY_BIT)) return false;
    if(vk_gui_node_resolve(ctx, b->root) == VK_GUI_NONE32) return false;
    uint32_t payload = (mods << VK_BEHAVIOR_KEY_MODIFIER_SHIFT) |
                       (key & ((1u << VK_BEHAVIOR_KEY_MODIFIER_SHIFT) - 1u));
    b->states[0] = 0;
    if(!vk_behavior_enter(b, ctx, h.entry_pc & ~VK_BEHAVIOR_KEY_ENTRY_BIT, (int32_t)payload, now_ms))
        return false;
    bool canceled = b->states[0] != 0;
    (void)vk_component_behavior_commit(b, ctx, now_ms);
    return canceled;
}

bool vk_component_behavior_has_handler(const vk_component_behavior_t *behavior, vk_gui_event_id_t id)
{
    if(!behavior) return false;
    for(uint32_t i = 0; i < behavior->handler_count; ++i) {
        vk_behavior_handler_t h = vk_behavior_decode_handler(behavior->handlers, i);
        if(h.event_id == id) return (h.entry_pc & VK_BEHAVIOR_KEY_ENTRY_BIT) == 0;
    }
    return false;
}

bool vk_component_behavior_dispatch(vk_component_behavior_t *behavior, vk_gui_ctx_t *ctx,
                                    vk_gui_event_id_t id, int32_t payload, uint32_t now_ms)
{
    if(vk_gui_node_resolve(ctx, behavior->root) == VK_GUI_NONE32) return false;
    for(uint32_t i = 0; i < behavior->handler_count; i++) {
        vk_behavior_handler_t h = vk_behavior_decode_handler(behavior->handlers, i);
        if(h.event_id == id)
            return !(h.entry_pc & VK_BEHAVIOR_KEY_ENTRY_BIT) &&
                   vk_behavior_enter(behavior, ctx, h.entry_pc, payload, now_ms) &&
                   vk_component_behavior_commit(behavior, ctx, now_ms);
    }
    return false;
}

bool vk_component_behavior_tick(vk_component_behavior_t *behavior, vk_gui_ctx_t *ctx, uint32_t now_ms)
{
    if(vk_gui_node_resolve(ctx, behavior->root) == VK_GUI_NONE32) return false;
    bool ok = true;
    for(uint32_t i = 0; i < behavior->track_count; i++)
        if(!vk_component_animation_sample(ctx, behavior->paint, &behavior->tracks[i], now_ms)) ok = false;
    return ok;
}
