#include "viewkiln/workspace/vk_app.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "viewkiln/backend/vk_backend_fb_target.h"
#include "vk_host_vkp.h"

#ifdef VK_SIM_ENABLE_SDL
#include "viewkiln/backend/vk_backend_platform.h"
#endif

#ifdef VK_SIM_ENABLE_ARM2D
#include "viewkiln/backend/vk_backend_arm2d.h"
#endif

typedef enum {
    SIM_BE_SOFTWARE = 0,
    SIM_BE_SDL,
    SIM_BE_ARM2D,
    SIM_BE_ARM2D_PFB
} sim_backend_t;

static double now_us(void)
{
    return (double)clock() * (1000000.0 / (double)CLOCKS_PER_SEC);
}

static bool save_bmp24(const char *path, const uint16_t *fb, int32_t w, int32_t h)
{
    if(path == NULL || fb == NULL || w <= 0 || h <= 0) return false;
    FILE *f = fopen(path, "wb");
    if(f == NULL) return false;

    uint32_t row_raw = (uint32_t)w * 3u;
    uint32_t row_pad = (4u - (row_raw & 3u)) & 3u;
    uint32_t stride = row_raw + row_pad;
    uint32_t img_bytes = stride * (uint32_t)h;
    uint32_t file_bytes = 54u + img_bytes;

    uint8_t hdr[54];
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B';
    hdr[1] = 'M';
    hdr[2] = (uint8_t)(file_bytes);
    hdr[3] = (uint8_t)(file_bytes >> 8);
    hdr[4] = (uint8_t)(file_bytes >> 16);
    hdr[5] = (uint8_t)(file_bytes >> 24);
    hdr[10] = 54u;
    hdr[14] = 40u;
    hdr[18] = (uint8_t)(w);
    hdr[19] = (uint8_t)(w >> 8);
    hdr[20] = (uint8_t)(w >> 16);
    hdr[21] = (uint8_t)(w >> 24);
    hdr[22] = (uint8_t)(h);
    hdr[23] = (uint8_t)(h >> 8);
    hdr[24] = (uint8_t)(h >> 16);
    hdr[25] = (uint8_t)(h >> 24);
    hdr[26] = 1u;
    hdr[28] = 24u;
    hdr[34] = (uint8_t)(img_bytes);
    hdr[35] = (uint8_t)(img_bytes >> 8);
    hdr[36] = (uint8_t)(img_bytes >> 16);
    hdr[37] = (uint8_t)(img_bytes >> 24);

    if(fwrite(hdr, 1u, sizeof(hdr), f) != sizeof(hdr)) {
        fclose(f);
        return false;
    }

    uint8_t *row = (uint8_t *)calloc(1u, stride);
    if(row == NULL) {
        fclose(f);
        return false;
    }
    for(int32_t y = h - 1; y >= 0; y--) {
        const uint16_t *src = fb + (size_t)y * (size_t)w;
        for(int32_t x = 0; x < w; x++) {
            uint16_t c = src[x];
            uint8_t r5 = (uint8_t)((c >> 11) & 0x1Fu);
            uint8_t g6 = (uint8_t)((c >> 5) & 0x3Fu);
            uint8_t b5 = (uint8_t)(c & 0x1Fu);
            row[x * 3 + 0] = (uint8_t)((b5 * 255u) / 31u);
            row[x * 3 + 1] = (uint8_t)((g6 * 255u) / 63u);
            row[x * 3 + 2] = (uint8_t)((r5 * 255u) / 31u);
        }
        if(fwrite(row, 1u, stride, f) != stride) {
            free(row);
            fclose(f);
            return false;
        }
    }
    free(row);
    fclose(f);
    return true;
}

static bool save_bmp24_rgba(const char *path, const uint8_t *rgba, int32_t w, int32_t h)
{
    if(path == NULL || rgba == NULL || w <= 0 || h <= 0) return false;
    FILE *f = fopen(path, "wb");
    if(f == NULL) return false;

    uint32_t row_raw = (uint32_t)w * 3u;
    uint32_t row_pad = (4u - (row_raw & 3u)) & 3u;
    uint32_t stride = row_raw + row_pad;
    uint32_t img_bytes = stride * (uint32_t)h;
    uint32_t file_bytes = 54u + img_bytes;

    uint8_t hdr[54];
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B';
    hdr[1] = 'M';
    hdr[2] = (uint8_t)(file_bytes);
    hdr[3] = (uint8_t)(file_bytes >> 8);
    hdr[4] = (uint8_t)(file_bytes >> 16);
    hdr[5] = (uint8_t)(file_bytes >> 24);
    hdr[10] = 54u;
    hdr[14] = 40u;
    hdr[18] = (uint8_t)(w);
    hdr[19] = (uint8_t)(w >> 8);
    hdr[20] = (uint8_t)(w >> 16);
    hdr[21] = (uint8_t)(w >> 24);
    hdr[22] = (uint8_t)(h);
    hdr[23] = (uint8_t)(h >> 8);
    hdr[24] = (uint8_t)(h >> 16);
    hdr[25] = (uint8_t)(h >> 24);
    hdr[26] = 1u;
    hdr[28] = 24u;
    hdr[34] = (uint8_t)(img_bytes);
    hdr[35] = (uint8_t)(img_bytes >> 8);
    hdr[36] = (uint8_t)(img_bytes >> 16);
    hdr[37] = (uint8_t)(img_bytes >> 24);

    if(fwrite(hdr, 1u, sizeof(hdr), f) != sizeof(hdr)) {
        fclose(f);
        return false;
    }

    uint8_t *row = (uint8_t *)calloc(1u, stride);
    if(row == NULL) {
        fclose(f);
        return false;
    }
    for(int32_t y = h - 1; y >= 0; y--) {
        const uint8_t *src = rgba + (size_t)y * (size_t)w * 4u;
        for(int32_t x = 0; x < w; x++) {
            row[x * 3 + 0] = src[x * 4 + 2];
            row[x * 3 + 1] = src[x * 4 + 1];
            row[x * 3 + 2] = src[x * 4 + 0];
        }
        if(fwrite(row, 1u, stride, f) != stride) {
            free(row);
            fclose(f);
            return false;
        }
    }
    free(row);
    fclose(f);
    return true;
}

static bool save_raw_bytes(const char *path, const void *buf, size_t bytes)
{
    if(path == NULL || buf == NULL || bytes == 0u) return false;
    FILE *f = fopen(path, "wb");
    if(f == NULL) return false;
    size_t wrote = fwrite(buf, 1u, bytes, f);
    fclose(f);
    return wrote == bytes;
}

static size_t count_non_zero_rgba(const uint8_t *rgba, int32_t w, int32_t h)
{
    size_t nz = 0u;
    size_t n = (size_t)w * (size_t)h;
    for(size_t i = 0u; i < n; i++) {
        if(rgba[i * 4u + 0u] || rgba[i * 4u + 1u] || rgba[i * 4u + 2u]) nz++;
    }
    return nz;
}

static bool save_raw565(const char *path, const uint16_t *fb, int32_t w, int32_t h)
{
    if(path == NULL || fb == NULL || w <= 0 || h <= 0) return false;
    FILE *f = fopen(path, "wb");
    if(f == NULL) return false;
    size_t count = (size_t)w * (size_t)h;
    size_t wrote = fwrite(fb, sizeof(uint16_t), count, f);
    fclose(f);
    return wrote == count;
}

static size_t count_non_zero_pixels(const uint16_t *fb, int32_t w, int32_t h)
{
    size_t total = (size_t)w * (size_t)h;
    size_t nz = 0u;
    for(size_t i = 0u; i < total; i++) {
        if(fb[i] != 0u) nz++;
    }
    return nz;
}

#ifdef VK_SIM_ENABLE_ARM2D
static void diff_rgb565(const uint16_t *a, const uint16_t *b, int32_t w, int32_t h,
                        size_t *out_diff_px, int32_t *out_max_diff)
{
    size_t total = (size_t)w * (size_t)h;
    size_t diff_px = 0u;
    int32_t max_diff = 0;
    for(size_t i = 0u; i < total; i++) {
        if(a[i] == b[i]) continue;
        int32_t dr = (int32_t)((a[i] >> 11) & 0x1Fu) - (int32_t)((b[i] >> 11) & 0x1Fu);
        int32_t dg = (int32_t)((a[i] >> 5) & 0x3Fu) - (int32_t)((b[i] >> 5) & 0x3Fu);
        int32_t db = (int32_t)(a[i] & 0x1Fu) - (int32_t)(b[i] & 0x1Fu);
        if(dr < 0) dr = -dr;
        if(dg < 0) dg = -dg;
        if(db < 0) db = -db;
        int32_t m = dr > dg ? dr : dg;
        if(db > m) m = db;
        diff_px++;
        if(m > max_diff) max_diff = m;
    }
    *out_diff_px = diff_px;
    *out_max_diff = max_diff;
}

typedef struct {
    vk_host_vkp_t *host;
    vk_arm2d_target_t *arm;
    vk_draw_target_t target;
    uint16_t *full_fb;
    int32_t w;
    int32_t h;
    bool allow_backdrop;
    bool failed;
} arm2d_render_ctx_t;

typedef struct {
    uint16_t *dst_fb;
    int32_t screen_w;
    int32_t screen_h;
    uint32_t bands_flushed;
} arm2d_pfb_sink_t;

static void sim_arm2d_flush(void *user, int32_t x, int32_t y, int32_t w, int32_t h,
                            const uint16_t *pixels)
{
    arm2d_pfb_sink_t *sink = (arm2d_pfb_sink_t *)user;
    if(sink == NULL || pixels == NULL) return;
    sink->bands_flushed++;
    if(sink->dst_fb == NULL || x < 0 || y < 0 || x + w > sink->screen_w || y + h > sink->screen_h)
        return;
    for(int32_t row = 0; row < h; row++) {
        memcpy(sink->dst_fb + (size_t)(y + row) * (size_t)sink->screen_w + (size_t)x,
               pixels + (size_t)row * (size_t)w,
               (size_t)w * sizeof(uint16_t));
    }
}

static void sim_arm2d_render_cb(void *user)
{
    arm2d_render_ctx_t *rc = (arm2d_render_ctx_t *)user;
    if(rc == NULL) return;
    if(!vk_host_vkp_render_to(rc->host, &rc->target,
                             rc->allow_backdrop ? rc->full_fb : NULL,
                             rc->w, rc->h)) rc->failed = true;
}

static bool sim_arm2d_repaint_query(void *user, int32_t x, int32_t y, int32_t w, int32_t h)
{
    return vk_host_vkp_repaint_intersects((const vk_host_vkp_t *)user, x, y, w, h);
}
#endif

static const char *backend_name(sim_backend_t be)
{
    switch(be) {
        case SIM_BE_SOFTWARE:  return "software";
        case SIM_BE_SDL:       return "sdl";
        case SIM_BE_ARM2D:     return "arm2d";
        case SIM_BE_ARM2D_PFB: return "arm2d-pfb";
        default:               return "unknown";
    }
}

static bool parse_backend(const char *s, sim_backend_t *out)
{
    if(strcmp(s, "software") == 0)  { *out = SIM_BE_SOFTWARE;  return true; }
    if(strcmp(s, "sdl") == 0)       { *out = SIM_BE_SDL;       return true; }
    if(strcmp(s, "arm2d") == 0)     { *out = SIM_BE_ARM2D;     return true; }
    if(strcmp(s, "arm2d-pfb") == 0) { *out = SIM_BE_ARM2D_PFB; return true; }
    return false;
}

static void print_usage(const char *argv0)
{
    fprintf(stderr,
            "Usage: %s <file.vkp|.uib> [options]\n"
            "  --viewport WIDTH HEIGHT\n"
            "  --backend software|sdl|arm2d|arm2d-pfb\n"
            "  --events <tokens>    e.g. \"m100,80;c100,80;t250;s1;kTAB;kENTER\"\n"
            "  --tick <ms>          advance animator clock once before capture\n"
            "  --frames <n>         step <n> frames by --step-ms (default 16ms)\n"
            "  --step-ms <ms>       delta ms per stepped frame\n"
            "  --band-h <px>        PFB band height for arm2d-pfb (default 32)\n"
            "  --shot <out.bmp>     save final RGB565 frame as 24-bit BMP\n"
            "  --raw <out.raw>      save final RGB565 frame as raw little-endian pixels\n"
            "  --compare-ref        compare software ref vs Arm-2D full vs Arm-2D PFB + dirty skip\n"
            "  --max-diff <N>       max allowed RGB565 channel diff for ref vs arm2d-full (default 1)\n"
            "  --hmr                watch input file mtime and live-reload in sdl mode\n"
            "  --json               emit single-line JSON metrics\n",
            argv0);
}

int main(int argc, char **argv)
{
    const char *input_path = NULL;
#if defined(VK_SIM_ENABLE_SDL)
    sim_backend_t backend = SIM_BE_SDL;
#elif defined(VK_SIM_ENABLE_ARM2D)
    sim_backend_t backend = SIM_BE_ARM2D_PFB;
#else
    sim_backend_t backend = SIM_BE_SOFTWARE;
#endif
    const char *events = NULL;
    const char *shot_path = NULL;
    const char *raw_path = NULL;
    uint32_t tick_ms = 0u;
    uint32_t frames = 0u;
    uint32_t step_ms = 16u;
    int32_t band_h = 32;
    bool compare_ref = false;
    int32_t max_diff = 1;
    bool hmr = false;
    bool json_out = false;
    uint16_t viewport[2] = {0,0};

    for(int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if(strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if(strcmp(a, "--backend") == 0 && i + 1 < argc) {
            if(!parse_backend(argv[++i], &backend)) {
                fprintf(stderr, "error: unknown backend %s\n", argv[i]);
                return 2;
            }
        } else if(strcmp(a, "--viewport") == 0 && i + 2 < argc) {
            for(int k = 0; k < 2; ++k) {
                char *end;
                long dim = strtol(argv[++i], &end, 10);
                if(*end || dim < 1 || dim > UINT16_MAX) return 2;
                viewport[k] = (uint16_t)dim;
            }
        } else if(strcmp(a, "--events") == 0 && i + 1 < argc) {
            events = argv[++i];
        } else if(strcmp(a, "--tick") == 0 && i + 1 < argc) {
            tick_ms = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if(strcmp(a, "--frames") == 0 && i + 1 < argc) {
            frames = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if(strcmp(a, "--step-ms") == 0 && i + 1 < argc) {
            step_ms = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if(strcmp(a, "--band-h") == 0 && i + 1 < argc) {
            band_h = atoi(argv[++i]);
        } else if(strcmp(a, "--shot") == 0 && i + 1 < argc) {
            shot_path = argv[++i];
        } else if(strcmp(a, "--raw") == 0 && i + 1 < argc) {
            raw_path = argv[++i];
        } else if(strcmp(a, "--compare-ref") == 0) {
            compare_ref = true;
        } else if(strcmp(a, "--max-diff") == 0 && i + 1 < argc) {
            max_diff = atoi(argv[++i]);
        } else if(strcmp(a, "--hmr") == 0) {
            hmr = true;
        } else if(strcmp(a, "--json") == 0) {
            json_out = true;
        } else if(a[0] == '-') {
            fprintf(stderr, "error: unknown or incomplete option %s\n", a);
            return 2;
        } else if(input_path == NULL) {
            input_path = a;
        } else {
            fprintf(stderr, "error: unexpected positional argument %s\n", a);
            return 2;
        }
    }

    if(input_path == NULL) {
        print_usage(argv[0]);
        return 2;
    }

#ifndef VK_SIM_ENABLE_SDL
    (void)hmr;
    (void)max_diff;

    if(backend == SIM_BE_SDL) {
        fprintf(stderr, "error: this binary was built without SDL2 support; run vk_sim_sdl.exe\n");
        return 2;
    }
#endif
#ifndef VK_SIM_ENABLE_ARM2D
    if(backend == SIM_BE_ARM2D || backend == SIM_BE_ARM2D_PFB || compare_ref) {
        fprintf(stderr, "error: this binary was built without Arm-2D support; run vk_sim_arm2d.exe\n");
        return 2;
    }
#endif

    vk_host_vkp_t host;
    vk_host_vkp_init(&host);
    host.viewport_w = viewport[0];
    host.viewport_h = viewport[1];
    if(!vk_host_vkp_load_file(&host, input_path)) {
        fprintf(stderr, "error: failed to load and validate %s\n", input_path);
        vk_host_vkp_deinit(&host);
        return 1;
    }

    int32_t w = vk_host_vkp_width(&host);
    int32_t h = vk_host_vkp_height(&host);
    if(band_h <= 0 || band_h > h) band_h = h;

    if(events != NULL) {
        (void)vk_host_vkp_replay_events(&host, events);
    }
    if(tick_ms > 0u) {
        (void)vk_host_vkp_tick(&host, tick_ms);
    }
    for(uint32_t f = 0u; f < frames; f++) {
        (void)vk_host_vkp_tick(&host, step_ms);
    }

    (void)hmr;
    (void)max_diff;

    if(backend == SIM_BE_SDL) {
#ifdef VK_SIM_ENABLE_SDL
        char title[128];
        snprintf(title, sizeof(title), "ViewKiln Simulator [%s] (%dx%d)",
                 host.is_bundle ? "VKP1" : "VKU1", (int)w, (int)h);
        vk_platform_t *plat = vk_platform_create(w, h, title);
        if(plat == NULL) {
            fprintf(stderr, "error: vk_platform_create(SDL) failed\n");
            vk_host_vkp_deinit(&host);
            return 1;
        }
        vk_draw_target_t dt = vk_platform_target(plat);
        struct stat st;
        time_t last_mtime = (stat(input_path, &st) == 0) ? st.st_mtime : 0;
        uint32_t hmr_accum_ms = 0u;

        bool running = true;
        while(running) {
            vk_backend_event_t ev;
            while(vk_platform_poll(plat, &ev)) {
                bool quit = false;
                (void)vk_host_vkp_handle_event(&host, &ev, &quit);
                if(quit) {
                    running = false;
                    break;
                }
            }
            if(!running) break;

            if(hmr && hmr_accum_ms >= 250u) {
                hmr_accum_ms = 0u;
                if(stat(input_path, &st) == 0 && st.st_mtime != last_mtime) {
                    last_mtime = st.st_mtime;
                    if(vk_host_vkp_load_file(&host, input_path)) {
                        fprintf(stderr, "[HMR] reloaded %s (RAM=%zu B)\n",
                                input_path, vk_host_vkp_ram_bytes(&host));
                    } else {
                        fprintf(stderr, "[HMR] rejected invalid reload; keeping previous UI\n");
                    }
                }
            }

            (void)vk_host_vkp_tick(&host, 16u);
            hmr_accum_ms += 16u;

            int32_t fw = 0, fh = 0;
            uint16_t *fb_rw = (uint16_t *)(uintptr_t)vk_platform_fb(plat, &fw, &fh);
            if(!vk_host_vkp_render_to(&host, &dt, fb_rw, fw, fh)) {
                fprintf(stderr, "render failed: check layer and backdrop resources\n");
                vk_platform_destroy(plat);
                vk_host_vkp_deinit(&host);
                return 1;
            }
            vk_platform_present(plat);
            if(shot_path != NULL) {
                save_bmp24(shot_path, vk_platform_fb(plat, &fw, &fh), fw, fh);
                shot_path = NULL;
                if(!hmr && raw_path == NULL) {
                    /* Allow fast non-interactive screenshot smoke runs with --shot */
                }
            }
            if(raw_path != NULL) {
                save_raw565(raw_path, vk_platform_fb(plat, &fw, &fh), fw, fh);
                raw_path = NULL;
            }
            vk_platform_delay(plat, 16u);
        }
        vk_platform_destroy(plat);
        vk_host_vkp_deinit(&host);
        return 0;
#endif
    }

    size_t px_count = (size_t)w * (size_t)h;
    uint16_t *fb = (uint16_t *)calloc(px_count, sizeof(uint16_t));
    if(fb == NULL) {
        vk_host_vkp_deinit(&host);
        return 1;
    }

    uint32_t bands_flushed = 0u;
    double t0 = now_us();

#ifdef VK_SIM_ENABLE_ARM2D
    if(compare_ref) {
        uint16_t *ref_fb = (uint16_t *)calloc(px_count, sizeof(uint16_t));
        uint16_t *full_fb = (uint16_t *)calloc(px_count, sizeof(uint16_t));
        uint16_t *pfb_band = (uint16_t *)calloc((size_t)w * (size_t)band_h, sizeof(uint16_t));
        if(!ref_fb || !full_fb || !pfb_band) {
            free(ref_fb);
            free(full_fb);
            free(pfb_band);
            free(fb);
            vk_host_vkp_deinit(&host);
            return 1;
        }

        vk_fb_target_t ref_target;
        vk_fb_target_init(&ref_target, ref_fb, w, h);
        vk_draw_target_t ref_dt = vk_fb_target_draw(&ref_target);
        bool reference_ok = vk_host_vkp_render_to(&host, &ref_dt, ref_fb, w, h);

        vk_arm2d_target_t arm_full;
        vk_arm2d_target_init_fb(&arm_full, full_fb, w, h);
        arm2d_render_ctx_t full_ctx = {
            .host = &host,
            .arm = &arm_full,
            .target = vk_arm2d_target_draw(&arm_full),
            .full_fb = full_fb,
            .w = w,
            .h = h,
            .allow_backdrop = true,
        };
        vk_arm2d_target_render_frame(&arm_full, sim_arm2d_render_cb, &full_ctx);

        arm2d_pfb_sink_t sink = { .dst_fb = fb, .screen_w = w, .screen_h = h, .bands_flushed = 0u };
        vk_arm2d_target_t arm_pfb;
        vk_arm2d_target_init_pfb(&arm_pfb, w, h, pfb_band, band_h, sim_arm2d_flush, &sink);
        arm2d_render_ctx_t pfb_ctx = {
            .host = &host,
            .arm = &arm_pfb,
            .target = vk_arm2d_target_draw(&arm_pfb),
            .full_fb = NULL,
            .w = w,
            .h = h,
            .allow_backdrop = false,
        };
        vk_arm2d_target_render_frame(&arm_pfb, sim_arm2d_render_cb, &pfb_ctx);
        bands_flushed = sink.bands_flushed;

        arm2d_pfb_sink_t clean_sink = { .dst_fb = NULL, .screen_w = w, .screen_h = h, .bands_flushed = 0u };
        vk_arm2d_target_t arm_clean;
        vk_arm2d_target_init_pfb(&arm_clean, w, h, pfb_band, band_h, sim_arm2d_flush, &clean_sink);
        arm2d_render_ctx_t clean_ctx = {
            .host = &host,
            .arm = &arm_clean,
            .target = vk_arm2d_target_draw(&arm_clean),
            .full_fb = NULL,
            .w = w,
            .h = h,
            .allow_backdrop = false,
        };
        vk_host_vkp_repaint_clear(&host);
        vk_arm2d_target_set_repaint_query(&arm_clean, sim_arm2d_repaint_query, &host);
        vk_arm2d_target_render_frame(&arm_clean, sim_arm2d_render_cb, &clean_ctx);

        double dt_us = now_us() - t0;
        size_t ref_full_diff_px = 0u, full_pfb_diff_px = 0u;
        int32_t ref_full_max_diff = 0, full_pfb_max_diff = 0;
        diff_rgb565(ref_fb, full_fb, w, h, &ref_full_diff_px, &ref_full_max_diff);
        diff_rgb565(full_fb, fb, w, h, &full_pfb_diff_px, &full_pfb_max_diff);

        size_t nz = count_non_zero_pixels(fb, w, h);
        if(shot_path != NULL && !save_bmp24(shot_path, fb, w, h)) {
            fprintf(stderr, "error: failed to write %s\n", shot_path);
        }
        if(raw_path != NULL && !save_raw565(raw_path, fb, w, h)) {
            fprintf(stderr, "error: failed to write %s\n", raw_path);
        }

        bool pass = reference_ok && !full_ctx.failed && !pfb_ctx.failed && !clean_ctx.failed &&
                    (ref_full_max_diff <= max_diff) && (full_pfb_diff_px == 0u) &&
                    (clean_sink.bands_flushed == 0u) && (nz > 0u);
        if(json_out) {
            printf("{\"format\":\"%s\",\"width\":%d,\"height\":%d,\"flash_bytes\":%u,\"ram_bytes\":%zu,\"app_ram_bytes\":%zu,"
                   "\"backend\":\"%s\",\"render_us\":%.0f,\"non_zero_pixels\":%zu,"
                   "\"signals\":%u,\"last_signal_id\":%u,\"last_signal_value\":%d,"
                   "\"bands_flushed\":%u,\"clean_bands_flushed\":%u,"
                   "\"ref_vs_full_diff_px\":%zu,\"ref_vs_full_max_diff\":%d,"
                   "\"full_vs_pfb_diff_px\":%zu,\"full_vs_pfb_max_diff\":%d,\"pass\":%s}\n",
                   host.is_bundle ? "VKP1" : "VKU1", (int)w, (int)h,
                   host.blob_size, vk_host_vkp_ram_bytes(&host),
                   vk_app_measure_ram(host.blob_copy, host.blob_size), backend_name(backend), dt_us, nz,
                   host.signal_count, host.last_signal_id, host.last_signal_value,
                   bands_flushed, clean_sink.bands_flushed,
                   ref_full_diff_px, ref_full_max_diff,
                   full_pfb_diff_px, full_pfb_max_diff,
                   pass ? "true" : "false");
        } else {
            printf("%s %dx%d [%s] flash=%u B, ram=%zu B | ref<->full=%zu px (max=%d), "
                   "full<->pfb=%zu px (max=%d), bands=%u, clean_bands=%u -> %s\n",
                   host.is_bundle ? "VKP1" : "VKU1", (int)w, (int)h, backend_name(backend),
                   host.blob_size, vk_host_vkp_ram_bytes(&host),
                   ref_full_diff_px, ref_full_max_diff,
                   full_pfb_diff_px, full_pfb_max_diff,
                   bands_flushed, clean_sink.bands_flushed,
                   pass ? "PASS" : "FAIL");
        }

        free(ref_fb);
        free(full_fb);
        free(pfb_band);
        free(fb);
        vk_host_vkp_deinit(&host);
        return pass ? 0 : 1;
    }

    if(backend == SIM_BE_ARM2D) {
        vk_arm2d_target_t arm;
        vk_arm2d_target_init_fb(&arm, fb, w, h);
        arm2d_render_ctx_t ctx = {
            .host = &host,
            .arm = &arm,
            .target = vk_arm2d_target_draw(&arm),
            .full_fb = fb,
            .w = w,
            .h = h,
            .allow_backdrop = true,
        };
        vk_arm2d_target_render_frame(&arm, sim_arm2d_render_cb, &ctx);
        if(ctx.failed) goto render_error;
        bands_flushed = 1u;
    } else if(backend == SIM_BE_ARM2D_PFB) {
        uint16_t *pfb_band = (uint16_t *)calloc((size_t)w * (size_t)band_h, sizeof(uint16_t));
        if(pfb_band == NULL) {
            free(fb);
            vk_host_vkp_deinit(&host);
            return 1;
        }
        arm2d_pfb_sink_t sink = { .dst_fb = fb, .screen_w = w, .screen_h = h, .bands_flushed = 0u };
        vk_arm2d_target_t arm;
        vk_arm2d_target_init_pfb(&arm, w, h, pfb_band, band_h, sim_arm2d_flush, &sink);
        arm2d_render_ctx_t ctx = {
            .host = &host,
            .arm = &arm,
            .target = vk_arm2d_target_draw(&arm),
            .full_fb = NULL,
            .w = w,
            .h = h,
            .allow_backdrop = false,
        };
        vk_arm2d_target_render_frame(&arm, sim_arm2d_render_cb, &ctx);
        bands_flushed = sink.bands_flushed;
        free(pfb_band);
        if(ctx.failed) goto render_error;
    } else
#endif
    {
        vk_fb_format_t color_fmt = host.ctx.h != NULL
            ? vk_color_fb_normalize_format(host.ctx.h->color_format)
            : VK_FB_FMT_RGB565;
        if(color_fmt != VK_FB_FMT_RGB565) {
            size_t color_bytes = vk_color_fb_buffer_bytes(color_fmt, w, h);
            uint8_t *color_fb = color_bytes > 0u ? (uint8_t *)calloc(1u, color_bytes) : NULL;
            uint8_t *rgba_fb = (uint8_t *)calloc((size_t)w * (size_t)h * 4u, 1u);
            vk_color_fb_target_t ctarget;
            if(color_fb == NULL || rgba_fb == NULL ||
               !vk_color_fb_target_init(&ctarget, color_fb, color_bytes, w, h, 0u, color_fmt)) {
                free(color_fb);
                free(rgba_fb);
                free(fb);
                vk_host_vkp_deinit(&host);
                return 1;
            }
            vk_draw_target_t dt = vk_color_fb_target_draw(&ctarget);
            if(!vk_host_vkp_render_to(&host, &dt, NULL, w, h)) {
                free(color_fb);
                free(rgba_fb);
                goto render_error;
            }
            vk_color_fb_to_rgba8888_rows(&ctarget, 0, h, rgba_fb);
            double dt_us_c = now_us() - t0;
            size_t nz_c = count_non_zero_rgba(rgba_fb, w, h);
            if(shot_path != NULL && !save_bmp24_rgba(shot_path, rgba_fb, w, h)) {
                fprintf(stderr, "error: failed to write %s\n", shot_path);
                free(color_fb);
                free(rgba_fb);
                free(fb);
                vk_host_vkp_deinit(&host);
                return 1;
            }
            if(raw_path != NULL && !save_raw_bytes(raw_path, color_fb, color_bytes)) {
                fprintf(stderr, "error: failed to write %s\n", raw_path);
                free(color_fb);
                free(rgba_fb);
                free(fb);
                vk_host_vkp_deinit(&host);
                return 1;
            }
            if(json_out) {
                printf("{\"format\":\"%s\",\"width\":%d,\"height\":%d,\"color_format\":%u,\"fb_bytes\":%zu,"
                       "\"flash_bytes\":%u,\"ram_bytes\":%zu,\"app_ram_bytes\":%zu,"
                       "\"backend\":\"%s\",\"render_us\":%.0f,\"non_zero_pixels\":%zu,"
                       "\"signals\":%u,\"last_signal_id\":%u,\"last_signal_value\":%d,"
                       "\"bands_flushed\":1}\n",
                       host.is_bundle ? "VKP1" : "VKU1", (int)w, (int)h, (unsigned)color_fmt, color_bytes,
                       host.blob_size, vk_host_vkp_ram_bytes(&host),
                       vk_app_measure_ram(host.blob_copy, host.blob_size), backend_name(backend), dt_us_c, nz_c,
                       host.signal_count, host.last_signal_id, host.last_signal_value);
            } else {
                printf("%s %dx%d fmt=%u fb=%zu B [%s] flash=%u B, ram=%zu B, nonZeroPixels=%zu, signals=%u (%.0f us)\n",
                       host.is_bundle ? "VKP1" : "VKU1", (int)w, (int)h, (unsigned)color_fmt, color_bytes,
                       backend_name(backend), host.blob_size, vk_host_vkp_ram_bytes(&host), nz_c,
                       host.signal_count, dt_us_c);
            }
            free(color_fb);
            free(rgba_fb);
            free(fb);
            vk_host_vkp_deinit(&host);
            return nz_c > 0u ? 0 : 1;
        }
        vk_fb_target_t target;
        vk_fb_target_init(&target, fb, w, h);
        vk_draw_target_t dt = vk_fb_target_draw(&target);
        if(!vk_host_vkp_render_to(&host, &dt, fb, w, h)) goto render_error;
        bands_flushed = 1u;
    }

    double dt_us = now_us() - t0;
    size_t nz = count_non_zero_pixels(fb, w, h);

    if(shot_path != NULL && !save_bmp24(shot_path, fb, w, h)) {
        fprintf(stderr, "error: failed to write %s\n", shot_path);
        free(fb);
        vk_host_vkp_deinit(&host);
        return 1;
    }
    if(raw_path != NULL && !save_raw565(raw_path, fb, w, h)) {
        fprintf(stderr, "error: failed to write %s\n", raw_path);
        free(fb);
        vk_host_vkp_deinit(&host);
        return 1;
    }

    if(json_out) {
        printf("{\"format\":\"%s\",\"width\":%d,\"height\":%d,\"flash_bytes\":%u,\"ram_bytes\":%zu,\"app_ram_bytes\":%zu,"
               "\"backend\":\"%s\",\"render_us\":%.0f,\"non_zero_pixels\":%zu,"
               "\"signals\":%u,\"last_signal_id\":%u,\"last_signal_value\":%d,"
               "\"bands_flushed\":%u}\n",
               host.is_bundle ? "VKP1" : "VKU1", (int)w, (int)h,
               host.blob_size, vk_host_vkp_ram_bytes(&host),
               vk_app_measure_ram(host.blob_copy, host.blob_size), backend_name(backend), dt_us, nz,
               host.signal_count, host.last_signal_id, host.last_signal_value,
               bands_flushed);
    } else {
        printf("%s %dx%d [%s] flash=%u B, ram=%zu B, nonZeroPixels=%zu, signals=%u, bands=%u (%.0f us)\n",
               host.is_bundle ? "VKP1" : "VKU1", (int)w, (int)h, backend_name(backend),
               host.blob_size, vk_host_vkp_ram_bytes(&host), nz,
               host.signal_count, bands_flushed, dt_us);
    }

    free(fb);
    vk_host_vkp_deinit(&host);
    return nz > 0u ? 0 : 1;

render_error:
    fprintf(stderr, "render failed: check layer and backdrop resources\n");
    free(fb);
    vk_host_vkp_deinit(&host);
    return 1;
}
