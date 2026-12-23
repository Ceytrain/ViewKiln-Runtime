#ifndef VK_FRAME_WAIT_H
#define VK_FRAME_WAIT_H

#include "viewkiln/workspace/vk_app.h"

/* The timer and poll deadlines both start at the step, not at the end
 * of painting. Unsigned elapsed time also works across the ms wrap.
 * Zero requests one fresh step, never a loop over missed frames. */
static inline uint32_t vk_host_wait_ms(const vk_app_t *app, uint32_t step_ms,
                                      uint32_t now_ms, uint32_t poll_ms)
{
    uint32_t elapsed = now_ms - step_ms;
    uint32_t due;
    if (elapsed >= poll_ms) return 0;
    if (vk_app_timer_wait(app, &due) && due < poll_ms) poll_ms = due;
    return elapsed < poll_ms ? poll_ms - elapsed : 0;
}

#endif
