# Hosts and board integration

The [C99 runtime](../README.md) owns application execution. The Host owns the display, input, clock, storage and device permissions. Start with a local package and a framebuffer before adding transport.

| Integration | Entry |
| --- | --- |
| Minimal offline application | [vk_port.h](../hosts/vk_port.h) · [memory plan](../hosts/vk_memory_plan.h) · [memory supply](../hosts/vk_memory_supply.h) |
| Data and commands | [vk_data_port.h](../hosts/vk_data_port.h) · device contract (`ViewKiln/docs/DEVICE-DATA.md`) |
| Display dispatch | [drawing](../hosts/vk_draw_dispatch.h) · [SIMD](../hosts/vk_draw_simd.h) · [row transfers](../hosts/vk_graphics_schedule.h) · [two-page scanout](../hosts/vk_pages.h) · port guide (`ViewKiln/docs/guides/host-convergence.md`) |
| ESP-IDF | [Components](../ports/esp32/components) · system monitor (`ViewKiln/ports/esp32/examples/system_monitor/README.md`) |
| NuttX | Integration (`ViewKiln/ports/nuttx/README.md`) · application (`ViewKiln/ports/nuttx/vk_runtime`) |
| Development Hosts | [Native](../hosts/native) · [browser](../hosts/wasm) · [Rust wrapper](../hosts/rust/viewkiln-rt/README.md) |
| Optional JSON service | [vk_json.h](../hosts/vk_json.h) · field planning and Wuffs (`ViewKiln/docs/architecture/json-stream.md`) |

接入与移植 (`ViewKiln/docs/guides/host-convergence.md`) · [Offline replay](../hosts/vk_host_replay.h)

## Optional synchronous rectangle rendering

Use this path for a small RGB565 tile pool and a sink that consumes a rectangle
before returning. Keep page flipping and asynchronous targets on their existing
schedulers. The default build omits frame planning.

1. Build the Runtime and all callers with `VK_ENABLE_FRAME_PLAN=1`. Include
   [vk_frame.h](../hosts/vk_frame.h). Open the port normally and keep its pixel pool.
2. Zero-initialize `vk_host_frame_t`. Set `submit` and `user`. The callback
   receives tightly packed pixels. Do not retain the pointer or change the scene.
3. Optionally lend `plan.coverage` one uint16_t per static node and
   `plan.layers` an array of vk_frame_layer_t. Set coverage_count and capacity
   in elements. Use separate aligned buffers outside all port storage.
   Short coverage disables culling. Missing layer entries are recomputed.
4. For slow mapped storage, optionally call `vk_gui_index_subtrees` once after
   mount with one byte per static node. Keep it alive until detach or reload.
   Large spans still use the original table.
5. After a dirty step call `vk_host_frame_present` once. It owns the layer pool.
   Failed submissions request a full retry. Handle failure before advancing.
   Budget for the deepest nested render on the actual target.

This path reuses validated subtree spans and resolved geometry for the current
draw. It never persists geometry across input or animation steps. It cannot
provide atomic display updates on a scanning panel without hardware support.

## Desktop

The desktop Host loads packages, accepts windowed or headless input, captures frames and supports development reloads.

[vk_host_hmr_listener.c](../hosts/native/vk_host_hmr_listener.c) · [vk_host_native.c](../hosts/native/vk_host_native.c) · [vk_host_native.h](../hosts/native/vk_host_native.h) · [vk_host_native_serve.c](../hosts/native/vk_host_native_serve.c)

## Rust

The Rust bindings expose the Runtime through `viewkiln-rt`.

[viewkiln-rt](../hosts/rust/viewkiln-rt/README.md)

## WebAssembly

The preview Host handles input and framebuffer handoff. Browser compilation uses a separate module.

[vk_host_wasm.c](../hosts/wasm/vk_host_wasm.c) · [vk_host_wasm.h](../hosts/wasm/vk_host_wasm.h)
