/* Fixed offline UI. Implement vk_board_present in your own driver file.
 * Call UI functions serially from the main loop or UI task, never an ISR. */
#ifndef VK_BOARD_APP_H
#define VK_BOARD_APP_H
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Packed native RGB565. Consume or copy the entire band before returning. */
bool vk_board_present(const uint16_t *pixels, uint16_t width, uint16_t y, uint16_t rows);
/* Required only for an application with UI_SIGNAL_COUNT > 0. */
void vk_board_signal(uint32_t id, int32_t value);

bool vk_board_ui_init(void); /* Includes first display. Safe to retry on failure. */
void vk_board_ui_touch(bool pressed, int32_t x, int32_t y, uint32_t now_ms);
bool vk_board_ui_tick(uint32_t now_ms);
void vk_board_ui_close(void);

#ifdef __cplusplus
}
#endif
#endif
