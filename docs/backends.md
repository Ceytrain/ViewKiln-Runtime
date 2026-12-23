# Drawing and platform backends

The renderer emits work. The Host supplies buffers, schedules transfers and owns presentation. Select only the implementations your target needs.

| Directory | Role |
| --- | --- |
| [software](../backends/software) | Reference rasterization and effects |
| [arm2d](../backends/arm2d) · [esp32s3_pie](../backends/esp32s3_pie) | Optimized operations for supported targets |
| [memory](../backends/memory) | Framebuffer for offline comparison |
| [sdl](../backends/sdl) | Desktop window, input and presentation |
| [wasm](../backends/wasm) | Browser framebuffer conversion |

[Backend interfaces](../include/viewkiln/backend) · [Host integration](hosts.md)
