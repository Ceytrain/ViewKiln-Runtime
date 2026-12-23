/* Native build only. The board provides the same declarations as its Host. */
#include "viewkiln/workspace/vk_host.h"
#include <stdio.h>
#include <stdlib.h>

extern vk_host_config_t vk_device_description(void);

int main(int argc, char **argv)
{
    if(argc != 2) return 1;
    const vk_host_config_t cfg = vk_device_description();
    if(cfg.info.width <= 0 || cfg.info.width > UINT16_MAX ||
       cfg.info.height <= 0 || cfg.info.height > UINT16_MAX ||
       !vk_device_validate(cfg.catalog, cfg.caps, cfg.cap_count)) {
        fputs("Invalid display or device catalog\n", stderr);
        return 1;
    }

    /* Offline exports are not limited by the live Host's reply buffer. */
    for(size_t cap = 2048; cap <= SIZE_MAX / 2; cap *= 2) {
        char *buf = malloc(cap);
        if(!buf) break;
        size_t n = vk_host_format_snapshot(buf, cap, &cfg);
        if(n) {
            FILE *file = fopen(argv[1], "wb");
            int ok = file && fwrite(buf, 1, n, file) == n;
            if(file && fclose(file)) ok = 0;
            free(buf);
            if(!ok) perror(argv[1]);
            return ok ? 0 : 1;
        }
        free(buf);
    }
    fputs("Cannot allocate device description\n", stderr);
    return 1;
}
