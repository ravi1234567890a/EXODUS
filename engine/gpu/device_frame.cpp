// Frame pacing, presentation, timing and command helpers.
#include "gpu/device.h"
#include "platform/window.h"

#include <algorithm>

namespace exo::gpu {

// ---------------------------------------------------------------- command list

void CommandList::bind(PipelineHandle h) {
    const Pipeline& p = m_device->get(h);
    vkCmdBindPipeline(m_cmd, p.bindPoint, p.pipeline);
}
void CommandList::pushBytes(const void* data, u32 size) {
    vkCmdPushConstants(m_cmd, m_device->raw().pipelineLayout, VK_SHADER_STAGE_ALL, 0, size, data);
}
void CommandList::bindIndexBuffer(BufferHandle h) {
    vkCmdBindIndexBuffer(m_cmd, m_device->get(h).buffer, 0, VK_INDEX_TYPE_UINT32);
}
void CommandList::drawIndexedIndirectCount(BufferHandle commands, BufferHandle count, u32 maxDraws, u64 commandOffset,
                                           u64 countOffset) {
    vkCmdDrawIndexedIndirectCount(m_cmd, m_device->get(commands).buffer, commandOffset, m_device->get(count).buffer,
                                  countOffset, maxDraws, sizeof(VkDrawIndexedIndirectCommand));
}
void CommandList::setViewport(ivec2 origin, uvec2 size) {
    const VkViewport viewport{static_cast<f32>(origin.x), static_cast<f32>(origin.y) + static_cast<f32>(size.y),
                              static_cast<f32>(size.x), -static_cast<f32>(size.y), 0.0f, 1.0f};
    const VkRect2D scissor{{origin.x, origin.y}, {size.x, size.y}};
    vkCmdSetViewport(m_cmd, 0, 1, &viewport);
    vkCmdSetScissor(m_cmd, 0, 1, &scissor);
}
void CommandList::fill(BufferHandle h, u32 value, u64 offset, u64 size) {
    vkCmdFillBuffer(m_cmd, m_device->get(h).buffer, offset, size, value);
}
void CommandList::copy(BufferHandle from, BufferHandle to, u64 fromOffset, u64 toOffset, u64 size) {
    const VkBufferCopy region{fromOffset, toOffset, size};
    vkCmdCopyBuffer(m_cmd, m_device->get(from).buffer, m_device->get(to).buffer, 1, &region);
}

// ---------------------------------------------------------------- frames

void Device::collect(u64 completedFrame) {
    while (!m_pending.empty() && m_pending.front().frame <= completedFrame) {
        m_pending.front().destroy();
        m_pending.pop_front();
    }
}

CommandList* Device::beginFrame() {
    EXO_ASSERT(!m_recording, "beginFrame called twice");
    if (m_window) {
        const uvec2 size = m_window->framebufferSize();
        if (size.x == 0 || size.y == 0) return nullptr;
        if (m_swapchainDirty || size != m_swapchainSize || !m_swapchain) {
            vkDeviceWaitIdle(m_device);
            if (Status s = createSwapchain(); !s) {
                LOG_WARN("gpu", "{}", s.error());
                return nullptr;
            }
        }
    }

    const u64 next = m_frame + 1;
    Frame& f = m_frames[next % kFramesInFlight];
    // Wait until this slot's previous use has finished.
    if (next > kFramesInFlight) {
        const u64 value = next - kFramesInFlight;
        VkSemaphoreWaitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
        wait.semaphoreCount = 1;
        wait.pSemaphores = &m_timeline;
        wait.pValues = &value;
        VK_CHECK(vkWaitSemaphores(m_device, &wait, UINT64_MAX));
    }

    if (m_window) {
        const VkResult r =
            vkAcquireNextImageKHR(m_device, m_swapchain, UINT64_MAX, f.acquired, VK_NULL_HANDLE, &m_swapIndex);
        if (r == VK_ERROR_OUT_OF_DATE_KHR) {
            m_swapchainDirty = true;
            return nullptr; // the semaphore was not signalled, so skipping is safe
        }
        EXO_ASSERT(r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR, "vkAcquireNextImageKHR -> {}", resultName(r));
        if (r == VK_SUBOPTIMAL_KHR) m_swapchainDirty = true;
    }

    m_frame = next;
    u64 completed = 0;
    VK_CHECK(vkGetSemaphoreCounterValue(m_device, m_timeline, &completed));
    collect(completed);
    vmaSetCurrentFrameIndex(m_allocator, static_cast<u32>(m_frame));
    readTimings(f);

    VK_CHECK(vkResetCommandPool(m_device, f.pool, 0));
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VK_CHECK(vkBeginCommandBuffer(f.main, &begin));
    if (f.queries) vkCmdResetQueryPool(f.main, f.queries, 0, kMaxTimings * 2);
    for (auto point : {VK_PIPELINE_BIND_POINT_GRAPHICS, VK_PIPELINE_BIND_POINT_COMPUTE})
        vkCmdBindDescriptorSets(f.main, point, m_pipelineLayout, 0, 1, &m_set, 0, nullptr);
    m_recording = true;
    m_uploadsOpen = false;
    return &f.list;
}

void Device::endFrame() {
    EXO_ASSERT(m_recording, "endFrame without beginFrame");
    Frame& f = m_frames[frameSlot()];
    // Make everything written this frame visible to CPU reads of Readback buffers.
    VkMemoryBarrier2 toHost{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    toHost.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    toHost.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    toHost.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    toHost.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    VkDependencyInfo hostDependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    hostDependency.memoryBarrierCount = 1;
    hostDependency.pMemoryBarriers = &toHost;
    vkCmdPipelineBarrier2(f.main, &hostDependency);
    VK_CHECK(vkEndCommandBuffer(f.main));

    std::vector<VkCommandBufferSubmitInfo> buffers;
    const auto add = [&](VkCommandBuffer cmd) {
        VkCommandBufferSubmitInfo s{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        s.commandBuffer = cmd;
        buffers.push_back(s);
    };
    if (m_uploadsOpen) {
        VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(f.uploads, &dep);
        VK_CHECK(vkEndCommandBuffer(f.uploads));
        add(f.uploads);
    }
    add(f.main);

    VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    wait.semaphore = f.acquired;
    wait.stageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT; // the swapchain image is only touched by the final blit
    VkSemaphoreSubmitInfo signals[2] = {{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO},
                                        {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO}};
    signals[0].semaphore = m_timeline;
    signals[0].value = m_frame;
    signals[0].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    if (m_window) signals[1].semaphore = m_rendered[m_swapIndex];
    signals[1].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkSubmitInfo2 submit{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    submit.waitSemaphoreInfoCount = m_window ? 1 : 0;
    submit.pWaitSemaphoreInfos = &wait;
    submit.commandBufferInfoCount = static_cast<u32>(buffers.size());
    submit.pCommandBufferInfos = buffers.data();
    submit.signalSemaphoreInfoCount = m_window ? 2 : 1;
    submit.pSignalSemaphoreInfos = signals;
    VK_CHECK(vkQueueSubmit2(m_queue, 1, &submit, VK_NULL_HANDLE));
    m_recording = false;

    if (m_window) {
        VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        present.waitSemaphoreCount = 1;
        present.pWaitSemaphores = &m_rendered[m_swapIndex];
        present.swapchainCount = 1;
        present.pSwapchains = &m_swapchain;
        present.pImageIndices = &m_swapIndex;
        const VkResult r = vkQueuePresentKHR(m_queue, &present);
        if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR)
            m_swapchainDirty = true;
        else
            EXO_ASSERT(r == VK_SUCCESS, "vkQueuePresentKHR -> {}", resultName(r));
    }
}

void Device::waitIdle() {
    VK_CHECK(vkDeviceWaitIdle(m_device));
    if (!m_recording) collect(m_frame);
}

// ---------------------------------------------------------------- swapchain

void Device::destroySwapchain() {
    for (VkSemaphore s : m_rendered) vkDestroySemaphore(m_device, s, nullptr);
    m_rendered.clear();
    m_swapImages.clear();
}

Status Device::createSwapchain() {
    VkSurfaceCapabilitiesKHR caps;
    if (const VkResult r = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_physical, m_surface, &caps); r != VK_SUCCESS)
        return Error{std::string("surface capabilities: ") + resultName(r)};
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) return Error{"window cannot receive copies"};
    u32 n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(m_physical, m_surface, &n, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(n);
    vkGetPhysicalDeviceSurfaceFormatsKHR(m_physical, m_surface, &n, formats.data());
    // UNORM: tone mapping already wrote sRGB-encoded values, and the blit must not encode them again.
    const auto format = std::find_if(formats.begin(), formats.end(), [](const VkSurfaceFormatKHR& f) {
        return (f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) &&
               f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    });
    if (format == formats.end()) return Error{"no 8-bit sRGB swapchain format"};
    vkGetPhysicalDeviceSurfacePresentModesKHR(m_physical, m_surface, &n, nullptr);
    std::vector<VkPresentModeKHR> modes(n);
    vkGetPhysicalDeviceSurfacePresentModesKHR(m_physical, m_surface, &n, modes.data());
    const auto offers = [&](VkPresentModeKHR m) { return std::find(modes.begin(), modes.end(), m) != modes.end(); };
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    if (!m_vsync) {
        if (offers(VK_PRESENT_MODE_MAILBOX_KHR)) mode = VK_PRESENT_MODE_MAILBOX_KHR;
        else if (offers(VK_PRESENT_MODE_IMMEDIATE_KHR)) mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
    }

    const uvec2 size = m_window->framebufferSize();
    VkExtent2D extent = caps.currentExtent;
    if (extent.width == UINT32_MAX)
        extent = {std::clamp(size.x, caps.minImageExtent.width, caps.maxImageExtent.width),
                  std::clamp(size.y, caps.minImageExtent.height, caps.maxImageExtent.height)};
    if (extent.width == 0 || extent.height == 0) return Error{"window has no area"};

    VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    info.surface = m_surface;
    info.minImageCount = std::max(3u, caps.minImageCount);
    if (caps.maxImageCount) info.minImageCount = std::min(info.minImageCount, caps.maxImageCount);
    info.imageFormat = format->format;
    info.imageColorSpace = format->colorSpace;
    info.imageExtent = extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    info.presentMode = mode;
    info.clipped = VK_TRUE;
    info.oldSwapchain = m_swapchain;
    VkSwapchainKHR created = VK_NULL_HANDLE;
    if (const VkResult r = vkCreateSwapchainKHR(m_device, &info, nullptr, &created); r != VK_SUCCESS)
        return Error{std::string("vkCreateSwapchainKHR: ") + resultName(r)};
    destroySwapchain();
    if (m_swapchain) vkDestroySwapchainKHR(m_device, m_swapchain, nullptr);
    m_swapchain = created;
    vkGetSwapchainImagesKHR(m_device, m_swapchain, &n, nullptr);
    m_swapImages.resize(n);
    vkGetSwapchainImagesKHR(m_device, m_swapchain, &n, m_swapImages.data());
    for (u32 i = 0; i < n; ++i) {
        VkSemaphoreCreateInfo binary{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkSemaphore s;
        VK_CHECK(vkCreateSemaphore(m_device, &binary, nullptr, &s));
        m_rendered.push_back(s);
    }
    // The size the window reported, so that beginFrame can compare like with like.
    m_swapchainSize = size;
    m_swapExtent = {extent.width, extent.height};
    m_swapchainDirty = false;
    LOG_INFO("gpu", "swapchain {}x{}, {} images, {}", extent.width, extent.height, n,
             mode == VK_PRESENT_MODE_FIFO_KHR ? "vsync" : "no vsync");
    return Ok{};
}

void Device::setVsync(bool vsync) {
    if (vsync == m_vsync) return;
    m_vsync = vsync;
    m_swapchainDirty = true;
}

void Device::blitToSwapchain(CommandList& list, TextureHandle source) {
    if (!m_window) return;
    const VkCommandBuffer cmd = list.vk();
    const Texture& t = get(source);
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT; // chains with the acquire semaphore
    b.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    b.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = m_swapImages[m_swapIndex];
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cmd, &dep);

    VkImageBlit region{};
    region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.srcOffsets[1] = {static_cast<i32>(t.desc.width), static_cast<i32>(t.desc.height), 1};
    region.dstOffsets[1] = {static_cast<i32>(m_swapExtent.x), static_cast<i32>(m_swapExtent.y), 1};
    vkCmdBlitImage(cmd, t.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, b.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                   &region, VK_FILTER_LINEAR);

    b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT; // chains with the semaphore that presentation waits on
    b.dstAccessMask = VK_ACCESS_2_NONE;
    b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    vkCmdPipelineBarrier2(cmd, &dep);
}

// ---------------------------------------------------------------- diagnostics

u32 Device::beginTiming(CommandList& cmd, const std::string& name) {
    if (m_debugUtils) {
        VkDebugUtilsLabelEXT label{VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT};
        label.pLabelName = name.c_str();
        vkCmdBeginDebugUtilsLabelEXT(cmd.vk(), &label);
    }
    Frame& f = m_frames[frameSlot()];
    if (!f.queries || f.timingNames.size() >= kMaxTimings) return ~0u;
    const u32 index = static_cast<u32>(f.timingNames.size());
    f.timingNames.push_back(name);
    vkCmdWriteTimestamp2(cmd.vk(), VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, f.queries, index * 2);
    return index;
}

void Device::endTiming(CommandList& cmd, u32 index) {
    if (index != ~0u)
        vkCmdWriteTimestamp2(cmd.vk(), VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, m_frames[frameSlot()].queries,
                             index * 2 + 1);
    if (m_debugUtils) vkCmdEndDebugUtilsLabelEXT(cmd.vk());
}

void Device::readTimings(Frame& f) {
    if (!f.timingNames.empty()) {
        std::vector<u64> ticks(f.timingNames.size() * 2);
        const VkResult r = vkGetQueryPoolResults(m_device, f.queries, 0, static_cast<u32>(ticks.size()),
                                                 ticks.size() * sizeof(u64), ticks.data(), sizeof(u64),
                                                 VK_QUERY_RESULT_64_BIT);
        if (r == VK_SUCCESS) {
            m_timings.clear();
            for (size_t i = 0; i < f.timingNames.size(); ++i) {
                const u64 delta = ticks[i * 2 + 1] > ticks[i * 2] ? ticks[i * 2 + 1] - ticks[i * 2] : 0;
                m_timings.push_back({f.timingNames[i], static_cast<f64>(delta) * m_caps.timestampPeriodNs * 1e-6});
            }
        }
    }
    f.timingNames.clear();
}

Device::MemoryUse Device::memoryUse() const {
    const VkPhysicalDeviceMemoryProperties* memory = nullptr;
    vmaGetMemoryProperties(m_allocator, &memory);
    VmaBudget budgets[VK_MAX_MEMORY_HEAPS] = {};
    vmaGetHeapBudgets(m_allocator, budgets);
    MemoryUse out;
    for (u32 i = 0; i < memory->memoryHeapCount; ++i)
        if (memory->memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) {
            out.used += budgets[i].usage;
            out.budget += budgets[i].budget;
        }
    return out;
}

} // namespace exo::gpu
