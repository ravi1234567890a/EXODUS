// Buffers, textures, uploads and pipelines.
#include "core/file.h"
#include "gpu/device.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <limits>

namespace exo::gpu {
namespace {
constexpr u64 kStagingChunk = 16ull << 20;

template <typename T> u64 objectId(T handle) { return reinterpret_cast<u64>(handle); }

// Slots 0..n: reuse freed ones first.
u32 takeSlot(std::vector<u32>& freeList, u32& next, u32 limit) {
    if (!freeList.empty()) {
        const u32 slot = freeList.back();
        freeList.pop_back();
        return slot;
    }
    EXO_ASSERT(next < limit, "bindless array full ({})", limit);
    return next++;
}
} // namespace

// ---------------------------------------------------------------- buffers

BufferHandle Device::createBuffer(const BufferDesc& desc) {
    EXO_ASSERT(desc.size > 0, "empty buffer '{}'", desc.name);
    Buffer b;
    b.desc = desc;
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = desc.size;
    info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
                 VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
                 VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (m_caps.rayQuery || m_caps.rayTracingPipeline)
        info.usage |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR |
                      VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR;
    VmaAllocationCreateInfo alloc{};
    alloc.usage = VMA_MEMORY_USAGE_AUTO;
    if (desc.memory == MemoryKind::Gpu) {
        alloc.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    } else {
        // Coherent, so no caller has to flush or invalidate.
        alloc.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        alloc.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT |
                      (desc.memory == MemoryKind::Upload ? VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT
                                                         : VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT);
    }
    VmaAllocationInfo result{};
    VK_CHECK(vmaCreateBuffer(m_allocator, &info, &alloc, &b.buffer, &b.allocation, &result));
    b.mapped = result.pMappedData;
    VkBufferDeviceAddressInfo address{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
    address.buffer = b.buffer;
    b.address = vkGetBufferDeviceAddress(m_device, &address);
    setName(VK_OBJECT_TYPE_BUFFER, objectId(b.buffer), desc.name);
    memory::add(MemTag::GpuBuffers, static_cast<i64>(desc.size));
    return m_buffers.insert(std::move(b));
}

void Device::destroy(BufferHandle h) {
    bool found = false;
    const Buffer b = m_buffers.remove(h, &found);
    if (!found) return;
    m_pending.push_back({m_frame, [this, b] {
                             vmaDestroyBuffer(m_allocator, b.buffer, b.allocation);
                             memory::add(MemTag::GpuBuffers, -static_cast<i64>(b.desc.size));
                         }});
}

const Buffer& Device::get(BufferHandle h) const {
    const Buffer* b = m_buffers.get(h);
    EXO_ASSERT(b, "stale or empty buffer handle");
    return *b;
}

// ---------------------------------------------------------------- textures

TextureHandle Device::createTexture(const TextureDesc& desc) {
    const FormatInfo format = formatInfo(desc.format);
    EXO_ASSERT(format.blockBytes > 0 && desc.width && desc.height, "bad texture '{}'", desc.name);
    Texture t;
    t.desc = desc;
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = desc.depth > 1 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    info.format = toVk(desc.format);
    info.extent = {desc.width, desc.height, desc.depth};
    info.mipLevels = desc.mips;
    info.arrayLayers = desc.layers;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (desc.usage & TextureUsage::Sampled) info.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    if (desc.usage & TextureUsage::Storage) info.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    if (desc.usage & TextureUsage::ColorTarget) info.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (desc.usage & TextureUsage::DepthTarget) info.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if (desc.cube) info.flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    VmaAllocationCreateInfo alloc{};
    alloc.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    if (desc.usage & (TextureUsage::ColorTarget | TextureUsage::DepthTarget))
        alloc.flags = VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT; // lets the driver compress render targets
    VmaAllocationInfo result{};
    VK_CHECK(vmaCreateImage(m_allocator, &info, &alloc, &t.image, &t.allocation, &result));
    t.bytes = result.size;

    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = t.image;
    view.viewType = desc.depth > 1    ? VK_IMAGE_VIEW_TYPE_3D
                    : desc.cube       ? VK_IMAGE_VIEW_TYPE_CUBE
                    : desc.layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY
                                      : VK_IMAGE_VIEW_TYPE_2D;
    view.format = info.format;
    view.subresourceRange = {
        static_cast<VkImageAspectFlags>(format.depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0,
        desc.mips, 0, desc.layers};
    VK_CHECK(vkCreateImageView(m_device, &view, nullptr, &t.view));

    const auto writeDescriptor = [&](u32 binding, u32 index, VkDescriptorType type, VkImageLayout layout) {
        const VkDescriptorImageInfo image{VK_NULL_HANDLE, t.view, layout};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet = m_set;
        w.dstBinding = binding;
        w.dstArrayElement = index;
        w.descriptorCount = 1;
        w.descriptorType = type;
        w.pImageInfo = &image;
        vkUpdateDescriptorSets(m_device, 1, &w, 0, nullptr);
    };
    if (desc.usage & TextureUsage::Sampled) {
        t.sampledIndex = takeSlot(m_freeSampled, m_nextSampled, kMaxSampled);
        writeDescriptor(0, t.sampledIndex, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    if (desc.usage & TextureUsage::Storage) {
        EXO_ASSERT(desc.mips == 1, "storage texture '{}' has mips; storage views cover one level", desc.name);
        t.storageIndex = takeSlot(m_freeStorage, m_nextStorage, kMaxStorage);
        writeDescriptor(1, t.storageIndex, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_IMAGE_LAYOUT_GENERAL);
    }
    setName(VK_OBJECT_TYPE_IMAGE, objectId(t.image), desc.name);
    memory::add(MemTag::GpuTextures, static_cast<i64>(t.bytes));
    return m_textures.insert(std::move(t));
}

void Device::destroy(TextureHandle h) {
    bool found = false;
    const Texture t = m_textures.remove(h, &found);
    if (!found) return;
    m_pending.push_back({m_frame, [this, t] {
                             vkDestroyImageView(m_device, t.view, nullptr);
                             vmaDestroyImage(m_allocator, t.image, t.allocation);
                             if (t.sampledIndex != kNoTexture) m_freeSampled.push_back(t.sampledIndex);
                             if (t.storageIndex != kNoTexture) m_freeStorage.push_back(t.storageIndex);
                             memory::add(MemTag::GpuTextures, -static_cast<i64>(t.bytes));
                         }});
}

const Texture& Device::get(TextureHandle h) const {
    const Texture* t = m_textures.get(h);
    EXO_ASSERT(t, "stale or empty texture handle");
    return *t;
}

// ---------------------------------------------------------------- uploads

Device::Staging Device::stage(std::span<const std::byte> bytes) {
    const u64 aligned = (m_stagingUsed + 15) & ~15ull; // 16 covers every texel block size
    if (!m_stagingChunk || aligned + bytes.size() > get(m_stagingChunk).desc.size) {
        if (m_stagingChunk) destroy(m_stagingChunk); // deferred until its copies have run
        m_stagingChunk = createBuffer({std::max<u64>(kStagingChunk, bytes.size()), MemoryKind::Upload, "staging"});
        m_stagingUsed = 0;
        return stage(bytes);
    }
    std::memcpy(static_cast<std::byte*>(get(m_stagingChunk).mapped) + aligned, bytes.data(), bytes.size());
    m_stagingUsed = aligned + bytes.size();
    return {m_stagingChunk, aligned};
}

VkCommandBuffer Device::uploadCommands() {
    EXO_ASSERT(m_recording, "uploads must happen between beginFrame and endFrame");
    const VkCommandBuffer cmd = m_frames[frameSlot()].uploads;
    if (!m_uploadsOpen) {
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        VK_CHECK(vkBeginCommandBuffer(cmd, &begin));
        // Wait for earlier frames that may still read or write what we are about to overwrite.
        VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(cmd, &dep);
        m_uploadsOpen = true;
        m_written.clear();
    }
    return cmd;
}

void Device::upload(BufferHandle buffer, u64 offset, std::span<const std::byte> bytes) {
    if (bytes.empty()) return;
    const Buffer& target = get(buffer);
    EXO_ASSERT(offset + bytes.size() <= target.desc.size, "upload past the end of '{}'", target.desc.name);
    const VkBuffer destination = target.buffer; // stage() may grow the pool that `target` points into
    const VkCommandBuffer cmd = uploadCommands();
    const Staging s = stage(bytes);
    // Copies in one batch may run in any order. A place written again before the frame is over, such as a mesh table
    // entry freed and taken again, has to wait for the first copy.
    if (std::any_of(m_written.begin(), m_written.end(), [&](const Written& w) {
            return w.buffer == destination && offset < w.offset + w.size && w.offset < offset + bytes.size();
        })) {
        VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        barrier.srcStageMask = barrier.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
        barrier.srcAccessMask = barrier.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(cmd, &dep);
        m_written.clear();
    }
    m_written.push_back({destination, offset, bytes.size()});
    const VkBufferCopy region{s.offset, offset, bytes.size()};
    vkCmdCopyBuffer(cmd, get(s.buffer).buffer, destination, 1, &region);
}

void Device::upload(TextureHandle texture, u32 mip, u32 layer, std::span<const std::byte> bytes) {
    const Texture t = get(texture); // by value, for the same reason
    const u32 w = std::max(1u, t.desc.width >> mip), h = std::max(1u, t.desc.height >> mip);
    const u32 d = std::max(1u, t.desc.depth >> mip);
    EXO_ASSERT(mip < t.desc.mips && layer < t.desc.layers, "no such level in '{}'", t.desc.name);
    EXO_ASSERT(bytes.size() == levelBytes(t.desc.format, w, h) * d, "'{}' mip {}: {} bytes given", t.desc.name, mip,
               bytes.size());
    const VkCommandBuffer cmd = uploadCommands();
    const Staging s = stage(bytes);

    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = t.image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, mip, 1, layer, 1};
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &dep);

    VkBufferImageCopy region{};
    region.bufferOffset = s.offset;
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, layer, 1};
    region.imageExtent = {w, h, d};
    vkCmdCopyBufferToImage(cmd, get(s.buffer).buffer, t.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

    barrier.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier2(cmd, &dep);
}

// ---------------------------------------------------------------- pipelines

bool isCompleteSpirv(std::span<const u32> words) {
    constexpr size_t kHeader = 5;
    if (words.size() <= kHeader || words[0] != 0x07230203) return false;
    size_t at = kHeader;
    while (at < words.size()) {
        const u32 length = words[at] >> 16; // of this instruction, in words
        if (length == 0) return false;
        at += length;
    }
    constexpr u32 kFunctionEnd = 56; // every module ends with a function
    return at == words.size() && words.back() == ((1u << 16) | kFunctionEnd);
}

Result<VkShaderModule> Device::loadShader(const std::string& name) const {
    auto file = readFile(m_shaderDirectory + "/" + name + ".spv");
    if (!file) return Error{file.error()};
    std::vector<u32> words(file->size() / 4);
    std::memcpy(words.data(), file->data(), words.size() * 4);
    if (file->size() % 4 != 0 || !isCompleteSpirv(words)) return Error{name + ".spv is damaged or incomplete"};
    VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    info.codeSize = words.size() * 4;
    info.pCode = words.data();
    VkShaderModule module;
    if (const VkResult r = vkCreateShaderModule(m_device, &info, nullptr, &module); r != VK_SUCCESS)
        return Error{name + ": " + resultName(r)};
    return module;
}

Result<VkPipeline> Device::buildCompute(const std::string& shader) const {
    auto module = loadShader(shader);
    if (!module) return Error{module.error()};
    VkComputePipelineCreateInfo info{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    info.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    info.stage.module = *module;
    info.stage.pName = "main";
    info.layout = m_pipelineLayout;
    VkPipeline pipeline = VK_NULL_HANDLE;
    const VkResult r = vkCreateComputePipelines(m_device, m_pipelineCache, 1, &info, nullptr, &pipeline);
    vkDestroyShaderModule(m_device, *module, nullptr);
    if (r != VK_SUCCESS) return Error{shader + ": " + resultName(r)};
    setName(VK_OBJECT_TYPE_PIPELINE, objectId(pipeline), shader);
    return pipeline;
}

Result<VkPipeline> Device::buildGraphics(const GraphicsPipelineDesc& d) const {
    auto vs = loadShader(d.vertexShader);
    if (!vs) return Error{vs.error()};
    VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                 {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = *vs;
    stages[0].pName = "main";
    u32 stageCount = 1;
    if (!d.fragmentShader.empty()) {
        auto fs = loadShader(d.fragmentShader);
        if (!fs) {
            vkDestroyShaderModule(m_device, *vs, nullptr);
            return Error{fs.error()};
        }
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = *fs;
        stages[1].pName = "main";
        stageCount = 2;
    }

    // Vertices are fetched in the shader through buffer addresses, so there is no vertex input state.
    VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = d.lines ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = d.wireframe && m_caps.wireframe ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
    raster.cullMode = d.cull == Cull::Back    ? VK_CULL_MODE_BACK_BIT
                      : d.cull == Cull::Front ? VK_CULL_MODE_FRONT_BIT
                                              : VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; // the viewport is flipped, so this is CCW as seen on screen
    raster.lineWidth = 1.0f;
    raster.depthClampEnable = d.depthClamp && m_caps.depthClamp;
    raster.depthBiasEnable = d.depthBias != 0.0f || d.depthBiasSlope != 0.0f;
    raster.depthBiasConstantFactor = d.depthBias;
    raster.depthBiasSlopeFactor = d.depthBiasSlope;
    VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    const bool hasDepth = d.depthFormat != Format::Undefined;
    depth.depthTestEnable = hasDepth && d.depthTest;
    depth.depthWriteEnable = hasDepth && d.depthWrite;
    depth.depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL; // reversed Z
    VkPipelineColorBlendAttachmentState attachment{};
    attachment.colorWriteMask = 0xF;
    if (d.blend != Blend::Opaque) {
        attachment.blendEnable = VK_TRUE;
        attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        attachment.dstColorBlendFactor =
            d.blend == Blend::Additive ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        if (d.blend == Blend::DualSource) {
            attachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
            attachment.dstColorBlendFactor = VK_BLEND_FACTOR_SRC1_COLOR;
            attachment.srcAlphaBlendFactor = attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        }
    }
    const std::vector<VkPipelineColorBlendAttachmentState> attachments(d.colorFormats.size(), attachment);
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = static_cast<u32>(attachments.size());
    blend.pAttachments = attachments.data();
    const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamicStates;
    std::vector<VkFormat> formats;
    for (Format f : d.colorFormats) formats.push_back(toVk(f));
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = static_cast<u32>(formats.size());
    rendering.pColorAttachmentFormats = formats.data();
    rendering.depthAttachmentFormat = toVk(d.depthFormat);

    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rendering};
    info.stageCount = stageCount;
    info.pStages = stages;
    info.pVertexInputState = &vertex;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &samples;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = m_pipelineLayout;
    VkPipeline pipeline = VK_NULL_HANDLE;
    const VkResult r = vkCreateGraphicsPipelines(m_device, m_pipelineCache, 1, &info, nullptr, &pipeline);
    for (u32 i = 0; i < stageCount; ++i) vkDestroyShaderModule(m_device, stages[i].module, nullptr);
    if (r != VK_SUCCESS) return Error{d.name + ": " + resultName(r)};
    setName(VK_OBJECT_TYPE_PIPELINE, objectId(pipeline), d.name);
    return pipeline;
}

i64 Device::shaderTime(const Pipeline& p) const {
    i64 newest = std::numeric_limits<i64>::min(); // libstdc++ counts from the year 2174: times are negative
    const auto consider = [&](const std::string& name) {
        if (name.empty()) return;
        std::error_code ec;
        const auto t = std::filesystem::last_write_time(m_shaderDirectory + "/" + name + ".spv", ec);
        if (!ec) newest = std::max<i64>(newest, t.time_since_epoch().count());
    };
    consider(p.computeShader);
    consider(p.graphics.vertexShader);
    consider(p.graphics.fragmentShader);
    return newest;
}

Result<PipelineHandle> Device::createGraphicsPipeline(const GraphicsPipelineDesc& desc) {
    auto built = buildGraphics(desc);
    if (!built) return Error{built.error()};
    Pipeline p;
    p.pipeline = *built;
    p.graphics = desc;
    p.shaderTime = shaderTime(p);
    return m_pipelines.insert(std::move(p));
}

Result<PipelineHandle> Device::createComputePipeline(const std::string& shader) {
    auto built = buildCompute(shader);
    if (!built) return Error{built.error()};
    Pipeline p;
    p.pipeline = *built;
    p.bindPoint = VK_PIPELINE_BIND_POINT_COMPUTE;
    p.computeShader = shader;
    p.shaderTime = shaderTime(p);
    return m_pipelines.insert(std::move(p));
}

const Pipeline& Device::get(PipelineHandle h) const {
    const Pipeline* p = m_pipelines.get(h);
    EXO_ASSERT(p, "stale or empty pipeline handle");
    return *p;
}

u32 Device::reloadChangedShaders() {
    u32 count = 0;
    m_pipelines.forEach([&](PipelineHandle, Pipeline& p) {
        const i64 now = shaderTime(p);
        if (now == p.shaderTime) return;
        p.shaderTime = now; // also on failure: retry when the file changes again, not every frame
        auto built = p.computeShader.empty() ? buildGraphics(p.graphics) : buildCompute(p.computeShader);
        if (!built) {
            LOG_ERROR("gpu", "shader reload failed, keeping the old one: {}", built.error());
            return;
        }
        m_pending.push_back({m_frame, [this, old = p.pipeline] { vkDestroyPipeline(m_device, old, nullptr); }});
        p.pipeline = *built;
        ++count;
    });
    if (count) LOG_INFO("gpu", "reloaded {} pipelines", count);
    return count;
}

} // namespace exo::gpu
