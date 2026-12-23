#ifndef VK_BACKEND_EVENTS_H
#define VK_BACKEND_EVENTS_H

#include <stdint.h>

typedef enum {
    VK_BACKEND_EV_NONE = 0,
    VK_BACKEND_EV_DOWN,
    VK_BACKEND_EV_UP,
    VK_BACKEND_EV_MOVE,
    VK_BACKEND_EV_SCROLL,
    VK_BACKEND_EV_QUIT,
    VK_BACKEND_EV_KEY_DOWN,
    VK_BACKEND_EV_KEY_UP,
    VK_BACKEND_EV_ENCODER,
    VK_BACKEND_EV_TEXT_INPUT,
    VK_BACKEND_EV_CANCEL
} vk_backend_event_type_t;

typedef enum {
    VK_KEY_NONE      = 0,
    VK_KEY_TAB       = 1,
    VK_KEY_ENTER     = 2,
    VK_KEY_SPACE     = 3,
    VK_KEY_ESCAPE    = 4,
    VK_KEY_UP        = 5,
    VK_KEY_DOWN      = 6,
    VK_KEY_LEFT      = 7,
    VK_KEY_RIGHT     = 8,
    VK_KEY_BACKSPACE = 9,
    VK_KEY_DELETE    = 10,
    VK_KEY_HOME      = 11,
    VK_KEY_END       = 12
} vk_backend_key_t;

enum {
    VK_KEY_MOD_SHIFT = 1u << 0,
    VK_KEY_MOD_CTRL  = 1u << 1,
    VK_KEY_MOD_ALT   = 1u << 2,
    VK_KEY_MOD_META  = 1u << 3,
    VK_KEY_MOD_REPEAT = 1u << 4
};

typedef struct {
    vk_backend_event_type_t type;
    int32_t  x, y;
    int32_t  dy;          /* Wheel or scroll delta */
    uint32_t key;         /* Logical or platform key code */
    uint32_t mods;        /* Modifier mask */
    uint32_t codepoint;   /* Text input */
} vk_backend_event_t;

#endif
