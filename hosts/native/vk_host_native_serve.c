#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif

#include "viewkiln/interaction/vk_pointer.h"
#include "viewkiln/interaction/vk_state.h"
#include "vk_host_native.h"
#include "viewkiln/backend/vk_backend_platform.h"

int vk_host_native_serve(vk_platform_t *plat, const uint8_t *blob, uint32_t size, bool touch,
                  void (*apply_data)(vk_component_policy_t *), vk_gui_route_fn route)
{
    vk_gui_ctx_t ctx = {0};
    vk_host_native_storage_t store;
    if(plat == NULL) return 2;
    vk_draw_target_t target = vk_platform_target(plat);

#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
#endif

    for(;;) {
        char *line = vk_host_native_read_line(stdin);
        if(line == NULL) break;

        size_t n = strlen(line);
        while(n > 0 && line[n - 1] == '\r') line[--n] = 0;
        if(strcmp(line, "__quit__") == 0) { free(line); break; }

        vk_gui_err_t e = vk_host_native_policy_init(&ctx, &store, blob, size);
        if(e != VK_GUI_OK) { free(line); return 2; }

        if(touch) vk_component_policy_pointer_set_mode(&store.policy, VK_COMPONENT_INPUT_TOUCH);
        if(apply_data) apply_data(&store.policy);
        if(n > 0) vk_host_native_replay_events(&store.policy, line, route);

        vk_draw_fill(&target, 0, 0, (int32_t)ctx.h->screen_w, (int32_t)ctx.h->screen_h,
                     0x000000FFu, 255);
        vk_component_policy_render_to(&store.policy, &target);
        vk_platform_present(plat);
        vk_host_native_policy_deinit(&store);

        int32_t w = 0, h = 0;
        const uint16_t *fb = vk_platform_fb(plat, &w, &h);
        uint32_t len = 0;
        uint8_t *bmp = vk_host_native_bmp_encode(fb, w, h, &len);
        if(bmp == NULL) { free(line); return 4; }

        fwrite(&len, 4, 1, stdout);
        fwrite(bmp, 1, len, stdout);
        fflush(stdout);
        free(bmp);
        free(line);
    }
    return 0;
}
