/* Resolve source contracts once per mount. The provider never sees a node. */
#include "vk_binding_internal.h"
#include "viewkiln/asset/vk_controls_blob.h"

static bool match_fields(const vk_collection_t *view, const vk_ctrl_record_t *h,
                         const vk_device_collection_t *c)
{
    if(view->capacity > c->capacity || (uint32_t)h->min_val != vk_app_hash_name(c->key))
        return false;
    for(int32_t i = 1; i <= h->max_val; ++i) {
        vk_ctrl_record_t f;
        if(!vk_controls_blob_get(view->plan, view->app->vkc.size,
                                 view->first + view->capacity + (uint32_t)i, &f)) return false;
        if(f.flags==4 && f.init_val) {
            uint32_t j=0;
            while(j<c->field_count && !(vk_app_hash_name(c->fields[j].name)==(uint32_t)f.init_val &&
                                        c->fields[j].kind==VK_DEVICE_TEXT)) j++;
            if(j==c->field_count) return false;
        }
        if(f.flags==4 || f.flags==5) {
            f.min_val=(int32_t)f.value_slot;
            f.flags=f.flags==4 ? 1u : 0u;
        }
        if(f.flags >= 2) continue;
        uint32_t j = 0;
        for(; j < c->field_count; ++j) {
            const vk_device_field_t *field = c->fields + j;
            if(vk_app_hash_name(field->name) == (uint32_t)f.min_val &&
               field->kind == (f.flags ? VK_DEVICE_TEXT : VK_DEVICE_I32)) break;
        }
        if(j == c->field_count) return false;
    }
    return true;
}

static bool bind_list(vk_device_session_t *s, const vk_device_storage_t *pool,
                      const vk_ctrl_record_t *h, uint32_t *next_key)
{
    if(!pool->collections || !pool->keys || !s->period_ms ||
       s->collection_count >= pool->collection_count || *next_key > pool->key_count ||
       (uint32_t)h->step > pool->key_count - *next_key) return false;
    for(uint32_t i = 0; i < s->catalog.count; ++i) {
        const vk_device_module_t *m = s->catalog.modules[i];
        for(uint32_t j = 0; j < m->collection_count; ++j) {
            const vk_device_collection_t *c = m->collections + j;
            if(vk_app_hash_name(c->name) != h->value_slot) continue;
            vk_collection_binding_t *b = s->collections + s->collection_count;
            if(!vk_collection_bind(&b->view, s->app, c->name, pool->keys + *next_key,
                                   pool->key_count - *next_key) || !match_fields(&b->view, h, c))
                return false;
            b->source = c;
            b->user = m->user;
            *next_key += b->view.capacity;
            ++s->collection_count;
            return true;
        }
    }
    return false;
}

static bool bind_route(vk_device_session_t *s, const vk_device_storage_t *pool,
                       const vk_ctrl_record_t *r)
{
    if(!r->flags) {
        for(uint32_t i = 0; i < s->count; ++i) {
            const vk_device_property_t *p = s->bindings[i].property;
            if(vk_app_hash_name(p->name) == r->value_slot)
                return vk_binding_uid(p, "sample.") == (uint32_t)r->min_val &&
                       vk_binding_uid(p, "absent.") == (uint32_t)r->max_val &&
                       vk_binding_uid(p, "device.") == (uint32_t)r->step;
        }
        return false;
    }
    if(!VK_ENABLE_VM || !pool->events || s->event_count >= pool->event_count || !s->app->has_vkb ||
       !vk_component_behavior_has_handler(&s->app->behavior, (uint32_t)r->min_val)) return false;
    for(uint32_t i = 0; i < s->catalog.count; ++i) {
        const vk_device_module_t *m = s->catalog.modules[i];
        for(uint32_t j = 0; j < m->event_count; ++j) {
            const vk_device_event_t *e = m->events + j;
            if(vk_app_hash_name(e->name) != r->value_slot) continue;
            vk_device_property_t type = {.name = e->name, .kind = e->kind};
            if(vk_binding_uid(&type, "event.") != (uint32_t)r->min_val) return false;
            s->events[s->event_count++] = (vk_event_binding_t){e, (uint32_t)r->min_val};
            return true;
        }
    }
    return false;
}

bool vk_device_session_open(vk_device_session_t *s, vk_app_t *app,
                            vk_device_catalog_t catalog, const vk_device_storage_t *pool,
                            uint32_t period_ms)
{
    if(!s) return false;
    vk_device_session_close(s);
    if(!pool) return false;
    int n = vk_device_bind(catalog, app, pool->properties, pool->property_count);
    if(n < 0 || (n && !period_ms)) return false;
    vk_device_session_t session = {
        .app = app, .catalog = catalog, .bindings = pool->properties, .count = (uint32_t)n,
        .collections = pool->collections, .events = pool->events,
        .period_ms = period_ms, .inputs = vk_device_inputs(catalog)
    };
    uint32_t next_key = 0;
    if(app->has_vkc) {
        vk_ctrl_record_t r;
        for(uint32_t i = 0; vk_controls_blob_get(app->vkc.bytes, app->vkc.size, i, &r); ++i) {
            if(r.kind == VK_CTRL_KIND_COLLECTION) {
                if(!bind_list(&session, pool, &r, &next_key)) return false;
                i += (uint32_t)(r.step + r.max_val);
            } else if(r.kind == VK_CTRL_KIND_DEVICE_SOURCE && !bind_route(&session, pool, &r))
                return false;
        }
    }
    *s = session;
    return true;
}

bool vk_device_session_publish(vk_device_session_t *s, const vk_device_event_t *event,
                               int32_t value, uint32_t now)
{
    if(!s || !vk_app_is_live(s->app) || !event ||
       (event->kind == VK_DEVICE_BOOL && (uint32_t)value > 1)) return false;
    for(uint32_t i = 0; i < s->event_count; ++i)
        if(s->events[i].source == event)
            return vk_app_dispatch(s->app, s->events[i].route, value, now);
    return false;
}
