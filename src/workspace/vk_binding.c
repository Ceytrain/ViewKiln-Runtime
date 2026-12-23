#include "vk_binding_internal.h"

/* Only legacy DeviceMetric slots carry the historical boolean visual convention.
 * Cache a unique destination at mount. Multiple pages or large indices use the
 * original bounded walk. Scalar event subscriptions never inspect GUI nodes. */
static bool metric_target(const vk_gui_node_t *n, uint32_t slot)
{
    return (n->flags & VK_GUI_NODE_FLAG_DYNAMIC) && n->text == slot;
}

static uint16_t metric_node(const vk_app_t *app, uint32_t slot)
{
    uint16_t found = UINT16_MAX;
    for(uint32_t i = 0; i < app->gui.h->node_count; ++i) {
        if(!metric_target(&app->gui.nodes[i], slot)) continue;
        if(found != UINT16_MAX || i >= UINT16_MAX) return UINT16_MAX;
        found = (uint16_t)i;
    }
    return found;
}

int vk_device_bind(vk_device_catalog_t c, vk_app_t *app, vk_device_binding_t *out, uint32_t capacity)
{
    if(!app || !app->mounted || !vk_device_validate(c, NULL, 0)) return -1;
    uint32_t used = 0;
    for(uint32_t i = 0; i < c.count; ++i) {
        const vk_device_module_t *m = c.modules[i];
        for(uint32_t j = 0; j < m->property_count; ++j) {
            const vk_device_property_t *p = &m->properties[j];
            vk_device_binding_t b = {.property = p, .user = m->user};
            if(!vk_app_text_slot(app, vk_binding_uid(p, "device."), &b.slot)) b.slot = VK_GUI_NONE32;
            if(VK_ENABLE_VM && app->has_vkb && (p->kind == VK_DEVICE_I32 || p->kind == VK_DEVICE_BOOL)) {
                uint32_t sample = vk_binding_uid(p, "sample."), absent = vk_binding_uid(p, "absent.");
                /* Require a pair. An unrelated click handler alone is never a subscription. */
                if(vk_component_behavior_has_handler(&app->behavior, sample) &&
                   vk_component_behavior_has_handler(&app->behavior, absent)) {
                    if(!sample || !absent || sample == absent) return -1;
                    for(uint32_t k = 0; k < used; ++k)
                        if(out[k].sample_event == sample || out[k].absent_event == absent ||
                           out[k].sample_event == absent || out[k].absent_event == sample) return -1;
                    b.sample_event = sample;
                    b.absent_event = absent;
                }
            }
#if VK_ENABLE_SERIES
            if(p->kind == VK_DEVICE_I32 && app->series_count) {
                uint32_t source = vk_binding_uid(p, "sample.");
                if(vk_app_series(app, source)) b.sample_event = source;
            }
#endif
            if(!b.sample_event && b.slot == VK_GUI_NONE32) continue;
            if(!out || used >= capacity) return -1;
            if(b.slot != VK_GUI_NONE32 && p->kind == VK_DEVICE_BOOL)
                b.metric_node = metric_node(app, b.slot);
            out[used++] = b;
        }
    }
    return (int)used;
}

static const char *decimal(char *end, int32_t v, unsigned digits)
{
    uint32_t u = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
    *--end = '\0';
    unsigned n = 0;
    do {
        if(digits && n == digits) *--end = '.';
        *--end = (char)('0' + u % 10u);
        u /= 10u;
        ++n;
    } while(u || n <= digits);
    if(v < 0) *--end = '-';
    return end;
}

static bool legacy_metric(vk_app_t *app, const vk_device_binding_t *b, const vk_device_value_t *v)
{
    const vk_device_property_t *p = b->property;
    char buf[16];
    const char *s = b->status == VK_DEVICE_STALE ? "..." : "--";
    if(b->status == VK_DEVICE_OK)
        s = p->kind == VK_DEVICE_TEXT ? v->text : decimal(buf + sizeof(buf), v->number, p->digits);
    if(p->kind == VK_DEVICE_BOOL) {
        bool checked = b->status == VK_DEVICE_OK && v->number == 1;
        if(b->metric_node != UINT16_MAX) {
            (void)vk_component_policy_set_checked(&app->policy, b->metric_node, checked);
        } else {
            for(uint32_t j = 0; j < app->gui.h->node_count; ++j)
                if(metric_target(&app->gui.nodes[j], b->slot))
                    (void)vk_component_policy_set_checked(&app->policy, j, checked);
        }
    }
    return vk_app_set_text(app, b->slot, s);
}

bool vk_device_sample(vk_app_t *app, vk_device_binding_t *bindings, uint32_t count)
{
    if(!app || !app->mounted || (count && !bindings) || count > VK_HOST_CAP_MAX) return false;
    bool ok = true;
    for(uint32_t i = 0; i < count; ++i) {
        vk_device_binding_t *b = &bindings[i];
        vk_device_value_t value;
        if(!b->property || !b->property->read) return false;
        bool changed = vk_device_poll(b, &value);
#if VK_ENABLE_SERIES
        /* Equal readings still occupy distinct time samples. Scalar effects
         * retain their own change detection and never run on a repaint. */
        if(b->status == VK_DEVICE_OK && b->sample_event && app->series_count &&
           vk_app_series(app, b->sample_event) &&
           !vk_app_series_push(app, b->sample_event, app->now_ms, value.number)) ok = false;
#endif
        if(!changed) continue;
        bool delivered = b->slot == VK_GUI_NONE32 || legacy_metric(app, b, &value);
        if(b->absent_event) {
            bool valid = b->status == VK_DEVICE_OK;
            if(!vk_app_dispatch(app, valid ? b->sample_event : b->absent_event,
                                valid ? value.number : 0, app->now_ms)) delivered = false;
        }
        if(!delivered) {
            b->sampled = false; /* Retry even if the next read is identical. */
            ok = false;
        }
    }
    return ok;
}

void vk_device_session_close(vk_device_session_t *s)
{
    if(s) memset(s, 0, sizeof(*s));
}

bool vk_device_session_bind(vk_device_session_t *s, vk_app_t *app,
                            vk_device_catalog_t catalog, vk_device_binding_t *storage,
                            uint32_t capacity, uint32_t period_ms)
{
    /* Existing applications may own the collection bindings separately. */
    if(!s) return false;
    vk_device_session_close(s);
    int n = vk_device_bind(catalog, app, storage, capacity);
    if(n < 0 || (n && !period_ms)) return false;
    s->app = app;
    s->catalog = catalog;
    s->bindings = storage;
    s->count = (uint32_t)n;
    s->inputs = vk_device_inputs(catalog);
    s->period_ms = period_ms;
    return true;
}

bool vk_device_session_tick(vk_device_session_t *s, uint32_t now)
{
    if(!s || !vk_app_is_live(s->app)) return false;
    (void)vk_app_step(s->app, now, NULL, NULL);
    return vk_device_session_update(s, now);
}

bool vk_device_session_update(vk_device_session_t *s, uint32_t now)
{
    if(!s || !vk_app_is_live(s->app)) return false;
    if((!s->count && !s->collection_count) || (s->started && now - s->last_ms < s->period_ms)) return true;
    /* After a stall, read once at the current time. Never fabricate missed data. */
    s->last_ms = now;
    s->started = true;
    return vk_device_session_sample(s, UINT32_MAX, UINT32_MAX);
}

bool vk_device_session_sample(vk_device_session_t *s, uint32_t properties, uint32_t collections)
{
    if(!s || !vk_app_is_live(s->app) || s->count > 32 || s->collection_count > 32)
        return false;
    bool ok = true;
    for(uint32_t i = 0; i < s->count; ++i) {
        if((properties & (UINT32_C(1) << i)) && !vk_device_sample(s->app, s->bindings+i, 1))
            ok = false;
    }
    for(uint32_t i = 0; i < s->collection_count; ++i) {
        if(!(collections & (UINT32_C(1) << i))) continue;
        vk_collection_binding_t *b = s->collections + i;
        vk_snapshot_t snapshot = {0};
        if(!b->source->read(b->user, b->view.capacity, &snapshot) ||
           !vk_collection_offer(&b->view, snapshot.rows, snapshot.count, snapshot.total, snapshot.revision)) {
            ok = false;
            continue;
        }
        if(!vk_collection_apply(&b->view)) {
            /* Never retain provider storage outside its tick. */
            b->view.pending = NULL;
            b->view.queued = false;
            ok = false;
        }
    }
    return ok;
}

bool vk_device_session_input(vk_device_session_t *s, uint32_t source,
                             const vk_backend_event_t *event, uint32_t now)
{
    return s && vk_app_is_live(s->app) && vk_device_input(s->app, s->inputs, source, event, now);
}

void vk_device_session_signal(void *user, uint32_t id, int32_t value)
{
    vk_device_session_t *s = user;
    if(s && vk_app_is_live(s->app))
        (void)vk_device_command(s->catalog, s->app, id, value);
}
