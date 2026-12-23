# ViewKiln Runtime SDK

ViewKiln reproduces Web visuals, layout, animation and interaction on your display. The Runtime executes compiled UI operations. Keep product logic, hardware permissions and persistent state in firmware.

Register the services your UI needs through the [device API](include/viewkiln/workspace/vk_device.h). For a timer, expose the remaining time and authorized commands. The UI computes the dial position and responds to gestures. Storage, networking and audio require providers in the target firmware. [Export the same declarations](#share-a-device-description-with-ui-developers) so UI developers can check their builds offline. Always check requests and report results on the device.

Choose one integration path.

| Firmware | Start here |
| --- | --- |
| Existing C99 or C++ project with a display driver | [Generic Port](ports/generic/vk_board_app.h) and one `ui_bundle.h` |
| ESP-IDF | [Engine component](ports/esp32/components/viewkiln/CMakeLists.txt) plus the optional Host in ViewKiln Ports |
| NuttX | ViewKiln Ports application with framebuffer or LCD access |
| Custom Host, data bindings, DMA or replaceable applications | [vk_port](hosts/vk_port.h), [device API](include/viewkiln/workspace/vk_device.h) and [application lifecycle](include/viewkiln/workspace/vk_app.h) |
| Customer-managed UI upgrades | [Trial boot](#trial-boot-with-your-own-updater) with the development receiver disabled |

## Build the engine

Use CMake 3.19+ and a C99 compiler. An application is optional. From this directory, build the libraries or stage the firmware SDK in a new folder.

```sh
cmake -S . -B build
cmake --build build
cmake -DOUTPUT=build/sdk -P tools/package-runtime.cmake
```

ViewKiln Ports supplies copyable firmware projects and a 160 × 160 test UI. For your own interface request one `ui_bundle.h` from the UI author (`vk build --project panel --format c -o ui`).

## Use your own board

Keep `ui_bundle.h`, the LCD driver and the application loop in your firmware project. Leave SDK files unchanged.

**Keil or another IDE** — Compile the C files under `modules` and `backends.software` in [sources.json](sources.json) and [vk_board_app.c](ports/generic/vk_board_app.c) as C99. Paths start at the SDK directory. Add the SDK root, its `include`, its `ports/generic` and the folder containing your header to the include search path. Use your board's startup, linker settings and driver. Omit the example's main function.

**CMake** — For an existing target called `firmware`, with the SDK in `runtime/` and your header in `ui/`, use

```cmake
set(ui "${CMAKE_CURRENT_SOURCE_DIR}/ui")
set(VK_FIXED_IDS "${ui}/ui_bundle.h")
add_subdirectory(runtime)
target_link_libraries(firmware PRIVATE viewkiln_generic)
```

**Driver** — Include `vk_board_app.h` from C or C++. Implement `vk_board_present` to synchronously consume full rows of packed native RGB565. Finish DMA or copy the rows before returning true. Use one UI task and one monotonic millisecond clock.

1. Call `vk_board_ui_init()` after hardware setup. It presents the first frame. On failure, fix the transfer and retry.
2. Forward press, movement and release in UI coordinates to `vk_board_ui_touch(down, x, y, ms)`. Call `vk_board_ui_tick(ms)` regularly. A failed transfer keeps damage for retry.
3. Implement `vk_board_signal` if the application emits signals. Include `ui_bundle.h` to use its symbolic IDs. Call `vk_board_ui_close()` before restarting.
4. Replace just `ui_bundle.h` and rebuild to change a fixed UI. Force a clean rebuild if the copy preserves older file timestamps. Remove any old generated Host from the build after moving driver edits into your project.

### Check the visual budget

The generic Port streams one RGB565 row by default. When the exported header declares `UI_CLIP_ROW_PIXELS`, it also reserves one reusable RGB565 plus alpha surface for that many pixels (three bytes per pixel). Headers without this field default to zero. Regenerate older headers. For wider tiles, transformed groups or nested clips set `VK_BOARD_LAYER_PIXELS` on the target compiling `vk_board_app.c` and verify peak usage. A clip row alone cannot bound arbitrary dynamic groups. Adjust `VK_BOARD_TILE_ROWS` only with a matching memory budget.

With `UI_HOST_BACKDROP=1`, the fixed RGB565 Port paints into one complete readable page. It reuses one blur scratch area across siblings and seeds isolated layers before applying the group's rounded clip and opacity. The generated pixel counts account for the page, scratch and a shared layer. Budget two bytes per frame or scratch pixel and three per layer pixel, in addition to the arena and task stack. An explicitly smaller row buffer fails at build time.

The software path accepts blur radii up to 64 px. Transformed backdrop sources, nested filters inside an isolated group without a readable parent, and insufficient layer storage can fail at draw time. Check the result of both initialization and each tick. A failed draw is withheld from the generic display callback. For limited RAM, start with the small UI shipped in Ports.

## Share a device description with UI developers

For a display-only application you can skip this step. For device data, keep the
module tables and display settings in your board project. Pass that catalog to
your Host. To export without a connected board, provide one native C entry point
using the same declarations. For example, if your `board.h` defines `catalog`,
`LCD_WIDTH` and `LCD_HEIGHT`, use the following in `device.c`.

```c
#include "viewkiln/workspace/vk_host.h"
#include "board.h"

vk_host_config_t vk_device_description(void)
{
    return (vk_host_config_t){
        .info = {.width = LCD_WIDTH, .height = LCD_HEIGHT, .color_format = "rgb565"},
        .catalog = catalog
    };
}
```

From the SDK root, build the [exporter](hosts/describe/CMakeLists.txt) on the PC
with a native C compiler. Only build trusted sources. This step runs your C code.

```sh
cmake -S hosts/describe -B build/describe -DVK_DEVICE_SOURCE=/absolute/path/to/device.c
cmake --build build/describe --config Release
```

Give UI developers `build/describe/vk.device.json` for `vk build --target <file>`.
Regenerate after changing the board configuration. No exporter, filesystem or
development channel is required on the device. Alternatively, on a connected
development board, use `vk device info --port <port> --out <project>`.

- Use absolute paths separated by semicolons for additional sources in
  `VK_DEVICE_SOURCE` or include directories in `VK_DEVICE_INCLUDE`. Quote each
  complete CMake argument. Use the same generated configuration as the firmware.
- Only the native exporter target defines `VK_DEVICE_DESCRIBE=1`. If a driver
  requires the MCU SDK, substitute a typed stub there. No callback is invoked
  during formatting. Keep actual access checks in firmware.
- Set `info.max_bundle_bytes` for a known receive limit. Zero means unspecified.
  Set `info.fixed_arena_abi` together with `info.arena_bytes` only for a fixed
  workspace ceiling. Leave the ABI unset for heap availability or a minimum.
  Zero-initialize the configuration and rebuild Host consumers after updating.
- A zero-initialized catalog leaves data sources unknown. A valid module array
  with count zero declares an empty catalog. The live reply must fit the Host
  buffer (1536 bytes in the supplied Hosts). Test the live reply separately.

## Keep the product link in your firmware

For a fixed application use the generic Port. For a data-driven application
link `viewkiln` with `-DVK_ENABLE_TRANSPORT=OFF` and use [vk_port](hosts/vk_port.h).
Your existing receiver owns the connection, framing, timeouts and replies.
Keep normal traffic in that receiver, even when a payload contains `VK_INFO` or
`HMR1`. Never route a shared byte stream to a development receiver.

1. Use one zero-initialized [data port](hosts/vk_data_port.h) with your binding
   storage and sampling period. The signal and update callbacks share it.

   ```c
   static const vk_app_callbacks_t callbacks = {.on_signal = vk_data_signal};
   cfg.callbacks = &callbacks;
   cfg.update = vk_data_update;
   cfg.app_user = &data;
   ```

2. Check `vk_port_open(&port, &cfg)` and then `vk_data_open(&data, &port.app, catalog)`.
   On binding failure close the Port before accepting input. Drive
   `vk_port_step(&port, now_ms)` on the UI thread and check both its result
   and `data.ok`. Route sensor values to property readers. A worker can use the
   existing inbox for events. A single owner needs no extra task.
3. Enforce permissions and argument ranges in the firmware handler. For a
   deferred operation, check the current permission and the pending request
   again before applying the change. [vk_setting.h](hosts/vk_setting.h)
   tracks acknowledgements. Return the confirmed value and status via the
   property readers. Invalidate outstanding work before closing its owner.
4. Close data before closing the Port. Keep the product link alive. If you allow
   updates, only your authorized updater may hand a validated image to the Host.
   A transport switch, a matching name or an acknowledgement cannot authorize it.

## Trial boot with your own updater

For a UI shipped with the firmware, keep the generic Port and update both
together. For independent VKP updates, build `viewkiln` **without**
`VK_FIXED_IDS`, set `VK_ENABLE_TRANSPORT=OFF` and keep the services your
applications need. Your updater selects and authenticates the image and its
resources, records a trial attempt before running it, and retains a trusted
recovery image. Keep the selected bytes readable and unchanged until close.

Choose one way to supply memory.

- **Direct buffers**. Set `cfg.arena` and `cfg.pixels` to the actual usable
  capacities. Align the VKP to 4 bytes, arena to 8 and RGB565 pixels to 2.
  A mapped package can run in place. A single arena can serve successive
  boots. For preflight, compare the nonzero result of
  `vk_app_measure_ram_ex(cfg.package, cfg.bytes, cfg.workspace)` with the arena.
- **Compiled pools**. Reserve the firmware budget once with
  `graphics.memory.arenaBytes`. The fixed `vk_host_supply_bind` checks the
  original package length and CRC. For an authorized replacement use
  [vk_host_supply_bind_capacity](hosts/vk_memory_supply.h) with the original
  layout, sources, new package, byte count and `cfg.workspace`. This requires
  a planned arena, measures the new package and keeps all slot limits. A
  planned bundle must start at its reserved address and fit its slot.
  Otherwise the updater bounds the external storage. Set `cfg.arena`,
  `cfg.pixels` and `cfg.second` from the binding's `arena`, `tile` and
  `second`. Release owned pools after closing the Port or on startup failure.

On the UI thread, start with an idle, zero-initialized Port. The example uses
the data callbacks above. Omit data calls for an application without bindings.

```c
if (!vk_port_prepare(&port, &cfg)) return false;
if (!vk_data_open(&data, &port.app, catalog)) goto failed;
/* Check required bindings here. Keep product writes gated during the trial. */
if (!vk_port_present_and_activate(&port)) goto failed;
vk_data_activate(&data);
return true;  /* Live. The product has not confirmed the update yet. */

failed:
vk_app_retire(&port.app);
vk_data_close(&data);
vk_port_close(&port);
return false;
```

Preparation leaves application actions disabled. The second Port call renders
and waits for the first transfer to finish before activation. A successful
transfer can still be followed by an activation failure. On any failure,
unwind the trial and restart the recovery image, including its display.

Drive `vk_port_step` and check required services and business health before
confirming the **same trial** in your updater. A successful bind can have zero
matches. A successful sample can report `VK_DEVICE_UNAVAILABLE`. Decide which
readings and commands matter for your product. Handle a failed confirmation
like a failed trial. Keep permissions enforced in the firmware throughout.

## Memory and optional services

The generic Port owns one instance, an 8-byte aligned read-only application, an aligned arena sized by the compiler and one RGB565 row by default. Set `VK_BOARD_TILE_ROWS` to batch transfers at a cost of `2 × UI_WIDTH` bytes per row. Budget the Host, driver and stack separately. Check `vk_app_measure_ram` for your ABI and verify the final map and startup. Override `VK_BOARD_ARENA_BYTES` when more space is needed.

The Port defines `VK_UI_BUNDLE_IMPLEMENTATION` in one source file. For a custom Host, define it once yourself before including `ui_bundle.h`. Other files can include the header for declarations and macros. With a compiled pool layout, define `VK_UI_BUNDLE_MEMORY_PLAN` in its owning source to access [vk_memory_plan](hosts/vk_memory_plan.h). The generic Port uses its own row buffer and arena.

For live device data, use the [data adapter](hosts/vk_data_port.h) with your catalog and storage. For deferred transfers provide a wait callback and valid buffers to `vk_port`. External assets require a resource provider and the matching VKP and VKR files. Async applications require the corresponding service. For development updates, use a general Host and size its memory for candidate applications. Link `viewkiln` without `VK_FIXED_IDS` for this path. The fixed option disables development transport and selects modules for one application.

The SDK [build switches](CMakeLists.txt) also support a desktop simulator and optional backends. Third-party platform SDKs, BSPs and optional service dependencies are supplied separately. Files marked Apache-2.0 carry their own license.
