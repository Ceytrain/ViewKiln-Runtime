#ifndef VK_HOST_REPLAY_H
#define VK_HOST_REPLAY_H

#include <stdlib.h>
#include <string.h>
#include "viewkiln/interaction/vk_input.h"
#include "viewkiln/interaction/vk_state.h"

typedef struct {
    vk_component_policy_t *policy;
    void *self;
    void (*dispatch)(void *, uint32_t, int32_t);
    void (*tick)(void *, uint32_t);
    void (*sync)(void *);
    vk_component_range_set_t *numeric;
    vk_component_text_edit_set_t *edits;
    bool (*keydown)(void *, const vk_backend_event_t *);
} vk_host_replay_t;

static uint32_t replay_pointer(const vk_host_replay_t *host, vk_backend_event_type_t type,
                               int32_t x, int32_t y, int32_t dy)
{
    vk_backend_event_t ev = {.type=type, .x=x, .y=y, .dy=dy};
    return vk_input_route(host->policy, host->numeric, host->edits, &ev).activation;
}

static uint32_t vk_host_replay(const vk_host_replay_t *host, const char *events)
{
    uint32_t last = 0;
    const char *next;
    for(const char *p = events; p && *p; p = next) {
        const char *end = strchr(p, ';');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        next = end ? end + 1 : NULL;
        char token[128];
        if(!len || len >= sizeof(token)) continue;
        memcpy(token, p, len);
        token[len] = 0;
        char op = token[0], *arg = token + 1;
        int64_t n[4] = {0};
        unsigned count = 0;
        if(op != 'k') {
            while(*arg && count < 4) {
                char *tail;
                long long value = strtoll(arg, &tail, 10);
                if(tail == arg || value < INT32_MIN || value > UINT32_MAX) break;
                n[count++] = value;
                arg = tail;
                if(*arg != ',') break;
                arg++;
            }
            if(*arg) continue;
        }
        uint32_t uid = VK_GUI_NONE32;
        vk_component_policy_t *policy = host->policy;
        switch(op) {
            case 's':
                if(count == 1) vk_component_policy_screen_show(policy, (uint32_t)n[0]);
                break;
            case 'v':
                if(count == 2) vk_component_policy_set_value(policy, (uint32_t)n[0], (int32_t)n[1]);
                break;
            case 'e':
                if((count == 1 || count == 2) && host->dispatch)
                    host->dispatch(host->self, (uint32_t)n[0], (int32_t)n[1]);
                break;
            case 't':
                if(count == 1 && host->tick) host->tick(host->self, (uint32_t)n[0]);
                break;
            case 'k': {
                static const struct { const char *name; uint32_t key, mods; } keys[] = {
                    {"TAB", VK_KEY_TAB, 0}, {"BTAB", VK_KEY_TAB, VK_KEY_MOD_SHIFT},
                    {"ENTER", VK_KEY_ENTER, 0}, {"SPACE", VK_KEY_SPACE, 0},
                    {"UP", VK_KEY_UP, 0}, {"DOWN", VK_KEY_DOWN, 0},
                    {"LEFT", VK_KEY_LEFT, 0}, {"RIGHT", VK_KEY_RIGHT, 0},
                    {"HOME", VK_KEY_HOME, 0}, {"END", VK_KEY_END, 0},
                    {"ESCAPE", VK_KEY_ESCAPE, 0}
                };
                for(size_t i = 0; i < sizeof(keys)/sizeof(keys[0]); i++) {
                    if(strcmp(arg, keys[i].name) != 0) continue;
                    vk_backend_event_t key = { .type = VK_BACKEND_EV_KEY_DOWN,
                                              .key = keys[i].key, .mods = keys[i].mods };
                    if(!host->keydown || !host->keydown(host->self, &key))
                        uid = vk_input_route(policy, host->numeric, host->edits, &key).activation;
                    break;
                }
                break;
            }
            case 'r':
                if(count == 1 && n[0] <= INT32_MAX) {
                    vk_backend_event_t turn = {.type = VK_BACKEND_EV_ENCODER, .dy = (int32_t)n[0]};
                    uid = vk_input_route(policy, host->numeric, host->edits, &turn).activation;
                }
                break;
            case 'l': replay_pointer(host, VK_BACKEND_EV_CANCEL, 0, 0, 0); break;
            case 'w':
                if(count == 3) replay_pointer(host, VK_BACKEND_EV_SCROLL, n[0], n[1], n[2]);
                else if(count == 4) vk_component_policy_pointer_scroll_xy_at(policy, n[0], n[1], n[2], n[3]);
                break;
            case 'm':
                if(count == 2) replay_pointer(host, VK_BACKEND_EV_MOVE, n[0], n[1], 0);
                break;
            case 'u':
                if(count == 2) uid = replay_pointer(host, VK_BACKEND_EV_UP, n[0], n[1], 0);
                break;
            case 'd': case 'c': case 'g':
                if(count != (op == 'g' ? 4u : 2u)) continue;
                replay_pointer(host, VK_BACKEND_EV_DOWN, n[0], n[1], 0);
                if(op == 'd') break;
                if(host->sync) host->sync(host->self);
                if(op == 'g') {
                    for(int i = 1; i <= 6; i++) {
                        replay_pointer(host, VK_BACKEND_EV_MOVE, n[0] + (n[2]-n[0])*i/6,
                                                         n[1] + (n[3]-n[1])*i/6, 0);
                        if(host->sync) host->sync(host->self);
                    }
                    uid = replay_pointer(host, VK_BACKEND_EV_UP, n[2], n[3], 0);
                } else uid = replay_pointer(host, VK_BACKEND_EV_UP, n[0], n[1], 0);
                break;
            default: continue;
        }
        if(uid != VK_GUI_NONE32 && uid != 0) {
            if(host->dispatch) host->dispatch(host->self, uid, 0);
            last = uid;
        }
        if(host->sync) host->sync(host->self);
    }
    return last;
}
#endif
