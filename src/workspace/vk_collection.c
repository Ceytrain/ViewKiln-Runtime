#include "viewkiln/asset/vk_policy_blob.h"
#include "viewkiln/workspace/vk_collection.h"
#include "viewkiln/asset/vk_controls_blob.h"
#include <string.h>

static bool active(const vk_collection_t *s)
{
    return s && s->app && s->app->mounted && s->app->has_vkc && s->plan == s->app->vkc.bytes;
}

static bool record(const vk_collection_t *s, uint32_t offset, vk_ctrl_record_t *rec)
{
    return vk_controls_blob_get(s->plan, s->app->vkc.size, s->first + offset, rec);
}

bool vk_collection_bind(vk_collection_t *s, vk_app_t *app, const char *name,
                        int32_t *keys, uint32_t capacity)
{
    if(!s || !app || !app->mounted || !app->has_vkc || !name || !keys) return false;
    uint32_t id = vk_app_hash_name(name);
    vk_collection_t next = {.app = app, .keys = keys, .plan = app->vkc.bytes};
    vk_ctrl_record_t r;
    while(record(&next, 0, &r)) {
        if(r.kind == VK_CTRL_KIND_COLLECTION && r.value_slot == id) {
            next.capacity = (uint32_t)r.step;
            if(next.capacity > capacity) return false;
            for(int32_t i = 1; i <= r.max_val; ++i) {
                vk_ctrl_record_t f;
                if(!record(&next, next.capacity + (uint32_t)i, &f)) return false;
                const vk_gui_node_t *node = &app->gui.nodes[f.track_node];
                if(f.flags==4) {
                    uint32_t j=0;
                    while(j<app->text_edits.count && app->text_edits.entries[j].track_node!=f.track_node) j++;
                    if(j==app->text_edits.count || (app->text_edits.entries[j].flags & VK_TEXT_EDIT_FLAG_PASSWORD)) return false;
                }
                if(f.flags>=4 && f.flags!=7) continue;
                if(!(node->flags & VK_GUI_NODE_FLAG_DYNAMIC) || node->text != f.value_slot) return false;
            }
            *s = next;
            return true;
        }
        ++next.first;
    }
    return false;
}

void vk_collection_close(vk_collection_t *s)
{
    if(s) *s = (vk_collection_t){0};
}

/* Adapt the existing public layout without retaining a second key table. */
static vk_snapshot_state_t snapshot(const vk_collection_t *s)
{
    return (vk_snapshot_state_t){s->keys, s->capacity, s->visible, s->revision,
        s->ready, s->queued, {s->pending, s->next_count, s->total, s->next_revision}};
}

bool vk_collection_offer(vk_collection_t *s, const vk_collection_row_t *rows,
                         uint32_t count, uint32_t total, uint32_t revision)
{
    if(!active(s)) return false;
    vk_snapshot_state_t data = snapshot(s);
    if(!vk_snapshot_offer(&data, (vk_snapshot_t){rows, count, total, revision})) return false;
    s->queued = true;
    s->pending = rows;
    s->next_count = data.next.count;
    s->next_revision = revision;
    s->total = total;
    return true;
}

bool vk_collection_key(const vk_collection_t *s, uint32_t node, int32_t *key)
{
    if(!key || !active(s)) return false;
    for(uint32_t i = 0; i < s->visible; ++i) {
        vk_ctrl_record_t r;
        if(record(s, i + 1, &r) && r.track_node == node) {
            *key = s->keys[i];
            return true;
        }
    }
    return false;
}

static char *decimal(char buf[12], uint32_t magnitude, bool negative)
{
    char *p = buf + 11;
    *p = 0;
    do { *--p = (char)('0' + magnitude % 10); magnitude /= 10; } while(magnitude);
    if(negative) *--p = '-';
    return p;
}

static const char *format_field(const vk_collection_t *s, const vk_ctrl_record_t *f,
                                int32_t key_hash, uint32_t visible, char buf[12])
{
    if(f->flags >= 2)
        return decimal(buf, f->flags == 7 ? visible : f->flags == 2 ? s->next_count : s->total - s->next_count, false);
    const vk_collection_row_t *row = &s->pending[f->step];
    int32_t n = row->key;
    if(f->min_val != key_hash) {
        const vk_collection_cell_t *cell = vk_snapshot_field(row, (uint32_t)f->min_val);
        if(!cell) return "--";
        if(f->flags == 1) return cell->text ? cell->text : "--";
        n = cell->number;
    }
    return decimal(buf, n < 0 ? 0u - (uint32_t)n : (uint32_t)n, n < 0);
}

/* The snapshot protocol admits up to 32 rows. Project into a mask so
 * matching needs no second snapshot or borrowed pointer after commit. */
static uint32_t source_index(uint32_t mask, uint32_t rank)
{
    while(rank--) mask &= mask-1u;
    uint32_t index=0;
    while(mask && !(mask & 1u)) { ++index; mask >>= 1; }
    return index;
}

static bool project(const vk_collection_t *s, const vk_ctrl_record_t *h,
                    uint32_t *mask, uint32_t *visible)
{
    *mask = s->next_count==32 ? UINT32_MAX : (UINT32_C(1)<<s->next_count)-1u;
    *visible = s->next_count;
    for(int32_t k=1;k<=h->init_val;k++) {
        vk_ctrl_record_t test;
        if(!record(s,s->capacity+(uint32_t)k,&test)) return false;
        const char *query=NULL;
        if(test.flags==4) {
            const vk_component_text_edit_set_t *inputs=&s->app->text_edits;
            for(uint32_t i=0;i<inputs->count;i++)
                if(inputs->entries[i].track_node==test.track_node) query=inputs->entries[i].text;
            if(!query) return false;
            if(!*query) continue;
        } else if(!(vk_component_policy_state_get(&s->app->policy,test.track_node)&VK_COMPONENT_STF_CHECKED))
            continue;
        for(uint32_t i=0;i<s->next_count;i++) {
            uint32_t bit=UINT32_C(1)<<i;
            if(!(*mask & bit)) continue;
            const vk_collection_row_t *row=s->pending+i;
            const vk_collection_cell_t *cell=vk_snapshot_field(row,test.value_slot);
            bool match = query ? (cell && cell->text && strstr(cell->text,query)) :
                (test.value_slot==(uint32_t)h->min_val ? row->key>=test.min_val :
                 cell && cell->number>=test.min_val);
            if(!match && query && test.init_val) {
                cell=vk_snapshot_field(row,(uint32_t)test.init_val);
                match=cell && cell->text && strstr(cell->text,query);
            }
            if(!match) { *mask &= ~bit; --*visible; }
        }
    }
    return true;
}

bool vk_collection_apply(vk_collection_t *s)
{
    vk_ctrl_record_t h, r;
    uint32_t mask, visible;
    if(!active(s) || !s->queued || !record(s,0,&h) || !project(s,&h,&mask,&visible)) return false;
    vk_app_t *app=s->app;
    uint32_t focus=vk_component_policy_focused_node(&app->policy), target=VK_GUI_NONE32;
    uint32_t selected=0;
    bool follow=false;
    /* Resolve old identities before overwriting any key or checked bit. */
    for(uint32_t i=0;i<s->visible;i++) {
        if(!record(s,i+1,&r)) return false;
        if(r.track_node==focus) follow=true;
        if(vk_component_policy_state_get(&app->policy,r.track_node)&VK_COMPONENT_STF_CHECKED)
            selected |= UINT32_C(1)<<i;
        if((i>=visible || s->keys[i]!=s->pending[source_index(mask,i)].key) &&
           app->policy.input_down && (app->policy.pressed==r.track_node ||
                                       app->policy.pointer_capture==r.track_node))
            vk_app_pointer(app,VK_BACKEND_EV_CANCEL,0,0,0,app->now_ms);
    }
    for(int32_t j=h.init_val+1;j<=h.max_val;j++) {
        if(!record(s,s->capacity+(uint32_t)j,&r)) return false;
        if(r.flags==6) {
            vk_gui_node_properties_t props;
            if(!vk_gui_node_get_properties(&app->gui,r.track_node,&props)) return false;
            if(props.hidden!=(visible!=0)) {
                props.hidden=visible!=0;
                if(!vk_gui_node_set_properties(&app->gui,r.track_node,&props)) return false;
            }
            continue;
        }
        if(r.flags<2) {
            if((uint32_t)r.step>=visible) continue;
            r.step=(int32_t)source_index(mask,(uint32_t)r.step);
        }
        char buf[12];
        const char *value=format_field(s,&r,h.min_val,visible,buf);
        if(!vk_gui_set_node_text(&app->gui,r.track_node,r.value_slot,value) &&
           !vk_gui_set_node_text(&app->gui,r.track_node,r.value_slot,"--")) return false;
    }
    for(uint32_t i=0;i<s->capacity;i++) {
        if(!record(s,i+1,&r)) return false;
        bool checked=false;
        if(i<visible && (selected || follow)) {
            int32_t key=s->pending[source_index(mask,i)].key;
            for(uint32_t j=0;j<s->visible;j++) {
                if(s->keys[j]!=key) continue;
                checked=(selected & (UINT32_C(1)<<j))!=0;
                vk_ctrl_record_t old;
                if(!record(s,j+1,&old)) return false;
                if(old.track_node==focus) target=r.track_node;
                break;
            }
        }
        if((app->gui.nodes[r.track_node].flags & VK_GUI_NODE_FLAG_TOGGLE_CHECKED) &&
           checked!=((selected & (UINT32_C(1)<<i))!=0))
            vk_component_policy_set_checked(&app->policy,r.track_node,checked);
        if(!s->ready || (i<s->visible)!=(i<visible)) {
            vk_gui_node_properties_t props;
            if(!vk_gui_node_get_properties(&app->gui,r.track_node,&props)) return false;
            props.hidden=i>=visible;
            if(!vk_gui_node_set_properties(&app->gui,r.track_node,&props)) return false;
        }
    }
    if(follow && target!=focus) {
        bool keep=target!=VK_GUI_NONE32;
        if(!vk_component_policy_set_focus(&app->policy,keep?target:focus,keep)) return false;
    }
    for(uint32_t i=0;i<visible;i++) s->keys[i]=s->pending[source_index(mask,i)].key;
    s->visible=visible;
    s->revision=s->next_revision;
    s->queued=false;
    s->pending=NULL;
    s->ready=true;
    return true;
}
