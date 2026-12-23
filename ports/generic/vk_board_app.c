/* Fixed offline Host. Keep panel, clock and input code in the caller. */
#include "vk_board_app.h"
#define VK_UI_BUNDLE_IMPLEMENTATION
#include <ui_bundle.h>
#include "hosts/vk_port.h"

#if !defined(UI_WORKSPACE_CRC) || UI_PACKAGE_BYTES != VK_UI_BUNDLE_SIZE || UI_WORKSPACE_CRC != VK_UI_BUNDLE_CRC
#error "Regenerate ui_bundle.h with vk build --format c"
#endif
#if defined(UI_HOST_BACKDROP) && UI_HOST_BACKDROP
#if !UI_BACKDROP_SCRATCH_PIXELS || UI_BACKDROP_SCRATCH_PIXELS > SIZE_MAX / 2 || UI_BACKDROP_FRAME_PIXELS != UI_WIDTH * 1ULL * UI_HEIGHT
#error "Regenerate a valid backdrop plan with vk build --format c"
#endif
#ifndef VK_BOARD_TILE_ROWS
#define VK_BOARD_TILE_ROWS UI_HEIGHT
#elif VK_BOARD_TILE_ROWS != UI_HEIGHT
#error "The fixed backdrop Port needs a complete readable page"
#endif
#ifndef VK_BOARD_LAYER_PIXELS
#define VK_BOARD_LAYER_PIXELS UI_BACKDROP_LAYER_PIXELS
#endif
#endif
#if UI_HOST_EXTERNAL_ASSETS
#error "This Host requires inline assets. Disable externalAssets or provide a resource Host"
#endif
#if UI_HOST_DEVICE || (defined(UI_ASYNC_SLOTS) && UI_ASYNC_SLOTS)
#error "Use ui_bundle.h with a Host providing the requested device or async services"
#endif
#if UI_HOST_BEHAVIOR && !VK_ENABLE_VM
#error "Enable VK_ENABLE_VM for this application"
#endif
#if UI_HOST_SERIES && !VK_ENABLE_SERIES
#error "Enable VK_ENABLE_SERIES for this application"
#endif

/* Reuse compiler budgets. For a different ABI supply a verified byte count. */
#if UINTPTR_MAX == UINT64_MAX
#define VK_BOARD_PLAN_BYTES UI_WORKSPACE_WIN64_BYTES
#elif defined(__XTENSA__)
#define VK_BOARD_PLAN_BYTES UI_WORKSPACE_XTENSA32_BYTES
#elif defined(__arm__) || defined(__thumb__) || defined(_M_ARM)
#define VK_BOARD_PLAN_BYTES UI_WORKSPACE_ARM_M7_BYTES
#elif UINTPTR_MAX == UINT32_MAX
#define VK_BOARD_PLAN_BYTES (UI_WORKSPACE_ARM_M7_BYTES > UI_WORKSPACE_XTENSA32_BYTES ? UI_WORKSPACE_ARM_M7_BYTES : UI_WORKSPACE_XTENSA32_BYTES)
#elif !defined(VK_BOARD_ARENA_BYTES)
#error "Set VK_BOARD_ARENA_BYTES from vk_app_measure_ram on this ABI"
#endif
#ifndef VK_BOARD_ARENA_BYTES
#define VK_BOARD_ARENA_BYTES VK_BOARD_PLAN_BYTES
#endif
#if !VK_BOARD_ARENA_BYTES || (defined(VK_BOARD_PLAN_BYTES) && VK_BOARD_ARENA_BYTES < VK_BOARD_PLAN_BYTES)
#error "VK_BOARD_ARENA_BYTES is below the generated workspace budget in ui_bundle.h"
#endif
#ifndef VK_BOARD_TILE_ROWS
#define VK_BOARD_TILE_ROWS 1
#endif
#if VK_BOARD_TILE_ROWS < 1 || VK_BOARD_TILE_ROWS > UI_HEIGHT || VK_BOARD_TILE_ROWS > SIZE_MAX / 2 / UI_WIDTH
#error "VK_BOARD_TILE_ROWS must fit the display and address space"
#endif

/* Rounded clips can stream one row. Dynamic groups may require a larger
 * board budget. Share one surface across sequential paint operations. */
#ifndef VK_BOARD_LAYER_PIXELS
#ifdef UI_CLIP_ROW_PIXELS
#define VK_BOARD_LAYER_PIXELS UI_CLIP_ROW_PIXELS
#else
#define VK_BOARD_LAYER_PIXELS 0
#endif
#endif
#if VK_BOARD_LAYER_PIXELS > SIZE_MAX / 3 || (defined(UI_CLIP_ROW_PIXELS) && VK_BOARD_LAYER_PIXELS < UI_CLIP_ROW_PIXELS)
#error "VK_BOARD_LAYER_PIXELS must cover the exported clip row and fit the target"
#endif
#if VK_BOARD_LAYER_PIXELS
static uint16_t layer_rgb[VK_BOARD_LAYER_PIXELS];
static uint8_t layer_alpha[VK_BOARD_LAYER_PIXELS];
static vk_backend_layer_surface_t surface = {
    .pixels = layer_rgb, .alpha = layer_alpha, .pixel_capacity = VK_BOARD_LAYER_PIXELS
};
#endif

static vk_port_t ui;
VK_UI_ALIGN8 static uint8_t arena[VK_BOARD_ARENA_BYTES];
static uint16_t tile[(size_t)UI_WIDTH * VK_BOARD_TILE_ROWS];
#if defined(UI_HOST_BACKDROP) && UI_HOST_BACKDROP
static uint16_t scratch[UI_BACKDROP_SCRATCH_PIXELS];
static vk_backend_blur_surface_t backdrop = {
    .pixels = tile, .scratch = scratch, .width = UI_WIDTH, .height = UI_HEIGHT,
    .stride = UI_WIDTH, .scratch_pixels = UI_BACKDROP_SCRATCH_PIXELS
};
#endif
#if VK_BOARD_LAYER_PIXELS || (defined(UI_HOST_BACKDROP) && UI_HOST_BACKDROP)
static const vk_backend_effects_t effects = {
#if VK_BOARD_LAYER_PIXELS
    .layer_surface = &surface,
#endif
#if defined(UI_HOST_BACKDROP) && UI_HOST_BACKDROP
    .backdrop_surface = &backdrop,
#endif
};
#endif

static vk_host_submit_t flush(void *user, const uint8_t *pixels, size_t y, size_t rows)
{
    (void)user;
    return vk_board_present((const uint16_t *)pixels, UI_WIDTH, (uint16_t)y, (uint16_t)rows)
        ? VK_HOST_DONE : VK_HOST_FAILED;
}

#if UI_SIGNAL_COUNT
static void signal_out(void *user, uint32_t id, int32_t value)
{
    (void)user;
    vk_board_signal(id, value);
}
static const vk_app_callbacks_t callbacks = {.on_signal = signal_out};
#endif

static const vk_port_config_t config = {
    .package = vk_ui_bundle, .bytes = VK_UI_BUNDLE_SIZE,
    .width = UI_WIDTH, .height = UI_HEIGHT,
    .arena = {arena, sizeof(arena)}, .pixels = {(uint8_t *)tile, sizeof(tile)},
    .present = flush,
#if UI_SIGNAL_COUNT
    .callbacks = &callbacks,
#endif
};

bool vk_board_ui_init(void)
{
    if(!vk_port_prepare(&ui, &config)) return false;
#if VK_BOARD_LAYER_PIXELS || (defined(UI_HOST_BACKDROP) && UI_HOST_BACKDROP)
    vk_app_set_effects(&ui.app, &effects);
#endif
    if(vk_port_present_and_activate(&ui)) return true;
    vk_port_close(&ui);
    return false;
}

void vk_board_ui_touch(bool pressed, int32_t x, int32_t y, uint32_t now_ms)
{
    if(ui.config) vk_app_touch(&ui.app, pressed, x, y, now_ms);
}

bool vk_board_ui_tick(uint32_t now_ms)
{
    return vk_port_step(&ui, now_ms);
}

void vk_board_ui_close(void)
{
    vk_port_close(&ui);
}
