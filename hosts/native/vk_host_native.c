#include "../vk_host_replay.h"
#include <stdlib.h>
#include <string.h>
#include "viewkiln/interaction/vk_pointer.h"
#include "viewkiln/interaction/vk_state.h"
#include "vk_host_native.h"
#include "../vk_host_uib.h"

vk_gui_err_t vk_host_native_policy_init(vk_gui_ctx_t *ctx, vk_host_native_storage_t *store,
                                        const uint8_t *blob, uint32_t size)
{
    if(store == NULL) return VK_GUI_E_FORMAT;
    *store = (vk_host_native_storage_t){0};
    return vk_host_uib_open(ctx, &store->policy, &store->arena, blob, size);
}

void vk_host_native_policy_deinit(vk_host_native_storage_t *store)
{
    if(store) vk_host_uib_close(&store->policy, &store->arena);
}

typedef struct { vk_component_policy_t *policy; vk_gui_route_fn route; } vk_host_route_t;

static void vk_host_replay_route(void *self, uint32_t uid, int32_t payload)
{
    vk_host_route_t *adapter = self;
    (void)payload;
    if(adapter->route) adapter->route(adapter->policy, uid);
}

void vk_host_native_replay_events(vk_component_policy_t *policy, const char *events, vk_gui_route_fn route)
{
    vk_host_route_t adapter = { policy, route };
    const vk_host_replay_t replay = { policy, &adapter, vk_host_replay_route, NULL, NULL, NULL, NULL };
    (void)vk_host_replay(&replay, events);
}

void vk_host_native_apply_values(vk_component_policy_t *policy, const char *spec)
{
    char tok[32];
    const char *p = spec;

    while(p != NULL && *p) {
        const char *end = strchr(p, ';');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        if(len >= sizeof(tok)) len = sizeof(tok) - 1;
        memcpy(tok, p, len);
        tok[len] = 0;

        int32_t slot = 0, val = 0;
        if(sscanf(tok, "%d,%d", &slot, &val) == 2) {
            bool changed = vk_component_policy_set_value(policy, (uint32_t)slot, val);
            printf("set slot=%d value=%d changed=%d\n", slot, val, changed ? 1 : 0);
        }

        if(end == NULL) break;
        p = end + 1;
    }
    fflush(stdout);
}

uint8_t *vk_host_native_bmp_encode(const uint16_t *fb, int32_t w, int32_t h, uint32_t *out_len)
{
    int32_t row_bytes = w * 3;
    int32_t pad = (4 - (row_bytes % 4)) % 4;
    int32_t data_size = (row_bytes + pad) * h;
    int32_t file_size = 54 + data_size;

    uint8_t *buf = (uint8_t *)malloc((size_t)file_size);
    if(buf == NULL) return NULL;

    memset(buf, 0, 54);
    buf[0] = 'B'; buf[1] = 'M';
    memcpy(buf + 2, &file_size, 4);
    int32_t off = 54;
    memcpy(buf + 10, &off, 4);
    int32_t hdr_size = 40;
    memcpy(buf + 14, &hdr_size, 4);
    memcpy(buf + 18, &w, 4);
    memcpy(buf + 22, &h, 4);
    uint16_t planes = 1, bpp = 24;
    memcpy(buf + 26, &planes, 2);
    memcpy(buf + 28, &bpp, 2);
    memcpy(buf + 34, &data_size, 4);

    uint8_t *p = buf + 54;
    for(int32_t y = h - 1; y >= 0; y--) {
        const uint16_t *row = fb + (size_t)y * w;
        for(int32_t x = 0; x < w; x++) {
            uint16_t c = row[x];
            uint8_t r = (uint8_t)(((c >> 11) & 0x1F) * 255 / 31);
            uint8_t g = (uint8_t)(((c >> 5) & 0x3F) * 255 / 63);
            uint8_t b = (uint8_t)((c & 0x1F) * 255 / 31);
            *p++ = b; *p++ = g; *p++ = r;
        }
        for(int32_t i = 0; i < pad; i++) *p++ = 0;
    }

    *out_len = (uint32_t)file_size;
    return buf;
}

int vk_host_native_save_bmp(const char *path, const uint16_t *fb, int32_t w, int32_t h)
{
    uint32_t len = 0;
    uint8_t *buf = vk_host_native_bmp_encode(fb, w, h, &len);
    if(buf == NULL) return -1;

    FILE *f = fopen(path, "wb");
    if(f == NULL) { free(buf); return -1; }
    int ok = fwrite(buf, 1, len, f) == len ? 0 : -1;
    fclose(f);
    free(buf);
    return ok;
}

char *vk_host_native_read_line(FILE *f)
{
    size_t cap = 256, len = 0;
    char *buf = (char *)malloc(cap);
    if(buf == NULL) return NULL;

    while(fgets(buf + len, (int)(cap - len), f) != NULL) {
        len += strlen(buf + len);
        if(len > 0 && buf[len - 1] == '\n') {
            buf[len - 1] = 0;
            return buf;
        }
        if(feof(f)) return buf;
        cap *= 2;
        char *nb = (char *)realloc(buf, cap);
        if(nb == NULL) { free(buf); return NULL; }
        buf = nb;
    }
    free(buf);
    return NULL;
}
