#pragma once
// Vulkan includes for files that need raw handles.
#include <volk.h>

#include <vk_mem_alloc.h>

#include "core/assert.h"
#include "core/pixel_format.h"

namespace exo::gpu {
[[nodiscard]] const char* resultName(VkResult r);
[[nodiscard]] VkFormat toVk(Format f);
} // namespace exo::gpu

#define VK_CHECK(expr)                                                                                                 \
    do {                                                                                                               \
        const VkResult vkResult_ = (expr);                                                                             \
        EXO_ASSERT(vkResult_ == VK_SUCCESS, "{} -> {}", #expr, ::exo::gpu::resultName(vkResult_));                     \
    } while (0)
