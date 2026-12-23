# Workspace and application lifecycle

vk_workspace.c 规划工作区，vk_app.c 管理挂载和输入，vk_device.c 校验模块并采样，vk_binding.c 负责挂载绑定、事件投递和旧显示兼容，vk_host.c 处理宿主会话和设备清单。

[vk_app.c](../src/workspace/vk_app.c) · [vk_device.c](../src/workspace/vk_device.c) · [vk_binding.c](../src/workspace/vk_binding.c) · [绑定名称](../src/workspace/vk_binding_internal.h) · [vk_host.c](../src/workspace/vk_host.c) · [vk_workspace.c](../src/workspace/vk_workspace.c)

工作区容量与接入 (`ViewKiln/docs/architecture/workspace.md`)
