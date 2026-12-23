#include <SDL.h>
#include <stdlib.h>
#include "viewkiln/backend/vk_backend_platform.h"
#include "viewkiln/backend/vk_backend_fb_target.h"

struct vk_platform {
    vk_fb_target_t fb;
    SDL_Window   *win;
    SDL_Renderer *ren;
    SDL_Texture  *tex;
    uint16_t     *pixels;
    int32_t       w, h, scale;
    vk_backend_render_frame_fn frame_fn;
    void         *frame_user;
};

vk_platform_t *vk_platform_create(int32_t w, int32_t h, const char *title)
{
    if(w <= 0 || h <= 0 || w > INT16_MAX || h > INT16_MAX) return NULL;
    if(SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) return NULL;

    vk_platform_t *plat = (vk_platform_t *)calloc(1u, sizeof(*plat));
    if(plat == NULL) return NULL;

    plat->w = w;
    plat->h = h;
    plat->scale = 1;
    {
        const char *scale = SDL_getenv("VK_SCALE");
        if(scale != NULL) {
            int32_t value = (int32_t)SDL_atoi(scale);
            if(value > 0 && value <= 8) plat->scale = value;
        }
    }

    plat->win = SDL_CreateWindow(title,
                                 SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                 w * plat->scale, h * plat->scale, 0);
    if(!plat->win) { vk_platform_destroy(plat); return NULL; }

    plat->ren = SDL_CreateRenderer(plat->win, -1, SDL_RENDERER_ACCELERATED);
    if(!plat->ren) plat->ren = SDL_CreateRenderer(plat->win, -1, 0);
    if(!plat->ren) { vk_platform_destroy(plat); return NULL; }

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");

    plat->tex = SDL_CreateTexture(plat->ren, SDL_PIXELFORMAT_RGB565,
                                  SDL_TEXTUREACCESS_STREAMING, w, h);
    if(!plat->tex) { vk_platform_destroy(plat); return NULL; }

    plat->pixels = (uint16_t *)calloc((size_t)w * (size_t)h, sizeof(uint16_t));
    if(!plat->pixels) { vk_platform_destroy(plat); return NULL; }

    vk_fb_target_init(&plat->fb, plat->pixels, w, h);
    return plat;
}

void vk_platform_destroy(vk_platform_t *plat)
{
    if(plat == NULL) return;
    free(plat->pixels);
    if(plat->tex) SDL_DestroyTexture(plat->tex);
    if(plat->ren) SDL_DestroyRenderer(plat->ren);
    if(plat->win) SDL_DestroyWindow(plat->win);
    free(plat);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    if(SDL_WasInit(0) == 0) SDL_Quit();
}

vk_draw_target_t vk_platform_target(vk_platform_t *plat)
{
    return plat != NULL ? vk_fb_target_draw(&plat->fb) : (vk_draw_target_t){0};
}

void vk_platform_present(vk_platform_t *plat)
{
    if(plat == NULL || !plat->tex || !plat->pixels) return;
    SDL_UpdateTexture(plat->tex, NULL, plat->pixels, plat->w * (int32_t)sizeof(uint16_t));
    SDL_RenderClear(plat->ren);
    SDL_RenderCopy(plat->ren, plat->tex, NULL, NULL);
    SDL_RenderPresent(plat->ren);
}

static uint32_t vk_sdl_map_key(SDL_Keycode sym)
{
    if(sym >= SDLK_0 && sym <= SDLK_9) return (uint32_t)sym;
    switch(sym) {
        case SDLK_TAB:       return VK_KEY_TAB;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:  return VK_KEY_ENTER;
        case SDLK_SPACE:     return VK_KEY_SPACE;
        case SDLK_ESCAPE:    return VK_KEY_ESCAPE;
        case SDLK_UP:        return VK_KEY_UP;
        case SDLK_DOWN:      return VK_KEY_DOWN;
        case SDLK_LEFT:      return VK_KEY_LEFT;
        case SDLK_RIGHT:     return VK_KEY_RIGHT;
        case SDLK_BACKSPACE: return VK_KEY_BACKSPACE;
        case SDLK_DELETE:    return VK_KEY_DELETE;
        case SDLK_HOME:      return VK_KEY_HOME;
        case SDLK_END:       return VK_KEY_END;
        default:             return VK_KEY_NONE;
    }
}

static uint32_t vk_sdl_map_mods(uint16_t mod)
{
    uint32_t out = 0;
    if((mod & KMOD_SHIFT) != 0) out |= VK_KEY_MOD_SHIFT;
    if((mod & KMOD_CTRL)  != 0) out |= VK_KEY_MOD_CTRL;
    if((mod & KMOD_ALT)   != 0) out |= VK_KEY_MOD_ALT;
    if((mod & KMOD_GUI)   != 0) out |= VK_KEY_MOD_META;
    return out;
}

static bool vk_sdl_decode_utf8_first(const char *text, uint32_t *out_cp)
{
    if(text == NULL || text[0] == '\0' || out_cp == NULL) return false;
    const uint8_t *p = (const uint8_t *)text;
    uint8_t b0 = p[0];
    if(b0 < 0x80u) { *out_cp = b0; return true; }
    if((b0 & 0xE0u) == 0xC0u) {
        if((p[1] & 0xC0u) != 0x80u) return false;
        uint32_t cp = ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)(p[1] & 0x3Fu);
        if(cp < 0x80u) return false;
        *out_cp = cp;
        return true;
    }
    if((b0 & 0xF0u) == 0xE0u) {
        if((p[1] & 0xC0u) != 0x80u || (p[2] & 0xC0u) != 0x80u) return false;
        uint32_t cp = ((uint32_t)(b0 & 0x0Fu) << 12) | ((uint32_t)(p[1] & 0x3Fu) << 6) |
                      (uint32_t)(p[2] & 0x3Fu);
        if(cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu)) return false;
        *out_cp = cp;
        return true;
    }
    if((b0 & 0xF8u) == 0xF0u) {
        if((p[1] & 0xC0u) != 0x80u || (p[2] & 0xC0u) != 0x80u || (p[3] & 0xC0u) != 0x80u) return false;
        uint32_t cp = ((uint32_t)(b0 & 0x07u) << 18) | ((uint32_t)(p[1] & 0x3Fu) << 12) |
                      ((uint32_t)(p[2] & 0x3Fu) << 6) | (uint32_t)(p[3] & 0x3Fu);
        if(cp < 0x10000u || cp > 0x10FFFFu) return false;
        *out_cp = cp;
        return true;
    }
    return false;
}

bool vk_platform_poll(vk_platform_t *plat, vk_backend_event_t *ev)
{
    if(plat == NULL || ev == NULL) return false;
    SDL_Event e;
    while(SDL_PollEvent(&e)) {
        *ev = (vk_backend_event_t){0};
        switch(e.type) {
            case SDL_QUIT:
                ev->type = VK_BACKEND_EV_QUIT;
                return true;
            case SDL_MOUSEBUTTONDOWN:
                if(e.button.button == SDL_BUTTON_LEFT) {
                    ev->type = VK_BACKEND_EV_DOWN;
                    ev->x = e.button.x / plat->scale;
                    ev->y = e.button.y / plat->scale;
                    return true;
                }
                break;
            case SDL_MOUSEBUTTONUP:
                if(e.button.button == SDL_BUTTON_LEFT) {
                    ev->type = VK_BACKEND_EV_UP;
                    ev->x = e.button.x / plat->scale;
                    ev->y = e.button.y / plat->scale;
                    return true;
                }
                break;
            case SDL_MOUSEWHEEL:
                ev->type = VK_BACKEND_EV_SCROLL;
                ev->dy = (e.wheel.y > 0) ? -30 : 30;
                return true;
            case SDL_MOUSEMOTION:
                ev->type = VK_BACKEND_EV_MOVE;
                ev->x = e.motion.x / plat->scale;
                ev->y = e.motion.y / plat->scale;
                return true;
            case SDL_KEYDOWN:
            case SDL_KEYUP:
                ev->type = (e.type == SDL_KEYDOWN) ? VK_BACKEND_EV_KEY_DOWN : VK_BACKEND_EV_KEY_UP;
                ev->key = vk_sdl_map_key(e.key.keysym.sym);
                ev->mods = vk_sdl_map_mods(e.key.keysym.mod);
                if(e.key.repeat) ev->mods |= VK_KEY_MOD_REPEAT;
                return true;
            case SDL_TEXTINPUT: {
                uint32_t cp = 0;
                if(vk_sdl_decode_utf8_first(e.text.text, &cp)) {
                    ev->type = VK_BACKEND_EV_TEXT_INPUT;
                    ev->codepoint = cp;
                    return true;
                }
                break;
            }
            case SDL_FINGERDOWN:
                ev->type = VK_BACKEND_EV_DOWN;
                ev->x = (int32_t)(e.tfinger.x * (float)plat->w);
                ev->y = (int32_t)(e.tfinger.y * (float)plat->h);
                return true;
            case SDL_FINGERUP:
                ev->type = VK_BACKEND_EV_UP;
                ev->x = (int32_t)(e.tfinger.x * (float)plat->w);
                ev->y = (int32_t)(e.tfinger.y * (float)plat->h);
                return true;
            case SDL_FINGERMOTION:
                ev->type = VK_BACKEND_EV_MOVE;
                ev->x = (int32_t)(e.tfinger.x * (float)plat->w);
                ev->y = (int32_t)(e.tfinger.y * (float)plat->h);
                return true;
            default:
                break;
        }
    }
    return false;
}

void vk_platform_delay(vk_platform_t *plat, uint32_t ms)
{
    (void)plat;
    SDL_Delay(ms);
}

const uint16_t *vk_platform_fb(const vk_platform_t *plat, int32_t *w, int32_t *h)
{
    if(plat == NULL) {
        if(w) *w = 0;
        if(h) *h = 0;
        return NULL;
    }
    if(w) *w = plat->w;
    if(h) *h = plat->h;
    return plat->pixels;
}

void vk_platform_set_frame_callback(vk_platform_t *plat, vk_backend_render_frame_fn fn, void *user)
{
    if(plat == NULL) return;
    plat->frame_fn = fn;
    plat->frame_user = user;
}

bool vk_platform_frame(vk_platform_t *plat)
{
    if(plat == NULL) return false;
    if(plat->frame_fn) plat->frame_fn(plat->frame_user);
    return true;
}

void vk_platform_set_pfb(vk_platform_t *plat, bool enable)
{
    (void)plat;
    (void)enable;
}

bool vk_platform_is_pfb(const vk_platform_t *plat)
{
    (void)plat;
    return false;
}

void vk_platform_set_repaint_query(vk_platform_t *plat, vk_backend_region_repaint_fn fn, void *user)
{
    (void)plat;
    (void)fn;
    (void)user;
}
