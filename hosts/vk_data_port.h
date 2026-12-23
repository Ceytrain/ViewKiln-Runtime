/* Optional data port. Only the UI context owns the session, clock and routes.
 * Producers hold a generation ticket and a persistent queue, never app pointers. */
#ifndef VK_DATA_PORT_H
#define VK_DATA_PORT_H
#include "viewkiln/workspace/vk_device.h"

typedef struct { uint32_t id, period_ms, group; } vk_sample_rule_t;
typedef struct {
    uint32_t properties, collections, period_ms, last_ms;
    bool started;
} vk_sample_group_t;

typedef struct { uint32_t id; int32_t value; } vk_post_t;
typedef struct {
    vk_post_t *items;
    uint32_t capacity;
    /* Both hooks or neither. No hooks only for a single execution context.
     * Use a task-safe lock for multiple producers. No dispatch under lock. */
    void (*enter)(void *);
    void (*leave)(void *);
    void *user;
    uint32_t head, count, peak, overflow, discarded, generation;
    bool open, staged; /* Reserved during binding, no producer tickets yet. */
    const vk_event_binding_t *routes;
    uint32_t route_count;
} vk_inbox_t;
typedef struct { vk_inbox_t *queue; uint32_t generation; } vk_sender_t;
typedef enum { VK_POST_OK, VK_POST_FULL, VK_POST_CLOSED, VK_POST_INVALID } vk_post_result_t;

static inline void vk_inbox_enter(vk_inbox_t *q) { if(q->enter) q->enter(q->user); }
static inline void vk_inbox_leave(vk_inbox_t *q) { if(q->leave) q->leave(q->user); }

/* Acquire once on mount or when starting a producer. The queue (including its
 * lock) must outlive all senders. An old ticket cannot address a new page. */
static inline vk_sender_t vk_inbox_sender(vk_inbox_t *q)
{
    vk_sender_t s={NULL,0};
    if(!q || !!q->enter != !!q->leave) return s;
    vk_inbox_enter(q);
    if(q->open && !q->staged) { s.queue=q; s.generation=q->generation; }
    vk_inbox_leave(q);
    return s;
}

static inline vk_post_result_t vk_sender_post(vk_sender_t s, const vk_device_event_t *source, int32_t value)
{
    vk_inbox_t *q=s.queue;
    if(!q) return VK_POST_CLOSED;
    vk_inbox_enter(q);
    vk_post_result_t r=VK_POST_CLOSED;
    if(q->open && !q->staged && s.generation==q->generation) {
        r=VK_POST_INVALID;
        for(uint32_t i=0; i<q->route_count; ++i) {
            if(q->routes[i].source!=source) continue;
            if(source->kind==VK_DEVICE_BOOL && (uint32_t)value>1) break;
            if(q->count==q->capacity) {
                if(q->overflow!=UINT32_MAX) q->overflow++;
                r=VK_POST_FULL;
            } else {
                uint32_t tail=(q->head+q->count)%q->capacity;
                q->items[tail].id=i;
                q->items[tail].value=value;
                if(++q->count>q->peak) q->peak=q->count;
                r=VK_POST_OK;
            }
            break;
        }
    }
    vk_inbox_leave(q);
    return r;
}

/* Zero-initialize. The storage, rules and queue are supplied only if needed. */
typedef struct {
    vk_device_storage_t storage;
    uint32_t period_ms;
    const vk_sample_rule_t *rules;
    uint32_t rule_count;
    vk_sample_group_t *groups;
    uint32_t group_count;
    vk_inbox_t *inbox;
    vk_device_session_t session;
    bool ok;
} vk_data_port_t;

static inline void vk_data_close(vk_data_port_t *p)
{
    if(!p) return;
    vk_inbox_t *q=p->inbox;
    if(q && p->session.app) {
        vk_inbox_enter(q);
        q->open=q->staged=false;
        q->discarded+=q->count;
        q->head=q->count=0;
        q->routes=NULL;
        q->route_count=0;
        vk_inbox_leave(q);
    }
    vk_device_session_close(&p->session);
    p->ok=false;
}

static inline bool vk_data_plan(vk_data_port_t *p)
{
    vk_device_session_t *s=&p->session;
    if(!p->rule_count) return !p->group_count;
    if(!p->rules || !p->groups || !p->group_count || p->group_count>p->rule_count ||
       p->rule_count>32 || p->rule_count!=s->count+s->collection_count) return false;
    for(uint32_t i=0; i<p->group_count; ++i) {
        vk_sample_group_t empty={0,0,0,0,false};
        p->groups[i]=empty;
    }
    uint32_t seen=0;
    for(uint32_t i=0; i<p->rule_count; ++i) {
        const vk_sample_rule_t *r=p->rules+i;
        if(r->group>=p->group_count) return false;
        vk_sample_group_t *g=p->groups+r->group;
        uint32_t period=r->period_ms ? r->period_ms : p->period_ms;
        if(!period || period>INT32_MAX || (g->period_ms && g->period_ms!=period)) return false;
        g->period_ms=period;
        uint32_t j=0;
        for(; j<p->rule_count; ++j) {
            const char *name=j<s->count ? s->bindings[j].property->name :
                s->collections[j-s->count].source->name;
            if(vk_app_hash_name(name)==r->id) break;
        }
        if(j==p->rule_count || (seen & (UINT32_C(1)<<j))) return false;
        seen|=UINT32_C(1)<<j;
        if(j<s->count) g->properties|=UINT32_C(1)<<j;
        else g->collections|=UINT32_C(1)<<(j-s->count);
    }
    for(uint32_t i=0; i<p->group_count; ++i) if(!p->groups[i].period_ms) return false;
    return true;
}

static inline bool vk_data_open(vk_data_port_t *p, vk_app_t *app, vk_device_catalog_t catalog)
{
    if(!p || !app || !app->mounted || app->phase==VK_APP_RETIRED) return false;
    vk_data_close(p);
    vk_inbox_t *q=p->inbox;
    if(q && (!q->items || !q->capacity || q->capacity>INT32_MAX || !!q->enter!=!!q->leave))
        return false;
    if(!vk_device_session_open(&p->session,app,catalog,&p->storage,p->period_ms)) return false;
    if(!vk_data_plan(p)) {
        vk_device_session_close(&p->session);
        return false;
    }
    if(q) {
        vk_inbox_enter(q);
        if(q->open || q->generation==UINT32_MAX) {
            vk_inbox_leave(q);
            vk_device_session_close(&p->session);
            return false;
        }
        q->generation++;
        q->routes=p->session.events;
        q->route_count=p->session.event_count;
        q->staged=!vk_app_is_live(app);
        q->open=true;
        vk_inbox_leave(q);
    }
    p->ok=true;
    return true;
}

/* UI thread. Call before starting workers in on_mounted. For polling
 * clients the first live update also publishes the reserved queue. */
static inline void vk_data_activate(vk_data_port_t *p)
{
    if(!p || !p->inbox || !vk_app_is_live(p->session.app)) return;
    vk_inbox_t *q=p->inbox;
    vk_inbox_enter(q);
    q->staged=false;
    vk_inbox_leave(q);
}

static inline bool vk_data_drain(vk_inbox_t *q, vk_device_session_t *s, uint32_t now)
{
    vk_inbox_enter(q);
    uint32_t n=q->count;
    vk_inbox_leave(q);
    /* Freeze this tick's work. A callback can post for next tick. */
    for(uint32_t i=0; i<n; ++i) {
        vk_inbox_enter(q);
        vk_post_t item=q->items[q->head];
        q->head=(q->head+1)%q->capacity;
        --q->count;
        vk_inbox_leave(q);
        if(!vk_device_session_publish(s,s->events[item.id].source,item.value,now)) return false;
    }
    return true;
}

/* Pair with vk_data_update when the Port shares one app_user between
 * callbacks. The module handler still owns authorization and readback. */
static inline void vk_data_signal(void *user, uint32_t id, int32_t value)
{
    vk_data_port_t *p=(vk_data_port_t *)user;
    if(p) vk_device_session_signal(&p->session,id,value);
}

/* Use as vk_app_step callback. Lifecycle changes only between steps. */
static inline void vk_data_update(vk_app_t *app, uint32_t now, void *user)
{
    vk_data_port_t *p=(vk_data_port_t *)user;
    vk_device_session_t *s=&p->session;
    p->ok=false;
    if(s->app!=app || !vk_app_is_live(app)) return;
    if(p->inbox && p->inbox->staged) vk_data_activate(p);
    if(p->inbox && !vk_data_drain(p->inbox,s,now)) return;
    if(!p->group_count) {
        p->ok=vk_device_session_update(s,now);
        return;
    }
    uint32_t properties=0,collections=0;
    for(uint32_t i=0; i<p->group_count; ++i) {
        vk_sample_group_t *g=p->groups+i;
        if(g->started && now-g->last_ms<g->period_ms) continue;
        g->started=true;
        g->last_ms=now;
        properties|=g->properties;
        collections|=g->collections;
    }
    p->ok=vk_device_session_sample(s,properties,collections);
}
#endif
