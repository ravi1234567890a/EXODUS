#include "render/water_renderer.h"

#include "render/camera.h"
#include "render/terrain_renderer.h"
#include "terrain/patch_mesher.h"

#include <algorithm>
#include <cstring>

namespace exo::render {

static_assert(sizeof(shader::WaterGpuVertex) == sizeof(terrain::WaterVertex));

WaterRenderer::WaterRenderer(gpu::Device& device)
    : m_device(device), m_view(device, "water view"), m_waves(device, "water waves"),
      m_instances(device, "water instances") {}

WaterRenderer::~WaterRenderer() {
    m_patches.forEach([&](WaterPatchHandle, Entry& e) { m_device.destroy(e.vertices); });
    m_device.destroy(m_indices);
}

void WaterRenderer::setTopology(u32 cells) {
    EXO_ASSERT(m_patches.size() == 0, "topology changed while patches exist");
    const std::vector<u32> indices = terrain::patchIndices(cells);
    m_cells = cells;
    m_surfaceIndices = 6 * cells * cells; // skirts would show through the water
    m_device.destroy(m_indices);
    m_indices = m_device.createBuffer({m_surfaceIndices * sizeof(u32), gpu::MemoryKind::Gpu, "water indices"});
    m_device.upload<u32>(m_indices, 0, std::span(indices).first(m_surfaceIndices));
}

WaterPatchHandle WaterRenderer::upload(const terrain::WaterPatch& patch) {
    Entry e;
    e.origin = patch.origin;
    e.spacing = patch.spacing;
    e.radius = static_cast<f32>(patch.boundingRadius);
    if (!patch.vertices.empty()) {
        EXO_ASSERT(patch.vertices.size() == terrain::patchVertexCount(m_cells), "water patch does not fit the topology");
        const u64 bytes = patch.vertices.size() * sizeof(terrain::WaterVertex);
        e.vertices = m_device.createBuffer({bytes, gpu::MemoryKind::Gpu, "water patch"});
        m_device.upload<terrain::WaterVertex>(e.vertices, 0, patch.vertices);
        m_bytes += bytes;
    }
    return m_patches.insert(std::move(e));
}

void WaterRenderer::remove(WaterPatchHandle h) {
    bool found = false;
    const Entry e = m_patches.remove(h, &found);
    if (!found || !e.vertices) return;
    m_bytes -= m_device.get(e.vertices).desc.size;
    m_device.destroy(e.vertices); // the device waits for frames in flight
}

WaterRenderer::Prepared WaterRenderer::prepare(const WaterScene& scene, const dvec3& camera,
                                               const mat4& viewProjection) {
    Prepared out;
    if (scene.items.empty()) return out;
    vec4 planes[5];
    frustumPlanes(viewProjection, planes);
    const dmat3 rotation = glm::mat3_cast(scene.orientation);
    const mat3 r(rotation);

    std::vector<std::pair<f32, shader::WaterInstance>> visible;
    visible.reserve(scene.items.size());
    for (const WaterScene::Item& item : scene.items) {
        const Entry* e = m_patches.get(item.patch);
        if (!e || !e->vertices || !item.lod.aboveHorizon) continue;
        const vec3 offset(scene.center + rotation * e->origin - camera); // doubles up to here
        bool outside = false;
        for (const vec4& p : planes) outside = outside || glm::dot(vec3(p), offset) + p.w < -e->radius;
        if (outside) continue;
        shader::WaterInstance w{};
        w.row0 = vec4(r[0].x, r[1].x, r[2].x, offset.x);
        w.row1 = vec4(r[0].y, r[1].y, r[2].y, offset.y);
        w.row2 = vec4(r[0].z, r[1].z, r[2].z, offset.z);
        w.vertices = m_device.get(e->vertices).address;
        w.wrappedOrigin = terrain::waterWrap(e->origin);
        w.spacing = static_cast<f32>(e->spacing);
        w.origin = vec3(e->origin);
        w.morphStart = item.lod.morphStart;
        w.morphEnd = item.lod.morphEnd;
        packMorphLimits(item.lod, w.morphLimits);
        visible.emplace_back(glm::length(offset) - e->radius, w);
    }
    if (visible.empty()) return out;
    std::stable_sort(visible.begin(), visible.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    auto* instances = m_instances.write<shader::WaterInstance>(visible.size());
    for (const auto& v : visible) std::memcpy(instances + out.count++, &v.second, sizeof(v.second));
    std::memcpy(m_waves.write<shader::WaterWaves>(1), &scene.waves, sizeof(scene.waves));

    shader::WaterView view{};
    view.instances = m_instances.address();
    view.waves = m_waves.address();
    view.cameraElevation = static_cast<f32>(scene.morph.cameraRadius - scene.morph.planetRadius);
    view.planetRadius = static_cast<f32>(scene.morph.planetRadius);
    view.lodScale = static_cast<f32>(scene.morph.lodRadius / scene.morph.cameraRadius * scene.morph.lodRadius);
    view.clearance = static_cast<f32>(scene.morph.clearance);
    view.seaLevel = static_cast<f32>(scene.seaLevel);
    view.cells = m_cells;
    std::memcpy(m_view.write<shader::WaterView>(1), &view, sizeof(view));
    out.view = m_view.address();
    return out;
}

void WaterRenderer::draw(gpu::CommandList& cmd, const Prepared& prepared) const {
    cmd.bindIndexBuffer(m_indices);
    for (u32 i = 0; i < prepared.count; ++i) cmd.drawIndexed(m_surfaceIndices, i);
}

} // namespace exo::render
