#include "vk_binding_internal.h"

const char *vk_device_type(vk_device_kind_t kind)
{
    static const char *const names[] = {"i32", "bool", "fixed", "enum", "text"};
    return (unsigned)kind <= VK_DEVICE_TEXT ? names[kind] : NULL;
}

static bool add_name(uint32_t *ids, uint32_t *used, const char *name)
{
    if(!name || !*name || *used >= VK_HOST_CAP_MAX) return false;
    uint32_t id = vk_app_hash_name(name);
    if(!id) return false;
    for(uint32_t i = 0; i < *used; ++i) if(ids[i] == id) return false;
    ids[(*used)++] = id;
    return true;
}

static bool valid_path(const char *s)
{
    if(!s || !*s || *s == '.') return false;
    for(unsigned i = 0; s[i]; ++i) {
        char c = s[i];
        if(i >= 63 || (c == '.' && (!s[i+1] || s[i+1] == '.'))) return false;
        if(c != '.' && c != '_' && c != '-' && !(c >= '0' && c <= '9') &&
           !(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z')) return false;
    }
    return true;
}

static bool valid_collection(const vk_device_collection_t *c)
{
    if(!valid_path(c->name) || !c->read || !c->fields || !c->key ||
       !c->capacity || c->capacity > 32 || c->field_count > 16) return false;
    bool key = false;
    uint32_t ids[16];
    for(uint32_t i = 0; i < c->field_count; ++i) {
        const vk_device_field_t *f = &c->fields[i];
        if(!valid_path(f->name) || strpbrk(f->name, ".-") ||
           (*f->name >= '0' && *f->name <= '9') ||
           (f->kind != VK_DEVICE_I32 && f->kind != VK_DEVICE_TEXT)) return false;
        ids[i] = vk_app_hash_name(f->name);
        if(!ids[i]) return false;
        for(uint32_t k = 0; k < i; ++k) if(ids[k] == ids[i]) return false;
        if(!strcmp(f->name, c->key)) key = f->kind == VK_DEVICE_I32;
    }
    return key;
}

bool vk_device_validate(vk_device_catalog_t c, const vk_host_cap_t *legacy, uint32_t count)
{
    uint32_t ids[VK_HOST_CAP_MAX], used = 0;
    uint32_t slots[VK_HOST_CAP_MAX], slot_count = 0;
    if(c.count > VK_HOST_CAP_MAX || (c.count && !c.modules)) return false;
    for(uint32_t i = 0; i <= c.count; ++i) {
        const vk_host_cap_t *caps = legacy;
        uint32_t n = count;
        if(i) {
            const vk_device_module_t *m = c.modules[i-1];
            if(!m || !valid_path(m->name) || (m->inputs & ~31u)) return false;
            for(uint32_t j = 0; j + 1 < i; ++j)
                if(!strcmp(c.modules[j]->name, m->name)) return false;
            if(m->property_count && !m->properties) return false;
            for(uint32_t j = 0; j < m->property_count; ++j) {
                const vk_device_property_t *p = &m->properties[j];
                if(!valid_path(p->name) || !add_name(ids, &used, p->name) ||
                   !vk_device_type(p->kind) || !p->read || p->digits > 9 ||
                   (p->digits != 0) != (p->kind == VK_DEVICE_FIXED)) return false;
                uint32_t uid = vk_binding_uid(p, "device.");
                if(uid == 0 || uid == VK_GUI_NONE32) return false;
                for(uint32_t k = 0; k < slot_count; ++k) if(slots[k] == uid) return false;
                slots[slot_count++] = uid;
            }
            if((m->collection_count && !m->collections) || (m->event_count && !m->events))
                return false;
            for(uint32_t j = 0; j < m->collection_count; ++j) {
                const vk_device_collection_t *list = m->collections + j;
                if(!valid_collection(list) || !add_name(ids, &used, list->name)) return false;
            }
            for(uint32_t j = 0; j < m->event_count; ++j) {
                const vk_device_event_t *event = m->events + j;
                if(!valid_path(event->name) || !add_name(ids, &used, event->name) ||
                   (event->kind != VK_DEVICE_I32 && event->kind != VK_DEVICE_BOOL)) return false;
            }
            caps = m->commands;
            n = m->command_count;
        }
        if(n > VK_HOST_CAP_MAX - used || (n && !caps)) return false;
        for(uint32_t j = 0; j < n; ++j)
            if(!add_name(ids, &used, caps[j].name) || (unsigned)caps[j].arg_type > VK_HOST_CAP_ARG_I32 ||
               (i && !caps[j].handler)) return false;
    }
    return true;
}

bool vk_device_command(vk_device_catalog_t c, vk_app_t *app, uint32_t id, int32_t value)
{
    for(uint32_t i = 0; i < c.count; ++i) {
        const vk_device_module_t *m = c.modules[i];
        for(uint32_t j = 0; j < m->command_count; ++j) {
            const vk_host_cap_t *cap = &m->commands[j];
            if(vk_app_hash_name(cap->name) == id) {
                cap->handler(app, value, m->user);
                return true;
            }
        }
    }
    return false;
}

uint32_t vk_device_inputs(vk_device_catalog_t c)
{
    uint32_t mask = 0;
    for(uint32_t i = 0; i < c.count; ++i) mask |= c.modules[i]->inputs;
    return mask;
}

bool vk_device_input(vk_app_t *app, uint32_t enabled, uint32_t source,
                     const vk_backend_event_t *e, uint32_t now)
{
    return (enabled & source) && vk_app_input(app, source, e, now);
}

bool vk_device_poll(vk_device_binding_t *b, vk_device_value_t *out)
{
    if(!b || !b->property || !b->property->read || !out) return false;
    const vk_device_property_t *p = b->property;
    memset(out, 0, sizeof(*out));
    vk_device_status_t status = p->read(b->user, out);
    bool text = p->kind == VK_DEVICE_TEXT;
    if((unsigned)status > VK_DEVICE_STALE ||
       (status == VK_DEVICE_OK && ((text && !memchr(out->text, 0, sizeof(out->text))) ||
        (p->kind == VK_DEVICE_BOOL && (uint32_t)out->number > 1u))))
        status = VK_DEVICE_UNAVAILABLE;
    if(status != VK_DEVICE_OK) memset(out, 0, sizeof(*out));
    /* Do not reserve a string buffer per property. Text equality lives at the destination. */
    if(b->sampled && status == b->status &&
       (status != VK_DEVICE_OK || (!text && b->last == out->number))) return false;
    b->status = status;
    if(!text) b->last = out->number;
    b->sampled = true;
    return true;
}
