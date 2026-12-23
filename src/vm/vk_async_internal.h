/* Private to vk_behavior.c. A wait never retains an operand stack, a scene
 * pointer or a pointer to the package in a transport-owned record. */
typedef char vk_frame_size_check[sizeof(vk_async_frame_t) == VK_BEHAVIOR_ASYNC_FRAME_BYTES ? 1 : -1];
typedef char vk_frame_pc_check[VK_BEHAVIOR_MAX_INSTRUCTIONS <= UINT16_MAX ? 1 : -1];

enum { AS_FREE, AS_NEW, AS_WAITING, AS_READY, AS_RESUMING, AS_NEXT, AS_DRAINING, AS_DISCARD };

static const uint8_t *async_data(const uint8_t *code, uint32_t instructions)
{
    return code + instructions * VK_BEHAVIOR_INSTRUCTION_SIZE;
}

static bool async_validate(const vk_component_behavior_program_t *p, const vk_async_port_t *port,
                           bool binding)
{
    const uint8_t *data = async_data(p->code, p->instructions);
    uint32_t offset = 0;
    if(p->tail) {
        if(p->tail < VK_BEHAVIOR_ASYNC_BUDGET_SIZE) return false;
        uint32_t slots = vk_wire_read_u32(data + VK_BEHAVIOR_ASYNC_BUDGET_SLOTS);
        if(!slots || slots > UINT32_MAX / sizeof(vk_async_frame_t)) return false;
        if(binding && (!port || !port->frames || port->capacity < slots ||
                       !port->start || !port->finish || !port->accepts)) return false;
        offset = VK_BEHAVIOR_ASYNC_BUDGET_SIZE;
    }
    for(uint32_t i = 0; i < p->instructions; ++i) {
        vk_behavior_inst_t ins = vk_behavior_decode_inst(p->code, i);
        if(ins.opcode != VK_BEHAVIOR_AWAIT) continue;
        if(!p->tail || ins.imm_u32 != offset || p->tail - offset <= VK_BEHAVIOR_ASYNC_OPERATION_SIZE ||
           !vk_wire_read_u32(data + offset + VK_BEHAVIOR_ASYNC_OPERATION_OWNER)) return false;
        offset += VK_BEHAVIOR_ASYNC_OPERATION_SIZE;
        const char *op = (const char *)(data + offset);
        const uint8_t *end = memchr(op, 0, p->tail - offset);
        if(!end || !*op || (binding && !port->accepts(port->user, op))) return false;
        offset = (uint32_t)(end - data) + 1u;
    }
    return offset == p->tail && (!offset || offset > VK_BEHAVIOR_ASYNC_BUDGET_SIZE);
}

static vk_async_key_t async_key(const vk_async_frame_t *f)
{
    return (vk_async_key_t){f->ticket, f->pc};
}

bool vk_async_pending(const vk_async_port_t *p)
{
    return p && p->first;
}

static void async_enqueue(vk_async_port_t *p, vk_async_frame_t *f)
{
    f->next = 0;
    uint32_t index = (uint32_t)(f - p->frames) + 1;
    if(p->last) p->frames[p->last - 1].next = index;
    else p->first = index;
    p->last = index;
}

bool vk_async_complete(vk_async_port_t *p, vk_async_key_t key, uint8_t outcome, int32_t value)
{
    if(!p || !p->frames || !key.ticket) return false;
    for(uint32_t i = 0; i < p->capacity; ++i) {
        vk_async_frame_t *f = &p->frames[i];
        if(f->ticket != key.ticket || f->pc != key.step) continue;
        if(f->state == AS_DRAINING) {
            f->state = AS_FREE;
            return true;
        }
        if(f->state != AS_WAITING) return false;
        /* One completion per outstanding wait. Intrusive FIFO cannot fill
         * independently of the pool. Never resume from a Host callback. */
        f->state = AS_READY;
        f->value = value;
        f->outcome = outcome;
        async_enqueue(p, f);
        return true;
    }
    return false;
}

static bool async_suspend(vk_component_behavior_t *b, vk_async_frame_t *f, uint32_t pc,
                          uint32_t offset, int32_t capture)
{
    vk_async_port_t *p = b->effect_host.async_port;
    if(!p || p->bound != b) return false;
    const uint8_t *desc = async_data(b->code, b->instruction_count) + offset;
    uint32_t owner = vk_wire_read_u32(desc + VK_BEHAVIOR_ASYNC_OPERATION_OWNER);
    if(f) {
        if(f->state != AS_RESUMING || f->owner != owner || pc <= f->pc) return false;
        f->state = AS_NEXT;
    } else {
        for(uint32_t i = 0; i < p->limit; ++i)
            if(p->frames[i].state == AS_FREE) { f = &p->frames[i]; break; }
        if(!f || p->serial == UINT32_MAX) {
            ++p->exhausted;
            return false;
        }
        *f = (vk_async_frame_t){.ticket = ++p->serial, .owner = owner, .state = AS_NEW};
    }
    f->pc = (uint16_t)pc;
    f->capture = capture;
    if(f->state == AS_NEW) async_enqueue(p, f);
    return true;
}

static void async_revoke(vk_async_port_t *p, uint32_t owner)
{
    for(uint32_t i = 0; i < p->limit; ++i) {
        vk_async_frame_t *f = &p->frames[i];
        if(owner && f->owner != owner) continue;
        if(f->state == AS_NEW) f->state = owner ? AS_DISCARD : AS_FREE;
        else if(f->state == AS_WAITING) {
            f->state = AS_DRAINING;
            p->finish(p->user, async_key(f), true);
        } else if(f->state == AS_READY || f->state == AS_NEXT) {
            f->state = f->state == AS_READY && owner ? AS_DISCARD : AS_FREE;
            p->finish(p->user, async_key(f), false);
        } else if(!owner && f->state == AS_DISCARD) f->state = AS_FREE;
    }
}

void vk_component_behavior_retire(vk_component_behavior_t *b)
{
    vk_async_port_t *p = b->effect_host.async_port;
    if(!p || p->bound != b) return;
    p->bound = NULL;
    async_revoke(p, 0);
    p->first = p->last = p->limit = 0;
}

bool vk_component_behavior_activate(vk_component_behavior_t *b)
{
    vk_async_port_t *p = b->effect_host.async_port;
    if(!p) return true;
    if(p->bound) return false;
    p->bound = b;
    p->limit = vk_wire_read_u32(async_data(b->code, b->instruction_count));
    return true;
}
