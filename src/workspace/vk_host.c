#include "viewkiln/workspace/vk_host.h"

#include <string.h>

/* Minimal bounded text writer: the frozen layer must not depend on <stdio.h>. */
typedef struct {
    char  *p;
    size_t cap;
    size_t len;
    bool   overflow;
} vk_wbuf_t;

static void vk_wb_chars(vk_wbuf_t *w, const char *s, size_t n)
{
    if(w->overflow) return;
    if(n >= w->cap - w->len) { w->overflow = true; return; }
    memcpy(w->p + w->len, s, n);
    w->len += n;
    w->p[w->len] = '\0';
}

static void vk_wb_str(vk_wbuf_t *w, const char *s)
{
    if(s != NULL) vk_wb_chars(w, s, strlen(s));
}

static void vk_wb_escape(vk_wbuf_t *w, const char *s)
{
    static const char hex[] = "0123456789abcdef";
    if(!s) return;
    for(; *s && !w->overflow; ++s) {
        unsigned char c = (unsigned char)*s;
        if(c == '\n') vk_wb_str(w, "\\n");
        else if(c < 32u) {
            char e[] = {'\\','u','0','0',hex[c >> 4],hex[c & 15]};
            vk_wb_chars(w, e, sizeof(e));
        } else {
            if(c == '"' || c == '\\') vk_wb_str(w, "\\");
            vk_wb_chars(w, s, 1);
        }
    }
}

static void vk_wb_u32(vk_wbuf_t *w, uint32_t v)
{
    char tmp[10];
    size_t n = 0u;
    do { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; } while(v != 0u);
    char out[10];
    for(size_t i = 0u; i < n; i++) out[i] = tmp[n - 1u - i];
    vk_wb_chars(w, out, n);
}

static void vk_wb_i32(vk_wbuf_t *w, int32_t v)
{
    if(v < 0) {
        vk_wb_chars(w, "-", 1u);
        vk_wb_u32(w, (uint32_t)0 - (uint32_t)v);
    } else {
        vk_wb_u32(w, (uint32_t)v);
    }
}

static bool vk_parse_int(const char **cursor, int32_t *out)
{
    const char *s = *cursor;
    while(*s == ' ') s++;
    bool neg = false;
    if(*s == '-') { neg = true; s++; }
    if(*s < '0' || *s > '9') return false;
    uint32_t v = 0;
    const uint32_t limit = (uint32_t)INT32_MAX + (neg ? 1u : 0u);
    while(*s >= '0' && *s <= '9') {
        uint32_t digit = (uint32_t)(*s - '0');
        if(v > limit / 10u || (v == limit / 10u && digit > limit % 10u)) return false;
        v = v * 10u + digit;
        s++;
    }
    if(*s && *s != ' ') return false;
    *out = v > INT32_MAX ? INT32_MIN : (neg ? -(int32_t)v : (int32_t)v);
    *cursor = s;
    return true;
}

static const char *vk_host_cap_arg_name(vk_host_cap_arg_t a)
{
    switch(a) {
        case VK_HOST_CAP_ARG_BOOL: return "bool";
        case VK_HOST_CAP_ARG_I32:  return "i32";
        default:                   return "none";
    }
}

static void vk_host_reply_u32(vk_host_t *host, uint32_t status)
{
    if(host->ops.write_reply != NULL) {
        host->ops.write_reply(&status, sizeof(status), host->user);
    }
}

static void vk_host_reply_str(vk_host_t *host, const char *s)
{
    if(host->ops.write_reply != NULL && s != NULL) {
        host->ops.write_reply(s, strlen(s), host->user);
    }
}

static void vk_host_on_signal_bridge(void *user, uint32_t signal_id, int32_t value)
{
    vk_host_t *host = (vk_host_t *)user;
    if(host == NULL || host->invalid_catalog) return;
    if(vk_device_command(host->catalog, &host->app, signal_id, value)) return;
    for(uint32_t i = 0u; i < host->cap_count; i++) {
        if(host->cap_hashes[i] == signal_id && host->caps[i].handler != NULL) {
            host->caps[i].handler(&host->app, value, host->cap_user);
            return;
        }
    }
}

size_t vk_host_format_device_info(char *out, size_t out_cap,
                                  const vk_host_device_info_t *info,
                                  const vk_host_cap_t *caps, uint32_t cap_count)
{
    return vk_host_format_catalog(out, out_cap, info, caps, cap_count, (vk_device_catalog_t){0});
}

static size_t format_catalog(char *out, size_t out_cap, const vk_host_device_info_t *info,
                              const vk_host_cap_t *caps, uint32_t cap_count, vk_device_catalog_t catalog, bool live)
{
    if(!out || !out_cap) return 0;
    out[0] = 0;
    if(!info || !vk_device_validate(catalog, caps, cap_count)) return 0;
    vk_wbuf_t w = { out, out_cap, 0u, false };

    vk_wb_str(&w, "{\"protocol\":\"VKDP1\",\"chip\":\"");
    vk_wb_escape(&w, info->chip ? info->chip : "mcu");
    vk_wb_str(&w, "\",\"width\":");        vk_wb_i32(&w, info->width);
    vk_wb_str(&w, ",\"height\":");         vk_wb_i32(&w, info->height);
    vk_wb_str(&w, ",\"colorFormat\":\"");
    vk_wb_escape(&w, info->color_format ? info->color_format : "rgb565");
    vk_wb_str(&w, "\"");
    vk_wb_str(&w, ",\"maxBundleBytes\":"); vk_wb_u32(&w, info->max_bundle_bytes);
    vk_wb_str(&w, ",\"appFormats\":[\"VKP1\",\"VKU1\",\"VKC1\",\"VKA2\",\"VKA2.playback\"");
#if VK_ENABLE_VM
    vk_wb_str(&w, ",\"VKB1\",\"VKA2.inputs\"");
#endif
    vk_wb_str(&w, "]");
    if(info->fixed_arena_abi) {
        vk_wb_str(&w, ",\"workspaceAbi\":\"");
        vk_wb_escape(&w, info->fixed_arena_abi);
        vk_wb_str(&w, "\",\"arenaLimitBytes\":"); vk_wb_u32(&w, info->arena_bytes);
    }
    if(live) {
        vk_wb_str(&w, ",\"arenaBytes\":"); vk_wb_u32(&w, info->arena_bytes);
        if(info->dev_mode && info->boot_id) {
            vk_wb_str(&w, ",\"bootId\":"); vk_wb_u32(&w, info->boot_id);
        }
        if(info->rx_slots) {
            vk_wb_str(&w, ",\"rxSlots\":"); vk_wb_u32(&w, info->rx_slots);
        }
        vk_wb_str(&w, ",\"startup\":\"");
        vk_wb_escape(&w, info->startup ? info->startup : "wait_transport");
        vk_wb_str(&w, "\",\"partition\":\"");
        vk_wb_escape(&w, info->partition ? info->partition : "");
        vk_wb_str(&w, "\",\"partitionBytes\":"); vk_wb_u32(&w, info->partition_bytes);
        vk_wb_str(&w, ",\"canPersist\":");
        vk_wb_str(&w, info->can_persist ? "true" : "false");
        vk_wb_str(&w, ",\"transport\":\"");
        vk_wb_escape(&w, info->transport ? info->transport : "serial");
        vk_wb_str(&w, "\",\"devMode\":");
        vk_wb_str(&w, info->dev_mode ? "true" : "false");
        vk_wb_str(&w, ",\"fps\":");            vk_wb_u32(&w, info->fps);
    }
    vk_wb_str(&w, ",\"capabilities\":[");
    bool comma = false;
    for(uint32_t i = 0; i <= catalog.count; ++i) {
        const vk_host_cap_t *table = i ? catalog.modules[i-1]->commands : caps;
        uint32_t n = i ? catalog.modules[i-1]->command_count : cap_count;
        for(uint32_t j = 0; j < n; ++j) {
            const vk_host_cap_t *cmd = &table[j];
            if(comma) vk_wb_str(&w, ",");
            comma = true;
            vk_wb_str(&w, "{\"name\":\""); vk_wb_escape(&w, cmd->name);
            vk_wb_str(&w, "\",\"id\":"); vk_wb_u32(&w, vk_app_hash_name(cmd->name));
            vk_wb_str(&w, ",\"arg\":\""); vk_wb_str(&w, vk_host_cap_arg_name(cmd->arg_type));
            vk_wb_str(&w, "\",\"desc\":\""); vk_wb_escape(&w, cmd->description);
            vk_wb_str(&w, "\"}");
        }
    }
    if(catalog.modules) {
        vk_wb_str(&w, "],\"modules\":[");
        for(uint32_t i = 0; i < catalog.count; ++i) {
            vk_wb_str(&w, i ? ",\"" : "\"");
            vk_wb_str(&w, catalog.modules[i]->name);
            vk_wb_str(&w, "\"");
        }
        vk_wb_str(&w, "],\"properties\":[");
        comma = false;
        for(uint32_t i = 0; i < catalog.count; ++i) {
            const vk_device_module_t *m = catalog.modules[i];
            for(uint32_t j = 0; j < m->property_count; ++j) {
                const vk_device_property_t *p = &m->properties[j];
                if(comma) vk_wb_str(&w, ",");
                comma = true;
                vk_wb_str(&w, "{\"name\":\""); vk_wb_str(&w, p->name);
                vk_wb_str(&w, "\",\"type\":\""); vk_wb_str(&w, vk_device_type(p->kind));
                vk_wb_str(&w, "\",\"digits\":"); vk_wb_u32(&w, p->digits);
                vk_wb_str(&w, ",\"unit\":\""); vk_wb_escape(&w, p->unit);
                vk_wb_str(&w, "\"}");
            }
        }
        vk_wb_str(&w, "],\"dataVersion\":1,\"collections\":[");
        comma = false;
        for(uint32_t i = 0; i < catalog.count; ++i) {
            const vk_device_module_t *m = catalog.modules[i];
            for(uint32_t j = 0; j < m->collection_count; ++j) {
                const vk_device_collection_t *c = m->collections + j;
                if(comma) vk_wb_str(&w, ",");
                comma = true;
                vk_wb_str(&w, "{\"name\":\""); vk_wb_str(&w, c->name);
                vk_wb_str(&w, "\",\"key\":\""); vk_wb_str(&w, c->key);
                vk_wb_str(&w, "\",\"capacity\":"); vk_wb_u32(&w, c->capacity);
                vk_wb_str(&w, ",\"fields\":[");
                for(uint32_t k = 0; k < c->field_count; ++k) {
                    if(k) vk_wb_str(&w, ",");
                    vk_wb_str(&w, "{\"name\":\""); vk_wb_str(&w, c->fields[k].name);
                    vk_wb_str(&w, "\",\"type\":\""); vk_wb_str(&w, vk_device_type(c->fields[k].kind));
                    vk_wb_str(&w, "\"}");
                }
                vk_wb_str(&w, "]}");
            }
        }
        vk_wb_str(&w, "],\"events\":[");
        comma = false;
        for(uint32_t i = 0; i < catalog.count; ++i) {
            const vk_device_module_t *m = catalog.modules[i];
            for(uint32_t j = 0; j < m->event_count; ++j) {
                const vk_device_event_t *e = m->events + j;
                if(comma) vk_wb_str(&w, ",");
                comma = true;
                vk_wb_str(&w, "{\"name\":\""); vk_wb_str(&w, e->name);
                vk_wb_str(&w, "\",\"type\":\""); vk_wb_str(&w, vk_device_type(e->kind));
                vk_wb_str(&w, "\"}");
            }
        }
        vk_wb_str(&w, "],\"inputs\":[");
        static const char *const names[] = {"touch","mouse","keyboard","encoder","text"};
        uint32_t mask = vk_device_inputs(catalog);
        comma = false;
        for(unsigned i = 0; i < 5; ++i) {
            if(!(mask & (1u << i))) continue;
            vk_wb_str(&w, comma ? ",\"" : "\"");
            vk_wb_str(&w, names[i]);
            vk_wb_str(&w, "\"");
            comma = true;
        }
    }
    vk_wb_str(&w, "]}\n");
    if(w.overflow) out[0] = 0;
    return w.overflow ? 0u : w.len;
}

size_t vk_host_format_catalog(char *out, size_t capacity, const vk_host_device_info_t *info,
                              const vk_host_cap_t *caps, uint32_t count, vk_device_catalog_t catalog)
{
    return format_catalog(out, capacity, info, caps, count, catalog, true);
}

size_t vk_host_format_snapshot(char *out, size_t capacity, const vk_host_config_t *cfg)
{
    if(!cfg || cfg->info.width <= 0 || cfg->info.width > UINT16_MAX ||
       cfg->info.height <= 0 || cfg->info.height > UINT16_MAX) {
        if(out && capacity) out[0] = 0;
        return 0;
    }
    return format_catalog(out, capacity, &cfg->info, cfg->caps, cfg->cap_count, cfg->catalog, false);
}

bool vk_host_exec_sim_touch(vk_app_t *app, const char *line, uint32_t now_ms)
{
    if(!vk_app_is_live(app) || line == NULL || line[0] != 'T') return false;
    const char *c = line + 1;
    while(*c == ' ') c++;
    char op = *c;
    if(op == '\0') return false;
    c++;
    int32_t tx = 0, ty = 0, tdy = 0;
    if(!vk_parse_int(&c, &tx) || !vk_parse_int(&c, &ty)) return false;
    while(*c == ' ') c++;
    if(*c && !vk_parse_int(&c, &tdy)) return false;
    while(*c == ' ') c++;
    if(*c) return false;
    switch(op) {
        case 'D': vk_app_pointer(app, VK_BACKEND_EV_DOWN,   tx, ty, 0, now_ms); return true;
        case 'M': vk_app_pointer(app, VK_BACKEND_EV_MOVE,   tx, ty, 0, now_ms); return true;
        case 'U': vk_app_pointer(app, VK_BACKEND_EV_UP,     tx, ty, 0, now_ms); return true;
        case 'W': vk_app_pointer(app, VK_BACKEND_EV_SCROLL, tx, ty, tdy, now_ms); return true;
        case 'C':
            vk_app_pointer(app, VK_BACKEND_EV_DOWN, tx, ty, 0, now_ms);
            vk_app_pointer(app, VK_BACKEND_EV_UP,   tx, ty, 0, now_ms + 16u);
            return true;
        default: return false;
    }
}

bool vk_host_set_caps(vk_host_t *host, const vk_host_cap_t *caps, uint32_t count, void *cap_user)
{
    if(!host || !vk_device_validate(host->catalog, caps, count)) return false;
    host->invalid_catalog = false;
    host->caps = caps;
    host->cap_user = cap_user;
    host->cap_count = count;
    for(uint32_t i = 0u; i < host->cap_count; i++) {
        host->cap_hashes[i] = vk_app_hash_name(caps[i].name ? caps[i].name : "");
    }
    return true;
}

void vk_host_init(vk_host_t *host, const vk_host_config_t *cfg)
{
    if(host == NULL || cfg == NULL) return;
    memset(host, 0, sizeof(*host));
    host->info = cfg->info;
    host->ops = cfg->ops;
    host->user = cfg->user;
    host->workspace = cfg->workspace;
    host->blob_buf = cfg->blob_buf;
    host->blob_cap = cfg->blob_cap;
    if(cfg->blob_buf && cfg->spare_buf) {
        uintptr_t a = (uintptr_t)cfg->blob_buf, b = (uintptr_t)cfg->spare_buf;
        if((a < b ? b-a : a-b) >= cfg->blob_cap) host->spare_buf = cfg->spare_buf;
    }
    if(host->blob_buf && host->blob_cap) {
        host->info.rx_slots = host->spare_buf ? 2u : 1u;
        host->info.max_bundle_bytes = host->blob_cap;
    }
    host->arena_min = cfg->arena_min;
    host->draw_target = cfg->draw_target;
    host->catalog = cfg->catalog;
    host->invalid_catalog = !vk_host_set_caps(host, cfg->caps, cfg->cap_count, cfg->cap_user);
    vk_hmr_reset(&host->hmr, host->blob_buf, host->blob_cap);
}

void vk_host_cancel_rx(vk_host_t *host)
{
    if(!host) return;
    host->sim_len = 0u;
    host->sim_active = false;
    vk_hmr_reset(&host->hmr, vk_host_receive_buffer(host->active, host->blob_buf,
                                                    host->spare_buf), host->blob_cap);
}

static void vk_host_retire(vk_host_t *host)
{
    vk_app_retire(&host->app);
    if(host->mounted && host->ops.unbind) host->ops.unbind(&host->app, host->user);
    vk_app_deinit(&host->app);
    host->mounted = false;
    host->dirty = false;
}

static void vk_host_release_arena(vk_host_t *host)
{
    if(host->arena && host->ops.free) host->ops.free(host->arena, host->user);
    host->arena = NULL;
    host->arena_size = 0u;
}

void vk_host_deinit(vk_host_t *host)
{
    if(!host) return;
    vk_host_retire(host);
    vk_host_release_arena(host);
    host->active = host->pending = (vk_host_image_t){0};
    host->want_persist = false;
    vk_host_cancel_rx(host);
}

/* A fixed arena ceiling and a reusable allocation have different meanings.
 * Validate the hard ceiling before retiring the live session. */
static size_t vk_host_arena_need(const vk_host_t *host, vk_host_image_t image)
{
    size_t need = vk_app_measure_ram_ex(image.bytes, image.size, host->workspace);
    size_t limit = host->info.fixed_arena_abi ? host->info.arena_bytes : SIZE_MAX;
    if(!need || host->arena_min > limit) return 0;
    if(need > limit || (host->arena && need > host->arena_size)) {
        size_t minimum = vk_app_measure_ram_min(image.bytes, image.size, host->workspace);
        if(!minimum || minimum > limit) return 0;
        if(host->arena && minimum <= host->arena_size) return minimum;
        if(need > limit) return limit;
    }
    return need;
}

/* The caller has validated the complete image and released the old session.
 * Reuse one arena. Growing it must never require old + new capacity. */
static uint32_t vk_host_install(vk_host_t *host, vk_host_image_t image, size_t need)
{
    if(need > host->arena_size) {
        vk_host_release_arena(host);
        size_t bytes = need < host->arena_min ? host->arena_min : need;
        if(host->ops.alloc) host->arena = host->ops.alloc(16u, bytes, host->user);
        if(!host->arena) return 0x80000002u;
        host->arena_size = bytes;
    }
    const vk_app_callbacks_t cbs = { .on_signal = vk_host_on_signal_bridge };
    if(!vk_app_prepare_viewport(&host->app, host->arena, host->arena_size,
            image.bytes, image.size, host->draw_target, &cbs, host, host->workspace,
            (uint16_t)host->info.width, (uint16_t)host->info.height)) return 0x80000003u;
    host->mounted = true;
    if(host->ops.bind && !host->ops.bind(&host->app,host->user)) return 0x80000005u;
    host->dirty = true;
    return 0u;
}

static void vk_host_rollback(vk_host_t *host)
{
    vk_host_retire(host);
    host->pending = (vk_host_image_t){0};
    host->want_persist = false;
    host->diag_sent = true; /* recovery paint must not acknowledge a failed push */
    if(host->active.bytes) {
        size_t n = vk_host_arena_need(host, host->active);
        if(n && !vk_host_install(host,host->active,n)) return;
        vk_host_retire(host);
    }
    vk_host_release_arena(host);
}

static void vk_host_expire(vk_host_t *host, uint32_t now_ms)
{
    if((host->sim_active || vk_hmr_busy(&host->hmr)) && now_ms - host->hmr_last_rx_ms > 2000u)
        vk_host_cancel_rx(host);
}

static void vk_host_reply_fps(vk_host_t *host, uint32_t now_ms)
{
    uint32_t span = now_ms - host->fps_win_ms;
    uint32_t fps10 = span ? (uint32_t)((uint64_t)host->fps_frames * 10000u / span) : 0u;
    char line[80];
    vk_wbuf_t w = { line, sizeof(line), 0u, false };
    line[0] = '\0';
    vk_wb_str(&w, "FPS ");
    vk_wb_u32(&w, fps10 / 10u);
    vk_wb_str(&w, ".");
    vk_wb_u32(&w, fps10 % 10u);
    vk_wb_str(&w, " (rects=");  vk_wb_u32(&w, host->dirty_rects_last);
    vk_wb_str(&w, " px=");      vk_wb_u32(&w, host->dirty_pixels_last);
    vk_wb_str(&w, " dirty=");   vk_wb_u32(&w, host->fps_dirty_frames);
    vk_wb_str(&w, "/");         vk_wb_u32(&w, host->fps_dirty_frames + host->fps_full_frames);
    vk_wb_str(&w, ")\n");
    if(!w.overflow && host->ops.write_reply != NULL) {
        host->ops.write_reply(line, w.len, host->user);
    }
    host->fps_frames = 0u;
    host->fps_full_frames = 0u;
    host->fps_dirty_frames = 0u;
    host->fps_win_ms = now_ms;
}

static void vk_host_reply_info(vk_host_t *host)
{
    char buf[1536];
    size_t n = host->invalid_catalog ? 0 : vk_host_format_catalog(buf, sizeof(buf), &host->info,
                                            host->caps, host->cap_count, host->catalog);
    if(!n) vk_host_reply_str(host, VK_HOST_INFO_ERROR);
    if(n > 0u && host->ops.write_reply != NULL) {
        host->ops.write_reply(buf, n, host->user);
    }
}

/* The caller bounds each slice to the remaining header or payload. */
static bool vk_host_feed_binary(vk_host_t *host, const uint8_t *data, uint32_t len,
                                uint32_t now_ms)
{
    vk_hmr_t *rx = &host->hmr;
    int fed;
    if(!rx->state) {
        fed = vk_hmr_feed(rx, data, len);
    } else {
        if(vk_hmr_frame_kind(rx) == VK_HMR_KIND_EXT_ASSET ||
           (vk_hmr_frame_kind(rx) == VK_HMR_KIND_PERSIST_VKP &&
            (!host->info.can_persist || !host->ops.persist))) {
            /* Drain unsupported frames without writing into a live buffer. */
            size_t left = rx->total - rx->pos;
            if(len < left) rx->pos += (uint32_t)len;
            else {
                vk_host_reply_str(host, vk_hmr_frame_kind(rx) == VK_HMR_KIND_EXT_ASSET ?
                                  "VK_ASSET_ERR\n" : "VK_PERSIST_UNSUPPORTED\n");
                vk_host_cancel_rx(host);
            }
            return true;
        }
        if(host->active.bytes == rx->buf) {
            vk_host_retire(host);
            host->active = (vk_host_image_t){0};
        }
        fed = vk_hmr_feed(rx, data, (uint32_t)len);
    }
    if(fed < 0) {
        vk_host_reply_u32(host, 0x80000000u | (uint32_t)vk_hmr_last_status(rx));
        vk_host_cancel_rx(host);
    } else if(fed == 1) {
        vk_host_image_t candidate = {rx->buf,rx->total};
        size_t need = vk_host_arena_need(host, candidate);
        uint32_t status = 0u;
        if(!need) status = 0x80000002u;
        else if(host->info.width < 0 || host->info.width > UINT16_MAX ||
                host->info.height < 0 || host->info.height > UINT16_MAX) status = 0x80000003u;
        else {
            vk_host_retire(host);
            status = vk_host_install(host, candidate, need);
            if(status) vk_host_rollback(host);
        }
        if(!status) {
            host->pending = candidate;
            host->want_persist = vk_hmr_frame_kind(rx) == VK_HMR_KIND_PERSIST_VKP;
            host->diag_sent = false;
            host->fps_frames = host->fps_full_frames = host->fps_dirty_frames = 0u;
            host->fps_win_ms = host->metric_fps_ms = now_ms;
            host->metric_fps_frames = 0u;
        }
        if(status || !host->want_persist) vk_host_reply_u32(host,status);
        vk_host_cancel_rx(host);
    }
    return fed >= 0;
}

/* Share the touch line storage with split VK_INFO probes. A full buffer
 * marks a rejected line until its terminator, cancellation or timeout. */
static void vk_host_feed_text(vk_host_t *host, uint8_t ch, uint32_t now_ms)
{
    static const char query[] = "VK_INFO";
    if(ch == '\r' || ch == '\n') {
        if(host->sim_len && host->sim_len < sizeof(host->sim_buf)) {
            host->sim_buf[host->sim_len] = '\0';
            if(vk_host_exec_sim_touch(&host->app, host->sim_buf, now_ms))
                vk_host_reply_str(host, "TOK\n");
        }
    } else {
        host->sim_active = true;
        if(ch == 0) host->sim_len = sizeof(host->sim_buf);
        if(host->sim_len < sizeof(host->sim_buf))
            host->sim_buf[host->sim_len++] = (char)ch;
        /* Preserve the legacy seven-byte query without a newline. */
        if(host->sim_len != sizeof(query)-1u ||
           memcmp(host->sim_buf, query, sizeof(query)-1u) != 0) return;
        vk_host_reply_info(host);
    }
    host->sim_active = false;
    host->sim_len = 0u;
}

vk_host_feed_result_t vk_host_feed(vk_host_t *host, const uint8_t *data, size_t len,
                                   uint32_t now_ms)
{
    if(!host || !data || !len) return VK_HOST_FEED_OK;
    vk_host_expire(host, now_ms);
    host->hmr_last_rx_ms = now_ms;
    vk_hmr_t *rx = &host->hmr;
    while(len) {
        if(!vk_hmr_busy(rx)) {
            uint8_t ch = *data;
            if(host->sim_active || ch == 'T' || ch == 'V' || ch == '\r' || ch == '\n') {
                vk_host_feed_text(host, ch, now_ms);
                ++data;
                --len;
                continue;
            }
            if(ch == 'F') {
                vk_host_reply_fps(host, now_ms);
                ++data;
                --len;
                continue;
            }
            if(ch == 0x04u) return VK_HOST_FEED_EXIT;
            /* HMR is stop-and-wait. Never overwrite an unconfirmed image. */
            if(host->pending.bytes) {
                vk_host_reply_u32(host, 0x80000006u);
                break;
            }
        }
        uint32_t n = rx->state ? rx->total - rx->pos : VK_HMR_HEADER - rx->hdr_len;
        if(n > len) n = (uint32_t)len;
        if(!n || !vk_host_feed_binary(host, data, n, now_ms)) break;
        data += n;
        len -= n;
    }
    return VK_HOST_FEED_OK;
}

bool vk_host_service(vk_host_t *host, uint32_t now_ms)
{
    if(host == NULL) return false;
    vk_host_expire(host, now_ms);
    if(!host->mounted) return false;
    if(!vk_app_is_live(&host->app)) return true; /* paint only */

    if(host->metric_fps_ms == 0u) {
        host->metric_fps_ms = now_ms;
    } else if((now_ms - host->metric_fps_ms) >= 1000u) {
        uint32_t span = now_ms - host->metric_fps_ms;
        uint32_t cur_fps = (uint32_t)(((uint64_t)host->metric_fps_frames * 1000u + span / 2u) / span);
        host->info.fps = cur_fps;
        vk_app_set_value_by_name(&host->app, "fps", (int32_t)cur_fps);
        if(host->ops.on_fps != NULL) {
            host->ops.on_fps(&host->app, cur_fps, host->user);
        }
        host->metric_fps_frames = 0u;
        host->metric_fps_ms = now_ms;
    }
    return true;
}

bool vk_host_tick(vk_host_t *host, uint32_t now_ms)
{
    return vk_host_service(host, now_ms) &&
           vk_app_tick(&host->app, now_ms);
}

void vk_host_account_frame(vk_host_t *host, bool full_frame,
                           uint32_t dirty_rects, uint32_t dirty_pixels,
                           int blit_status)
{
    if(!host || !host->mounted) return;
    if(host->pending.bytes) {
        bool persist = host->want_persist;
        bool ok = !blit_status && (!persist || host->ops.persist(host->pending.bytes,
                                                host->pending.size,host->user));
        if(persist) {
            vk_host_reply_str(host, blit_status ? "VK_PERSIST_ERR_PAINT\n" :
                              ok ? "VK_PERSIST_OK\n" : "VK_PERSIST_ERR_SAVE\n");
            host->diag_sent = true;
        } else if(blit_status) {
            vk_host_reply_u32(host,0x5a000001u);
        }
        if(!ok) {
            vk_host_rollback(host);
            vk_host_cancel_rx(host);
            return;
        }
        host->active = host->pending;
        host->pending = (vk_host_image_t){0};
        host->want_persist = false;
        vk_host_cancel_rx(host);
    }
    if(blit_status) { host->dirty = true; return; }
    host->fps_frames++;
    host->metric_fps_frames++;
    if(full_frame) host->fps_full_frames++;
    else host->fps_dirty_frames++;
    host->dirty_rects_last = dirty_rects;
    host->dirty_pixels_last = dirty_pixels;
    host->dirty = false;
    /* A rollback remount also needs its own first successful paint. */
    if(vk_app_activate(&host->app) && host->ops.on_mounted)
        host->ops.on_mounted(&host->app, host->user);
    if(!host->diag_sent) {
        host->diag_sent = true;
        vk_host_reply_u32(host, 0x5a000000u | (uint32_t)(blit_status & 0xffff));
    }
}
