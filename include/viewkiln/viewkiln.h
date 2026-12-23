/* ViewKiln portable MCU umbrella header (zero third-party dependencies). */
#ifndef VK_VIEWKILN_H
#define VK_VIEWKILN_H

#include "viewkiln/backend/vk_backend.h"
#include "viewkiln/backend/vk_backend_draw.h"
#include "viewkiln/backend/vk_backend_effects.h"
#include "viewkiln/backend/vk_backend_events.h"
#include "viewkiln/backend/vk_backend_fb_target.h"

#include "viewkiln/asset/vk_blob.h"
#include "viewkiln/asset/vk_blob_source.h"
#include "viewkiln/asset/vk_wire.h"
#include "viewkiln/asset/vk_policy_blob.h"
#include "viewkiln/asset/vk_bundle.h"
#include "viewkiln/asset/vk_controls_blob.h"

#include "viewkiln/core/vk_core.h"
#include "viewkiln/core/vk_event_dispatch.h"
#include "viewkiln/core/vk_hooks.h"

#include "viewkiln/render/vk_property.h"
#include "viewkiln/render/vk_visual.h"
#include "viewkiln/render/vk_paint.h"

#include "viewkiln/motion/vk_animation.h"
#include "viewkiln/motion/vk_animator.h"
#include "viewkiln/motion/vk_motion.h"

#include "viewkiln/interaction/vk_state.h"
#include "viewkiln/interaction/vk_pointer.h"
#include "viewkiln/interaction/vk_range.h"
#include "viewkiln/interaction/vk_text_edit.h"
#include "viewkiln/interaction/vk_chart.h"
#include "viewkiln/interaction/vk_effects.h"

#include "viewkiln/vm/vk_behavior_abi.h"
#include "viewkiln/vm/vk_behavior.h"

#include "viewkiln/transport/vk_hmr.h"

#include "viewkiln/workspace/vk_workspace.h"
#include "viewkiln/workspace/vk_app.h"
#include "viewkiln/workspace/vk_device.h"
#include "viewkiln/workspace/vk_collection.h"
#include "viewkiln/workspace/vk_host.h"

#endif
