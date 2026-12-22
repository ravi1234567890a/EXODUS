#include "render/renderer.h"

#include "platform/image_io.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <glm/gtc/packing.hpp>

namespace exo::render {
namespace {
constexpr u32 kMaxMaterials = 4096;
constexpr u32 kMaxVertices = 6u << 20; // 192 MiB
constexpr u32 kMaxIndices = 24u << 20; // 96 MiB
constexpr u32 kMaxMeshes = 65536;
} // namespace

Result<std::unique_ptr<Renderer>> Renderer::create(gpu::Device& device) {
    std::unique_ptr<Renderer> r(new Renderer(device));
    r->m_meshes = std::make_unique<MeshPool>(device, kMaxVertices, kMaxIndices, kMaxMeshes);
    r->m_materialBuffer =
        device.createBuffer({kMaxMaterials * sizeof(shader::Material), gpu::MemoryKind::Gpu, "materials"});

    std::string error;
    const auto take = [&](Result<gpu::PipelineHandle> p) {
        if (p) return *p;
        error += p.error() + "\n";
        return gpu::PipelineHandle{};
    };
    r->m_cull = take(device.createComputePipeline("cull.comp"));
    r->m_tonemap = take(device.createComputePipeline("tonemap.comp"));
    gpu::GraphicsPipelineDesc mesh;
    mesh.name = "mesh";
    mesh.vertexShader = "mesh.vert";
    mesh.fragmentShader = "mesh.frag";
    mesh.colorFormats = {kHdrFormat};
    mesh.depthFormat = kDepthFormat;
    r->m_mesh = take(device.createGraphicsPipeline(mesh));
    mesh.name = "mesh wireframe";
    mesh.wireframe = true;
    r->m_meshWire = take(device.createGraphicsPipeline(mesh));
    gpu::GraphicsPipelineDesc line;
    line.name = "debug lines";
    line.vertexShader = "line.vert";
    line.fragmentShader = "line.frag";
    line.colorFormats = {kHdrFormat};
    line.depthFormat = kDepthFormat;
    line.depthWrite = false;
    line.cull = gpu::Cull::None;
    line.blend = gpu::Blend::Alpha;
    line.lines = true;
    r->m_line = take(device.createGraphicsPipeline(line));
    if (!error.empty()) return Error{"renderer: " + error};
    return r;
}

Renderer::~Renderer() {
    finishScreenshots(true);
    for (FrameBuffer* b : {&m_frameData, &m_instances, &m_lines, &m_countReadback})
        for (auto h : b->handle) m_device.destroy(h);
    m_device.destroy(m_materialBuffer);
}

void* Renderer::writable(FrameBuffer& b, u64 bytes, const char* name, u64* address) {
    gpu::BufferHandle& h = b.handle[m_device.frameSlot()];
    if (!h || m_device.get(h).desc.size < bytes) {
        m_device.destroy(h);
        h = m_device.createBuffer({std::max<u64>(bytes + bytes / 2, 4096), gpu::MemoryKind::Upload, name});
    }
    *address = m_device.get(h).address;
    return m_device.get(h).mapped;
}

// ---------------------------------------------------------------- materials

MaterialHandle Renderer::addMaterial(const MaterialDef& def, const MaterialTextures& textures) {
    EXO_ASSERT(m_materials.size() < kMaxMaterials, "too many materials");
    const MaterialHandle h = m_materials.insert({});
    uploadMaterial(h, def, textures);
    return h;
}
void Renderer::updateMaterial(MaterialHandle h, const MaterialDef& def, const MaterialTextures& textures) {
    EXO_ASSERT(m_materials.get(h), "stale material handle");
    uploadMaterial(h, def, textures);
}
void Renderer::removeMaterial(MaterialHandle h) { m_materials.remove(h); }

void Renderer::uploadMaterial(MaterialHandle h, const MaterialDef& def, const MaterialTextures& textures) {
    const auto index = [&](gpu::TextureHandle t) { return t ? m_device.get(t).sampledIndex : gpu::kNoTexture; };
    shader::Material m{};
    m.baseColor = def.baseColor;
    m.roughness = def.roughness;
    m.metallic = def.metallic;
    m.emissive = def.emissive;
    m.baseColorTexture = index(textures.baseColor);
    m.normalTexture = index(textures.normal);
    m.ormTexture = index(textures.orm);
    m.uvScale = 1.0f / def.tileMetres;
    m_device.upload<shader::Material>(m_materialBuffer, u64{h.index} * sizeof(m), std::span(&m, 1));
}

// ---------------------------------------------------------------- frame

void Renderer::render(gpu::CommandList& cmd, const RenderScene& scene, uvec2 size) {
    m_meshes->beginFrame();

    // The culling result written two frames ago by this slot has reached the CPU by now.
    if (const auto h = m_countReadback.handle[m_device.frameSlot()]; h)
        m_stats.drawnInstances = *static_cast<const u32*>(m_device.get(h).mapped);

    // --- frame constants ---
    u64 frameAddress = 0;
    auto* frame = static_cast<shader::FrameData*>(
        writable(m_frameData, sizeof(shader::FrameData), "frame data", &frameAddress));
    shader::FrameData f{};
    const f32 aspect = static_cast<f32>(size.x) / static_cast<f32>(size.y);
    f.viewProjection = infiniteReversedProjection(scene.camera.verticalFov, aspect, scene.camera.nearPlane) *
                       cameraRelativeView(scene.camera.orientation);
    f.inverseViewProjection = glm::inverse(f.viewProjection);
    frustumPlanes(f.viewProjection, f.frustum);
    f.sunDirection = glm::normalize(scene.sunDirection);
    f.sunIlluminance = scene.sunIlluminance;
    f.ambientLuminance = scene.ambientLuminance;
    f.exposure = 1.0f / (1.2f * std::exp2(scene.exposureEv100)); // saturation-based sensitivity
    f.time = static_cast<f32>(std::fmod(scene.time, 3600.0));
    f.frameIndex = static_cast<u32>(m_device.frameNumber());
    f.renderSize = vec2(size);
    f.debugView = static_cast<u32>(settings.debugView);
    std::memcpy(frame, &f, sizeof(f));

    // --- instances: doubles become camera-relative floats here, and only here ---
    u64 instanceAddress = 0;
    auto* gpuInstances = static_cast<shader::Instance*>(writable(
        m_instances, std::max<u64>(scene.instances.size(), 1) * sizeof(shader::Instance), "instances", &instanceAddress));
    u32 count = 0;
    m_stats.submittedTriangles = 0;
    for (const MeshInstance& i : scene.instances) {
        if (!m_meshes->alive(i.mesh) || !m_materials.get(i.material)) continue;
        const vec3 p(i.position - scene.camera.position);
        const mat3 m = glm::mat3_cast(i.orientation);
        shader::Instance g{};
        const mat3 scaled(m[0] * i.scale.x, m[1] * i.scale.y, m[2] * i.scale.z);
        g.row0 = vec4(scaled[0].x, scaled[1].x, scaled[2].x, p.x);
        g.row1 = vec4(scaled[0].y, scaled[1].y, scaled[2].y, p.y);
        g.row2 = vec4(scaled[0].z, scaled[1].z, scaled[2].z, p.z);
        g.mesh = i.mesh.index;
        g.material = i.material.index;
        g.entity = i.entity;
        g.maxScale = std::max({std::abs(i.scale.x), std::abs(i.scale.y), std::abs(i.scale.z)});
        std::memcpy(gpuInstances + count++, &g, sizeof(g));
        m_stats.submittedTriangles += m_meshes->triangles(i.mesh);
    }
    m_stats.instances = count;

    // --- passes ---
    m_graph.begin();
    const auto hdr = m_graph.createTexture({.width = size.x, .height = size.y, .format = kHdrFormat, .name = "hdr"});
    const auto depth =
        m_graph.createTexture({.width = size.x, .height = size.y, .format = kDepthFormat, .name = "depth"});
    const auto output =
        m_graph.createTexture({.width = size.x, .height = size.y, .format = kOutputFormat, .name = "output"});
    const auto vertices = m_graph.importBuffer("vertices", m_meshes->vertexBuffer());
    const auto indices = m_graph.importBuffer("indices", m_meshes->indexBuffer());
    const u32 capacity = std::max(1024u, std::bit_ceil(count));
    const auto draws = m_graph.createBuffer(
        {capacity * sizeof(shader::DrawCommand), gpu::MemoryKind::Gpu, "draw commands"});
    const auto drawCount = m_graph.createBuffer({sizeof(u32), gpu::MemoryKind::Gpu, "draw count"});
    const u64 meshTable = m_device.get(m_meshes->meshBuffer()).address;

    m_graph.addPass(
        "cull reset", PassKind::Transfer, [&](PassBuilder& p) { p.use(drawCount, Access::TransferWrite); },
        [=](PassContext& c) { c.cmd.fill(c.buffer(drawCount), 0); });
    m_graph.addPass(
        "cull", PassKind::Compute,
        [&](PassBuilder& p) {
            p.use(drawCount, Access::StorageReadWrite);
            p.use(draws, Access::StorageWrite);
        },
        [=, this](PassContext& c) {
            c.cmd.bind(m_cull);
            c.cmd.push(shader::CullPush{frameAddress, meshTable, instanceAddress, c.address(draws),
                                        c.address(drawCount), count, settings.gpuCulling ? 1u : 0u});
            c.cmd.dispatch((count + 63) / 64);
        });
    m_graph.addPass(
        "opaque", PassKind::Graphics,
        [&](PassBuilder& p) {
            p.color(hdr, LoadOp::Clear);
            p.depth(depth, LoadOp::Clear);
            p.use(draws, Access::IndirectRead);
            p.use(drawCount, Access::IndirectRead);
            p.use(vertices, Access::ShaderReadGraphics);
            p.use(indices, Access::IndexRead);
        },
        [=, this](PassContext& c) {
            if (count == 0) return;
            c.cmd.bind(settings.wireframe ? m_meshWire : m_mesh);
            c.cmd.push(shader::ScenePush{frameAddress, c.address(vertices), meshTable,
                                         m_device.get(m_materialBuffer).address, instanceAddress});
            c.cmd.bindIndexBuffer(c.buffer(indices));
            c.cmd.drawIndexedIndirectCount(c.buffer(draws), c.buffer(drawCount), count);
        });

    // Statistics for the overlay.
    gpu::BufferHandle& readback = m_countReadback.handle[m_device.frameSlot()];
    if (!readback) readback = m_device.createBuffer({sizeof(u32), gpu::MemoryKind::Readback, "draw count readback"});
    const auto countOut = m_graph.importBuffer("draw count readback", readback);
    m_graph.addPass(
        "read back draw count", PassKind::Transfer,
        [&](PassBuilder& p) {
            p.use(drawCount, Access::TransferRead);
            p.use(countOut, Access::TransferWrite);
        },
        [=](PassContext& c) { c.cmd.copy(c.buffer(drawCount), c.buffer(countOut), 0, 0, sizeof(u32)); });

    const SceneTargets targets{hdr, depth, frameAddress, size};
    for (const auto& hook : m_hooks) hook(m_graph, targets);

    if (!scene.debugLines.empty()) {
        u64 lineAddress = 0;
        auto* lines = static_cast<shader::LineVertex*>(
            writable(m_lines, scene.debugLines.size() * 2 * sizeof(shader::LineVertex), "debug lines", &lineAddress));
        u32 n = 0;
        for (const auto& l : scene.debugLines)
            for (const dvec3& end : {l.from, l.to})
                lines[n++] = {vec3(end - scene.camera.position), glm::packUnorm4x8(l.color)};
        m_graph.addPass(
            "debug lines", PassKind::Graphics,
            [&](PassBuilder& p) {
                p.color(hdr, LoadOp::Load);
                p.depthTestOnly(depth);
            },
            [=, this](PassContext& c) {
                c.cmd.bind(m_line);
                c.cmd.push(shader::LinePush{frameAddress, lineAddress});
                c.cmd.draw(n);
            });
    }

    m_graph.addPass(
        "tonemap", PassKind::Compute,
        [&](PassBuilder& p) {
            p.use(hdr, Access::SampledCompute);
            p.use(output, Access::StorageWrite);
        },
        [=, this](PassContext& c) {
            c.cmd.bind(m_tonemap);
            c.cmd.push(shader::TonemapPush{frameAddress, c.sampled(hdr), c.storage(output)});
            c.cmd.dispatchPixels(size.x, size.y);
        });
    if (m_overlay)
        m_graph.addPass(
            "overlay", PassKind::Graphics, [&](PassBuilder& p) { p.color(output, LoadOp::Load); }, m_overlay);

    if (!m_screenshotPath.empty()) {
        const auto buffer =
            m_device.createBuffer({u64{size.x} * size.y * 4, gpu::MemoryKind::Readback, "screenshot"});
        m_screenshots.push_back({std::move(m_screenshotPath), buffer, size, m_device.frameNumber()});
        m_screenshotPath.clear();
        const auto shot = m_graph.importBuffer("screenshot", buffer);
        m_graph.addPass(
            "screenshot", PassKind::Transfer,
            [&](PassBuilder& p) {
                p.use(output, Access::TransferRead);
                p.use(shot, Access::TransferWrite);
            },
            [=](PassContext& c) {
                VkBufferImageCopy region{};
                region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                region.imageExtent = {size.x, size.y, 1};
                vkCmdCopyImageToBuffer(c.cmd.vk(), c.device.get(c.texture(output)).image,
                                       VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, c.device.get(c.buffer(shot)).buffer, 1,
                                       &region);
            });
    }
    m_graph.addPass(
        "present", PassKind::Transfer,
        [&](PassBuilder& p) {
            p.use(output, Access::TransferRead);
            p.sideEffect();
        },
        [=](PassContext& c) { c.device.blitToSwapchain(c.cmd, c.texture(output)); });
    m_graph.execute(cmd);
}

void Renderer::finishScreenshots(bool wait) {
    if (m_screenshots.empty()) return;
    if (wait) m_device.waitIdle();
    std::erase_if(m_screenshots, [&](const Screenshot& s) {
        if (!wait && m_device.frameNumber() < s.frame + gpu::kFramesInFlight) return false;
        const auto* pixels = static_cast<const u8*>(m_device.get(s.buffer).mapped);
        const Status saved = savePng(s.path, s.size, std::span(pixels, size_t{s.size.x} * s.size.y * 4));
        if (saved.ok()) LOG_INFO("render", "saved {}", s.path);
        else LOG_ERROR("render", "{}", saved.error());
        m_device.destroy(s.buffer);
        return true;
    });
}

} // namespace exo::render
