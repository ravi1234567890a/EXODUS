#include "render/render_graph.h"

#include <algorithm>

namespace exo::render {
namespace {

constexpr u64 kPoolKeepFrames = 8; // transients unused this long are freed, e.g. after a resize

bool isDepth(Format f) { return formatInfo(f).depth; }

// Synchronisation state of one resource while walking the passes.
struct State {
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkPipelineStageFlags2 writeStages = 0;
    VkAccessFlags2 writeAccess = 0;
    VkPipelineStageFlags2 readStages = 0; // readers since the last write
    VkPipelineStageFlags2 visibleStages = 0; // stages the last write has already been made visible to
    VkAccessFlags2 visibleAccess = 0;
};

} // namespace

AccessInfo accessInfo(Access a) {
    constexpr VkPipelineStageFlags2 kGraphicsShaders =
        VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    constexpr VkPipelineStageFlags2 kDepthStages =
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    switch (a) {
    case Access::None: return {VK_PIPELINE_STAGE_2_NONE, 0, VK_IMAGE_LAYOUT_UNDEFINED, false};
    case Access::ColorTarget:
        return {VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true};
    case Access::DepthTarget:
        return {kDepthStages,
                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, true};
    case Access::DepthTestOnly:
        return {kDepthStages, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT, VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL,
                false};
    case Access::SampledGraphics:
        return {kGraphicsShaders, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, false};
    case Access::SampledCompute:
        return {kCompute, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, false};
    case Access::StorageRead:
        return {kCompute, VK_ACCESS_2_SHADER_STORAGE_READ_BIT, VK_IMAGE_LAYOUT_GENERAL, false};
    case Access::StorageWrite:
        return {kCompute, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_IMAGE_LAYOUT_GENERAL, true};
    case Access::StorageReadWrite:
        return {kCompute, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                VK_IMAGE_LAYOUT_GENERAL, true};
    case Access::ShaderReadGraphics:
        return {kGraphicsShaders, VK_ACCESS_2_SHADER_STORAGE_READ_BIT, VK_IMAGE_LAYOUT_GENERAL, false};
    case Access::IndirectRead:
        return {VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                false};
    case Access::IndexRead:
        return {VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT, VK_ACCESS_2_INDEX_READ_BIT, VK_IMAGE_LAYOUT_UNDEFINED, false};
    case Access::TransferRead:
        return {VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                false};
    case Access::TransferWrite:
        return {VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                true};
    }
    return {};
}

// ---------------------------------------------------------------- building

void PassBuilder::color(TextureRef t, LoadOp load, vec4 clear) {
    m_pass.colors.push_back({t, load, clear});
    m_pass.uses.push_back({true, t.id, Access::ColorTarget, load == LoadOp::Load});
}
void PassBuilder::depth(TextureRef t, LoadOp load) {
    m_pass.depth = {t, load, true};
    m_pass.uses.push_back({true, t.id, Access::DepthTarget, load == LoadOp::Load});
}
void PassBuilder::depthTestOnly(TextureRef t) {
    m_pass.depth = {t, LoadOp::Load, false};
    m_pass.uses.push_back({true, t.id, Access::DepthTestOnly, true});
}
void PassBuilder::use(TextureRef t, Access access) {
    const AccessInfo i = accessInfo(access);
    m_pass.uses.push_back({true, t.id, access, !i.writes || access == Access::StorageReadWrite});
}
void PassBuilder::use(BufferRef b, Access access) {
    const AccessInfo i = accessInfo(access);
    m_pass.uses.push_back({false, b.id, access, !i.writes || access == Access::StorageReadWrite});
}

RenderGraph::~RenderGraph() {
    if (!m_device) return;
    for (auto& p : m_texturePool) m_device->destroy(p.handle);
    for (auto& p : m_bufferPool) m_device->destroy(p.handle);
}

void RenderGraph::begin() {
    m_textures.clear();
    m_buffers.clear();
    m_passes.clear();
    ++m_frame;
}

TextureRef RenderGraph::createTexture(gpu::TextureDesc desc) {
    desc.usage = 0;
    m_textures.push_back({std::move(desc), {}, false, Access::None, Access::None});
    return {static_cast<u32>(m_textures.size() - 1)};
}
BufferRef RenderGraph::createBuffer(gpu::BufferDesc desc) {
    m_buffers.push_back({std::move(desc), {}, false});
    return {static_cast<u32>(m_buffers.size() - 1)};
}
TextureRef RenderGraph::importTexture(const std::string& name, gpu::TextureHandle h, Access current, Access final) {
    gpu::TextureDesc desc = m_device ? m_device->get(h).desc : gpu::TextureDesc{};
    desc.name = name;
    m_textures.push_back({std::move(desc), h, true, current, final});
    return {static_cast<u32>(m_textures.size() - 1)};
}
BufferRef RenderGraph::importBuffer(const std::string& name, gpu::BufferHandle h) {
    gpu::BufferDesc desc = m_device ? m_device->get(h).desc : gpu::BufferDesc{};
    desc.name = name;
    m_buffers.push_back({std::move(desc), h, true});
    return {static_cast<u32>(m_buffers.size() - 1)};
}

void RenderGraph::addPass(const std::string& name, PassKind kind, const PassSetup& setup, PassExecute execute) {
    Pass pass;
    pass.name = name;
    pass.kind = kind;
    PassBuilder builder(pass);
    setup(builder);
    for (const Use& u : pass.uses) {
        EXO_ASSERT(u.resource < (u.texture ? m_textures.size() : m_buffers.size()), "pass '{}': unknown resource", name);
        if (!u.texture || m_textures[u.resource].imported) continue;
        u8& usage = m_textures[u.resource].desc.usage;
        switch (u.access) {
        case Access::ColorTarget: usage |= gpu::TextureUsage::ColorTarget; break;
        case Access::DepthTarget:
        case Access::DepthTestOnly: usage |= gpu::TextureUsage::DepthTarget; break;
        case Access::SampledGraphics:
        case Access::SampledCompute: usage |= gpu::TextureUsage::Sampled; break;
        case Access::StorageRead:
        case Access::StorageWrite:
        case Access::StorageReadWrite: usage |= gpu::TextureUsage::Storage; break;
        default: break;
        }
    }
    pass.execute = std::move(execute);
    m_passes.push_back(std::move(pass));
}

// ---------------------------------------------------------------- compiling

Result<CompiledGraph> RenderGraph::compile() const {
    CompiledGraph out;

    // 1. Walk backwards, keeping passes whose results are used.
    std::vector<bool> textureNeeded(m_textures.size()), bufferNeeded(m_buffers.size()), keep(m_passes.size());
    for (size_t i = 0; i < m_textures.size(); ++i) textureNeeded[i] = m_textures[i].imported;
    for (size_t i = 0; i < m_buffers.size(); ++i) bufferNeeded[i] = m_buffers[i].imported;
    for (size_t p = m_passes.size(); p-- > 0;) {
        const Pass& pass = m_passes[p];
        bool needed = pass.sideEffect;
        for (const Use& u : pass.uses)
            if (accessInfo(u.access).writes) needed = needed || (u.texture ? textureNeeded : bufferNeeded)[u.resource];
        keep[p] = needed;
        if (!needed) continue;
        // Everything a kept pass touches is needed. (Writes too: with LoadOp::Clear an earlier writer could be
        // dropped, but keeping it is only wasteful, never wrong.)
        for (const Use& u : pass.uses)
            if (u.needsContents) (u.texture ? textureNeeded : bufferNeeded)[u.resource] = true;
    }

    // 2. Walk forwards, tracking state and emitting barriers.
    const State unknown{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
                        0, 0, 0};
    std::vector<State> textures(m_textures.size(), unknown), buffers(m_buffers.size(), unknown);
    std::vector<bool> textureWritten(m_textures.size()), bufferWritten(m_buffers.size());
    for (size_t i = 0; i < m_textures.size(); ++i) {
        const TextureNode& t = m_textures[i];
        if (!t.imported) continue;
        textureWritten[i] = t.initial != Access::None;
        textures[i].layout = accessInfo(t.initial).layout;
    }
    for (size_t i = 0; i < m_buffers.size(); ++i) bufferWritten[i] = m_buffers[i].imported;

    const auto transition = [](State& s, const AccessInfo& want, bool texture, u32 id,
                               std::vector<CompiledGraph::Barrier>& barriers) {
        const bool relayout = texture && s.layout != want.layout;
        const bool visible = (s.visibleStages & want.stages) == want.stages &&
                             (s.visibleAccess & want.access) == want.access;
        if (!want.writes && !relayout && (visible || s.writeStages == 0)) {
            s.readStages |= want.stages;
            return;
        }
        CompiledGraph::Barrier b{};
        b.texture = texture;
        b.resource = id;
        if ((want.writes || relayout) && s.readStages) {
            // Readers since the last write already waited for it; waiting for them is enough.
            b.srcStages = s.readStages;
            b.srcAccess = 0;
        } else {
            b.srcStages = s.writeStages ? s.writeStages : VK_PIPELINE_STAGE_2_NONE;
            b.srcAccess = s.writeAccess;
        }
        b.dstStages = want.stages;
        b.dstAccess = want.access;
        b.oldLayout = s.layout;
        b.newLayout = texture ? want.layout : VK_IMAGE_LAYOUT_UNDEFINED;
        barriers.push_back(b);
        if (texture) s.layout = want.layout;
        if (want.writes) {
            s.writeStages = want.stages;
            s.writeAccess = want.access & (VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT |
                                           VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                                           VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
            s.readStages = s.visibleStages = 0;
            s.visibleAccess = 0;
        } else if (relayout) {
            // The layout change is itself a write; only `want.stages` may see it so far. A later reader in another
            // stage must chain from here.
            s.writeStages = want.stages;
            s.writeAccess = 0;
            s.readStages = s.visibleStages = want.stages;
            s.visibleAccess = want.access;
        } else {
            s.readStages |= want.stages;
            s.visibleStages |= want.stages;
            s.visibleAccess |= want.access;
        }
    };

    for (u32 p = 0; p < m_passes.size(); ++p) {
        const Pass& pass = m_passes[p];
        if (!keep[p]) {
            out.culled.push_back(pass.name);
            continue;
        }
        CompiledGraph::Step step;
        step.pass = p;
        for (size_t i = 0; i < pass.uses.size(); ++i) {
            const Use& u = pass.uses[i];
            const std::string& name = u.texture ? m_textures[u.resource].desc.name : m_buffers[u.resource].desc.name;
            for (size_t j = 0; j < i; ++j)
                if (pass.uses[j].texture == u.texture && pass.uses[j].resource == u.resource)
                    return Error{std::format("pass '{}' declares '{}' twice", pass.name, name)};
            std::vector<bool>& written = u.texture ? textureWritten : bufferWritten;
            if (u.needsContents && !written[u.resource])
                return Error{std::format("pass '{}' reads '{}' before anything wrote it", pass.name, name)};
            const AccessInfo info = accessInfo(u.access);
            if (info.writes) written[u.resource] = true;
            transition((u.texture ? textures : buffers)[u.resource], info, u.texture, u.resource, step.barriers);
        }
        out.steps.push_back(std::move(step));
    }
    for (u32 i = 0; i < m_textures.size(); ++i)
        if (m_textures[i].imported && m_textures[i].final != Access::None && textureWritten[i])
            transition(textures[i], accessInfo(m_textures[i].final), true, i, out.finalBarriers);
    return out;
}

// ---------------------------------------------------------------- executing

void RenderGraph::allocateTransients(const CompiledGraph& compiled) {
    std::vector<bool> textureUsed(m_textures.size()), bufferUsed(m_buffers.size());
    for (const auto& step : compiled.steps)
        for (const Use& u : m_passes[step.pass].uses) (u.texture ? textureUsed : bufferUsed)[u.resource] = true;

    const auto acquire = [this](auto& pool, const auto& desc, auto&& create) {
        for (auto& p : pool)
            if (p.lastUsed != m_frame && p.desc == desc) {
                p.lastUsed = m_frame;
                return p.handle;
            }
        const auto handle = create(desc);
        pool.push_back({desc, handle, m_frame});
        return handle;
    };
    for (size_t i = 0; i < m_textures.size(); ++i)
        if (textureUsed[i] && !m_textures[i].imported)
            m_textures[i].handle = acquire(m_texturePool, m_textures[i].desc,
                                           [this](const auto& d) { return m_device->createTexture(d); });
    for (size_t i = 0; i < m_buffers.size(); ++i)
        if (bufferUsed[i] && !m_buffers[i].imported)
            m_buffers[i].handle =
                acquire(m_bufferPool, m_buffers[i].desc, [this](const auto& d) { return m_device->createBuffer(d); });

    const auto evict = [this](auto& pool) {
        std::erase_if(pool, [this](const auto& p) {
            if (m_frame - p.lastUsed < kPoolKeepFrames) return false;
            m_device->destroy(p.handle);
            return true;
        });
    };
    evict(m_texturePool);
    evict(m_bufferPool);
}

void RenderGraph::recordBarriers(gpu::CommandList& cmd, const std::vector<CompiledGraph::Barrier>& barriers) const {
    if (barriers.empty()) return;
    std::vector<VkImageMemoryBarrier2> images;
    VkMemoryBarrier2 memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2}; // buffers share one global barrier
    for (const auto& b : barriers) {
        if (!b.texture) {
            memory.srcStageMask |= b.srcStages;
            memory.srcAccessMask |= b.srcAccess;
            memory.dstStageMask |= b.dstStages;
            memory.dstAccessMask |= b.dstAccess;
            continue;
        }
        const gpu::Texture& t = m_device->get(m_textures[b.resource].handle);
        VkImageMemoryBarrier2 i{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        i.srcStageMask = b.srcStages;
        i.srcAccessMask = b.srcAccess;
        i.dstStageMask = b.dstStages;
        i.dstAccessMask = b.dstAccess;
        i.oldLayout = b.oldLayout;
        i.newLayout = b.newLayout;
        i.srcQueueFamilyIndex = i.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        i.image = t.image;
        i.subresourceRange = {static_cast<VkImageAspectFlags>(isDepth(t.desc.format) ? VK_IMAGE_ASPECT_DEPTH_BIT
                                                                                    : VK_IMAGE_ASPECT_COLOR_BIT),
                              0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
        images.push_back(i);
    }
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.memoryBarrierCount = memory.dstStageMask ? 1 : 0;
    dep.pMemoryBarriers = &memory;
    dep.imageMemoryBarrierCount = static_cast<u32>(images.size());
    dep.pImageMemoryBarriers = images.data();
    vkCmdPipelineBarrier2(cmd.vk(), &dep);
}

void RenderGraph::recordPass(gpu::CommandList& cmd, const Pass& pass) {
    PassContext context{cmd, *m_device, *this};
    if (pass.kind != PassKind::Graphics) {
        pass.execute(context);
        return;
    }
    const auto loadOp = [](LoadOp op) {
        return op == LoadOp::Load    ? VK_ATTACHMENT_LOAD_OP_LOAD
               : op == LoadOp::Clear ? VK_ATTACHMENT_LOAD_OP_CLEAR
                                     : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    };
    std::vector<VkRenderingAttachmentInfo> colors;
    uvec2 size{0};
    for (const ColorAttachment& c : pass.colors) {
        const gpu::Texture& t = m_device->get(m_textures[c.texture.id].handle);
        VkRenderingAttachmentInfo a{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        a.imageView = t.view;
        a.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        a.loadOp = loadOp(c.load);
        a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        a.clearValue.color = {{c.clear.x, c.clear.y, c.clear.z, c.clear.w}};
        colors.push_back(a);
        size = {t.desc.width, t.desc.height};
    }
    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    const bool hasDepth = pass.depth.texture.id != ~0u;
    if (hasDepth) {
        const gpu::Texture& t = m_device->get(m_textures[pass.depth.texture.id].handle);
        depth.imageView = t.view;
        depth.imageLayout = accessInfo(pass.depth.write ? Access::DepthTarget : Access::DepthTestOnly).layout;
        depth.loadOp = loadOp(pass.depth.load);
        depth.storeOp = pass.depth.write ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_NONE;
        size = {t.desc.width, t.desc.height};
    }
    EXO_ASSERT(size.x > 0, "graphics pass '{}' has no attachments", pass.name);
    context.renderSize = size;

    VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
    info.renderArea.extent = {size.x, size.y};
    info.layerCount = 1;
    info.colorAttachmentCount = static_cast<u32>(colors.size());
    info.pColorAttachments = colors.data();
    info.pDepthAttachment = hasDepth ? &depth : nullptr;
    vkCmdBeginRendering(cmd.vk(), &info);
    // Negative height: +Y is up in clip space, as in the maths library.
    const VkViewport viewport{0.0f, static_cast<f32>(size.y), static_cast<f32>(size.x), -static_cast<f32>(size.y),
                              0.0f, 1.0f};
    const VkRect2D scissor{{0, 0}, {size.x, size.y}};
    vkCmdSetViewport(cmd.vk(), 0, 1, &viewport);
    vkCmdSetScissor(cmd.vk(), 0, 1, &scissor);
    pass.execute(context);
    vkCmdEndRendering(cmd.vk());
}

void RenderGraph::execute(gpu::CommandList& cmd) {
    auto compiled = compile();
    EXO_ASSERT(compiled.ok(), "render graph: {}", compiled.error());
    allocateTransients(*compiled);
    m_lastPasses.clear();
    for (const auto& step : compiled->steps) {
        const Pass& pass = m_passes[step.pass];
        const u32 timing = m_device->beginTiming(cmd, pass.name);
        recordBarriers(cmd, step.barriers);
        recordPass(cmd, pass);
        m_device->endTiming(cmd, timing);
        m_lastPasses.push_back(pass.name);
    }
    recordBarriers(cmd, compiled->finalBarriers);
}

} // namespace exo::render
