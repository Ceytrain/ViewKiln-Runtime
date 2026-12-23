#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock_t;
#define VK_HOST_SOCK_INVALID INVALID_SOCKET
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
typedef int sock_t;
#define VK_HOST_SOCK_INVALID (-1)
#endif

#include "viewkiln/interaction/vk_state.h"
#include "vk_host_native.h"
#include "viewkiln/transport/vk_hmr.h"
#include "viewkiln/backend/vk_backend_platform.h"

static void vk_host_render_and_shoot(vk_platform_t *plat, vk_component_policy_t *policy, const char *shot_path)
{
    if(plat == NULL || policy == NULL || policy->gui == NULL || policy->gui->h == NULL) return;
    vk_gui_ctx_t *ctx = policy->gui;
    vk_draw_target_t target = vk_platform_target(plat);
    vk_draw_fill(&target, 0, 0, (int32_t)ctx->h->screen_w, (int32_t)ctx->h->screen_h, 0x000000FFu, 255);
    vk_component_policy_render_to(policy, &target);
    vk_platform_present(plat);

    if(shot_path != NULL) {
        int32_t w = 0, h = 0;
        const uint16_t *fb = vk_platform_fb(plat, &w, &h);
        if(vk_host_native_save_bmp(shot_path, fb, w, h) == 0) printf("  截图: %s\n", shot_path);
    }
}

int vk_host_native_listen_hmr(vk_platform_t *plat, vk_component_policy_t *policy,
                              int port, const char *shot_path)
{
    vk_gui_ctx_t *ctx = policy ? policy->gui : NULL;
    if(plat == NULL || ctx == NULL) return -1;
#ifdef _WIN32
    WSADATA wsa;
    if(WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "WSAStartup 失败\n");
        return -1;
    }
#endif

    sock_t srv = socket(AF_INET, SOCK_STREAM, 0);
    if(srv == VK_HOST_SOCK_INVALID) { fprintf(stderr, "socket 失败\n"); return -2; }

    {
        int opt = 1;
        setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons((unsigned short)port);

    if(bind(srv, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        fprintf(stderr, "bind 失败（端口被占用？）\n");
        return -3;
    }
    if(listen(srv, 4) != 0) { fprintf(stderr, "listen 失败\n"); return -4; }

    const uint32_t cap = 1024u * 1024u;
    uint8_t *bufs[2] = { malloc(cap), malloc(cap) };
    int cur = 0;
    if(!bufs[0] || !bufs[1]) return -5;

    vk_hmr_t hmr;
    vk_hmr_reset(&hmr, bufs[cur], cap);

    printf("HMR 设备模拟器: tcp://127.0.0.1:%d\n", port);
    printf("等待推送…（Ctrl+C 退出）\n");
    fflush(stdout);

    for(;;) {
        sock_t c = accept(srv, NULL, NULL);
        if(c == VK_HOST_SOCK_INVALID) break;

        vk_hmr_reset(&hmr, bufs[cur], cap);

        uint8_t chunk[4096];
        int got;
        while((got = (int)recv(c, (char *)chunk, sizeof(chunk), 0)) > 0) {
            int r = vk_hmr_feed(&hmr, chunk, (uint32_t)got);

            if(r == 1) {
                vk_gui_err_t e = vk_gui_session_reload(ctx, bufs[cur], hmr.total);
                uint32_t status = (e == VK_GUI_OK) ? 0u : (uint32_t)e;
                send(c, (const char *)&status, 4, 0);

                if(e == VK_GUI_OK) {
                    printf("  ✓ 收到 %u 字节 → vk_gui_session_reload 成功\n", hmr.total);
                    vk_host_render_and_shoot(plat, policy, shot_path);
                    cur ^= 1;
                }
                else {
                    printf("  ✗ vk_gui_session_reload 失败 %d（保留旧界面）\n", (int)e);
                }
                fflush(stdout);
                vk_hmr_reset(&hmr, bufs[cur], cap);
            }
            else if(r < 0) {
                uint32_t status = 0x80000000u | (uint32_t)vk_hmr_last_status(&hmr);
                send(c, (const char *)&status, 4, 0);
                printf("  ✗ 帧校验失败（magic/协议/CRC）\n");
                fflush(stdout);
                vk_hmr_reset(&hmr, bufs[cur], cap);
            }
        }

#ifdef _WIN32
        closesocket(c);
#else
        close(c);
#endif
    }

    free(bufs[0]);
    free(bufs[1]);
#ifdef _WIN32
    WSACleanup();
#endif
    return 0;
}
