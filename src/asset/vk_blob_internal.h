#ifndef VK_GUI_FORMAT_INTERNAL_H
#define VK_GUI_FORMAT_INTERNAL_H

#include "viewkiln/core/vk_core.h"

vk_gui_err_t vk_gui_blob_validate(const uint8_t *blob, uint32_t size);
void vk_gui_blob_mount(vk_gui_ctx_t *ctx, const uint8_t *blob);

#endif
