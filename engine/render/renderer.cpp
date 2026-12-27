#include "render/renderer.h"

#include "platform/image_io.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <glm/gtc/packing.hpp>
#include <utility>

namespace exo::render {
namespace {
constexpr u32 kMaxMaterials = 4096;
constexpr u32 kMaxVertices = 6u << 20; // 192 MiB
constexpr u32 kMaxIndices = 24u << 20; // 96 MiB
constexpr u32 kMaxMeshes = 65536;
constexpr u32 kViews = 1 + shader::SHADOW_CASCADES; // the camera, then the cascades
constexpr u32 kCounters = 3 * kViews;               // per view: meshes, terrain patches, foliage
constexpr f32 kMissingTextureTint = 0.35f;
constexpr u32 kJitterSamples = 16;

// The low-discrepancy sequence of Halton, which fills a pixel evenly.
f32 halton(u32 index, u32 base) {
    f32 result = 0.0f, part = 1.0f;
    for (; index > 0; index /= base) {
        part /= static_cast<f32>(base);
        result += part * static_cast<f32>(index % base);
    }
    return result;
}
} // namespace

Result<std::unique_ptr<Renderer>> Renderer::create(gpu::Device& device, JobSystem* jobs) {
    std::unique_ptr<Renderer> r(new Renderer(device));
    r->m_meshes = std::make_unique<MeshPool>(device, kMaxVertices, kMaxIndices, kMaxMeshes);
    r->m_terrain = std::make_unique<TerrainRenderer>(device);
    r->m_water = std::make_unique<WaterRenderer>(device);
    r->m_textures = std::make_unique<TextureStreamer>(device, jobs);
    if (device.caps().deviceLocalBytes > 0) // leave room for render targets and geometry on small cards
        r->m_textures->setBudget(std::min<u64>(u64{2048} << 20, device.caps().deviceLocalBytes / 4));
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
    r->m_atmosphere = take(device.createComputePipeline("atmosphere.comp"));
    r->m_antiAlias = take(device.createComputePipeline("antialias.comp"));
    r->m_clouds = take(device.createComputePipeline("clouds.comp"));
    r->m_occlusion = take(device.createComputePipeline("occlusion.comp"));
    r->m_transmittance = take(device.createComputePipeline("atmosphere_transmittance.comp"));
    r->m_multiScattering = take(device.createComputePipeline("atmosphere_multiscatter.comp"));
    r->m_skyLight = take(device.createComputePipeline("atmosphere_skylight.comp"));
    constexpr uvec2 kTableSizes[3] = {{256, 64}, {32, 32}, {64, 32}}; // as in atmosphere.glsl
    for (u32 i = 0; i < 3; ++i)
        r->m_airTables[i] = device.createTexture({.width = kTableSizes[i].x,
                                                  .height = kTableSizes[i].y,
                                                  .format = kHdrFormat,
                                                  .usage = gpu::TextureUsage::Sampled | gpu::TextureUsage::Storage,
                                                  .name = "atmosphere table"});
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
    gpu::GraphicsPipelineDesc terrain = mesh;
    terrain.name = "terrain";
    terrain.vertexShader = "terrain.vert";
    terrain.fragmentShader = "terrain.frag";
    terrain.wireframe = false;
    r->m_terrainPipeline = take(device.createGraphicsPipeline(terrain));
    terrain.name = "terrain wireframe";
    terrain.wireframe = true;
    r->m_terrainWire = take(device.createGraphicsPipeline(terrain));
    gpu::GraphicsPipelineDesc water = mesh;
    water.name = "water";
    water.vertexShader = "water.vert";
    water.fragmentShader = "water.frag";
    water.wireframe = false;
    water.blend = gpu::Blend::DualSource;
    r->m_waterPipeline = take(device.createGraphicsPipeline(water));

    gpu::GraphicsPipelineDesc shadow;
    shadow.name = "mesh shadow";
    shadow.vertexShader = "mesh_shadow.vert";
    shadow.depthFormat = kDepthFormat;
    shadow.depthClamp = true;
    shadow.depthBiasSlope = -1.5f;
    r->m_meshShadow = take(device.createGraphicsPipeline(shadow));
    gpu::GraphicsPipelineDesc foliage = mesh;
    foliage.name = "foliage";
    foliage.fragmentShader = "mesh_foliage.frag";
    foliage.wireframe = false;
    foliage.cull = gpu::Cull::None;
    r->m_foliage = take(device.createGraphicsPipeline(foliage));
    gpu::GraphicsPipelineDesc foliageShadow = shadow;
    foliageShadow.name = "foliage shadow";
    foliageShadow.vertexShader = "mesh_shadow_foliage.vert";
    foliageShadow.fragmentShader = "mesh_shadow_foliage.frag";
    foliageShadow.cull = gpu::Cull::None;
    r->m_foliageShadow = take(device.createGraphicsPipeline(foliageShadow));
    shadow.name = "terrain shadow";
    shadow.vertexShader = "terrain_shadow.vert";
    r->m_terrainShadow = take(device.createGraphicsPipeline(shadow));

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
    for (auto h : m_countReadback) m_device.destroy(h);
    m_device.destroy(m_materialBuffer);
    for (auto h : m_airTables) m_device.destroy(h);
    for (auto h : m_history) m_device.destroy(h);
}

// ---------------------------------------------------------------- materials

MaterialHandle Renderer::addMaterial(const MaterialDef& def, const MaterialTextures& textures) {
    EXO_ASSERT(m_materials.size() < kMaxMaterials, "too many materials");
    return m_materials.insert({def, textures});
}
MaterialHandle Renderer::addStreamedMaterial(const MaterialDef& def, const std::optional<vec3>& fallbackColor) {
    EXO_ASSERT(m_materials.size() < kMaxMaterials, "too many materials");
    MaterialRecord record{def, {}, true};
    record.fallbackColor = fallbackColor;
    const std::string* paths[] = {&def.baseColorTexture, &def.normalTexture, &def.ormTexture, &def.heightTexture};
    for (int i = 0; i < 4; ++i)
        if (!paths[i]->empty()) record.streamed[i] = m_textures->acquire(*paths[i]);
    return m_materials.insert(std::move(record));
}
void Renderer::updateMaterial(MaterialHandle h, const MaterialDef& def, const MaterialTextures& textures) {
    MaterialRecord* m = m_materials.get(h);
    EXO_ASSERT(m && !m->isStreamed, "stale or streamed material handle");
    m->def = def;
    m->textures = textures;
    m->dirty = true;
}
void Renderer::removeMaterial(MaterialHandle h) {
    const MaterialRecord m = m_materials.remove(h);
    for (const StreamedTextureId id : m.streamed) m_textures->release(id);
}

void Renderer::uploadMaterials() {
    m_materials.forEach([&](MaterialHandle h, MaterialRecord& r) {
        if (!std::exchange(r.dirty, false)) return;
        const gpu::TextureHandle fixed[] = {r.textures.baseColor, r.textures.normal, r.textures.orm, r.textures.height};
        const auto index = [&](int i) {
            if (r.isStreamed) return m_textures->sampledIndex(r.streamed[i]);
            return fixed[i] ? m_device.get(fixed[i]).sampledIndex : gpu::kNoTexture;
        };
        shader::Material m{};
        m.baseColor = r.def.baseColor;
        m.roughness = r.def.roughness;
        m.metallic = r.def.metallic;
        m.emissive = r.def.emissive;
        m.baseColorTexture = index(0);
        m.normalTexture = index(1);
        m.ormTexture = index(2);
        m.heightTexture = index(3);
        if (r.streamed[0] && m.baseColorTexture == gpu::kNoTexture)
            m.baseColor = r.fallbackColor ? *r.fallbackColor : m.baseColor * kMissingTextureTint;
        m.uvScale = 1.0f / r.def.tileMetres;
        m.terrainScale = terrainRepeatsPerMetre(r.def.tileMetres);
        m.heightMetres = r.def.heightMetres;
        m.alphaCutoff = r.def.alphaCutoff;
        m.twoSided = r.def.twoSided ? 1u : 0u;
        m_device.upload<shader::Material>(m_materialBuffer, u64{h.index} * sizeof(m), std::span(&m, 1));
    });
}

void Renderer::streamTextures(const RenderScene& scene, const TerrainRenderer::Prepared& terrain, f32 pixelsPerRadian) {
    constexpr f32 kUnused = 1e30f;
    m_materials.forEach([](MaterialHandle, MaterialRecord& m) { m.nearest = kUnused; });
    const auto use = [&](MaterialHandle h, f32 distance) {
        if (MaterialRecord* m = m_materials.get(h)) m->nearest = std::min(m->nearest, distance);
    };
    for (const MeshInstance& i : scene.instances) {
        if (!m_meshes->alive(i.mesh)) continue;
        const f32 scale = std::max({std::abs(i.scale.x), std::abs(i.scale.y), std::abs(i.scale.z)});
        const vec4 sphere = m_meshes->boundingSphere(i.mesh);
        const dvec3 center = i.position + dquat(i.orientation) * dvec3(vec3(sphere) * i.scale);
        use(i.material, static_cast<f32>(glm::length(center - scene.camera.position)) - sphere.w * scale);
    }
    if (terrain.count > 0) m_terrain->forEachMaterialDistance(use);
    m_materials.forEach([&](MaterialHandle, MaterialRecord& m) {
        if (!m.isStreamed || m.nearest >= kUnused) return;
        const f32 distance = std::max(m.nearest, 0.5f);
        u32 size = wantedTextureSize(m.def.tileMetres, distance, pixelsPerRadian);
        // Terrain enlarges its textures with distance, so they never shrink below this on screen.
        if (terrain.count > 0)
            size = std::max(size, wantedTextureSize(1.0f, kTerrainFirstScaleTiles / 2, pixelsPerRadian));
        for (const StreamedTextureId id : m.streamed) m_textures->want(id, size, 1.0f / distance);
    });
    const auto& changed = m_textures->update();
    if (changed.empty()) return;
    m_materials.forEach([&](MaterialHandle, MaterialRecord& m) {
        for (const StreamedTextureId id : m.streamed)
            if (id && std::find(changed.begin(), changed.end(), id) != changed.end()) m.dirty = true;
    });
}

// ---------------------------------------------------------------- frame

void Renderer::render(gpu::CommandList& cmd, const RenderScene& scene, uvec2 size) {
    m_meshes->beginFrame();

    m_terrain->beginFrame();

    // The culling result written two frames ago by this slot has reached the CPU by now.
    if (const auto h = m_countReadback[m_device.frameSlot()]; h) {
        const u32* counts = static_cast<const u32*>(m_device.get(h).mapped);
        m_stats.drawnInstances = counts[0] + counts[2];
        m_stats.drawnTerrainPatches = counts[1];
        m_stats.drawnTerrainTriangles = u64{counts[1]} * m_terrain->trianglesPerPatch();
        m_stats.shadowDraws = 0;
        for (u32 i = 3; i < kCounters; ++i) m_stats.shadowDraws += counts[i];
    }

    const u64 materials = m_device.get(m_materialBuffer).address;
    const TerrainRenderer::Prepared terrain = m_terrain->prepare(scene.terrain, scene.camera.position, materials);
    m_stats.terrainPatches = terrain.visible;
    streamTextures(scene, terrain, static_cast<f32>(size.y) / (2.0f * std::tan(scene.camera.verticalFov * 0.5f)));

    uploadMaterials();

    // --- instances: doubles become camera-relative floats here, and only here ---
    auto* gpuInstances = m_instances.write<shader::Instance>(scene.instances.size());
    const u64 instanceAddress = m_instances.address();
    u32 count = 0;
    m_stats.submittedTriangles = 0;
    u32 opaqueCount = 0; // the first instances; cut-out and two-sided ones follow
    for (const bool foliage : {false, true}) {
      if (foliage) opaqueCount = count;
      for (const MeshInstance& i : scene.instances) {
        const MaterialRecord* material = m_materials.get(i.material);
        if (!m_meshes->alive(i.mesh) || !material) continue;
        if (foliage != (material->def.twoSided || material->def.alphaCutoff > 0.0f)) continue;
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
    }
    m_stats.instances = count;

    // --- frame constants ---
    auto* frame = m_frameData.write<shader::FrameData>(1);
    const u64 frameAddress = m_frameData.address();
    shader::FrameData f{};
    const f32 aspect = static_cast<f32>(size.x) / static_cast<f32>(size.y);
    f.viewProjection = infiniteReversedProjection(scene.camera.verticalFov, aspect, scene.camera.nearPlane) *
                       cameraRelativeView(scene.camera.orientation);
    f.inverseViewProjection = glm::inverse(f.viewProjection);
    frustumPlanes(f.viewProjection, f.frustum);
    const bool antiAlias = settings.antiAliasing && settings.debugView == DebugView::Off;
    const bool history = prepareHistory(scene.camera, size, antiAlias);
    const mat4 unshifted = f.viewProjection;
    f.previousViewProjection = history ? m_previousViewProjection : unshifted;
    f.cameraMoved = history ? vec3(scene.camera.position - m_previousCamera) : vec3(0.0f);
    m_previousViewProjection = unshifted;
    m_previousCamera = scene.camera.position;
    // The first frame is not shifted, so that a single picture is the same with and without anti-aliasing.
    if (const u32 sample = m_historyFrames % kJitterSamples; antiAlias && sample > 0) {
        const vec2 pixels(halton(sample, 2) - 0.5f, halton(sample, 3) - 0.5f);
        const vec2 ndc = 2.0f * pixels / vec2(size);
        mat4 shift(1.0f);
        shift[3][0] = ndc.x;
        shift[3][1] = ndc.y;
        f.viewProjection = shift * f.viewProjection;
        // Positions are rebuilt from the depth buffer, which was drawn shifted.
        f.inverseViewProjection = glm::inverse(f.viewProjection);
        f.jitter = ndc * vec2(0.5f, -0.5f);
    }
    f.sunDirection = glm::normalize(scene.sunDirection);
    f.sunIlluminance = scene.sunIlluminance;
    f.ambientLuminance = scene.ambientLuminance;
    f.lamp = scene.lamp;
    f.stars = scene.stars ? 1u : 0u;
    f.exposure = 1.0f / (1.2f * std::exp2(scene.exposureEv100)); // saturation-based sensitivity
    f.time = static_cast<f32>(std::fmod(scene.time, 3600.0));
    f.frameIndex = static_cast<u32>(m_device.frameNumber());
    f.renderSize = vec2(size);
    f.debugView = static_cast<u32>(settings.debugView);
    f.sunAngularRadius = scene.sunAngularRadius;
    f32 shadowDistance = settings.shadows.distance;
    if (terrain.count > 0) {
        const auto& morph = scene.terrain.morph;
        f.planetCenter = vec3(scene.terrain.center - scene.camera.position);
        f.planetRadius = static_cast<f32>(morph.lodRadius); // the lowest ground, so that no valley loses the sun early
        shadowDistance = shadowDistanceAt(shadowDistance, morph.cameraRadius - morph.lodRadius);
    }
    const bool shadows = settings.shadows.enabled && count + terrain.count > 0;
    const u32 cascadeTexels = settings.shadows.atlasSize / 2;
    f.shadowAtlas = gpu::kNoTexture;
    computeCascades(scene.camera, aspect, f.sunDirection, shadowDistance, cascadeTexels, f.cascades);

    const WaterRenderer::Prepared water = m_water->prepare(scene.water, scene.camera.position, f.viewProjection);
    m_stats.waterPatches = water.count;
    if (water.count > 0 && terrain.count == 0) { // the sea alone still has a horizon
        f.planetCenter = vec3(scene.water.center - scene.camera.position);
        f.planetRadius = static_cast<f32>(scene.water.morph.lodRadius);
    }

    // --- atmosphere ---
    const AtmosphereDesc& desc = scene.atmosphere;
    f64 groundRadius = desc.groundRadius;
    dvec3 airCenter = desc.center;
    if (groundRadius <= 0.0 && terrain.count > 0) {
        groundRadius = scene.terrain.morph.planetRadius;
        airCenter = scene.terrain.center;
    } else if (groundRadius <= 0.0 && water.count > 0) {
        groundRadius = scene.water.morph.planetRadius;
        airCenter = scene.water.center;
    }
    const bool air = desc.enabled && groundRadius > 0.0;
    bool makeTables = false;
    if (air) {
        shader::Atmosphere a{};
        a.bottomRadius = static_cast<f32>(groundRadius);
        a.topRadius = static_cast<f32>(groundRadius + desc.height);
        a.rayleighScattering = desc.rayleighScattering;
        a.rayleighScaleHeight = desc.rayleighScaleHeight;
        a.mieScattering = desc.mieScattering;
        a.mieAbsorption = desc.mieAbsorption;
        a.mieScaleHeight = desc.mieScaleHeight;
        a.miePhaseG = desc.miePhaseG;
        a.ozoneAbsorption = desc.ozoneAbsorption;
        a.ozoneHeight = desc.ozoneHeight;
        a.ozoneHalfWidth = desc.ozoneHalfWidth;
        a.groundAlbedo = desc.groundAlbedo;
        // The tables depend on everything but where the planet is; a.center is still zero here.
        makeTables = !m_airReady || std::memcmp(&a, &m_air, sizeof(a)) != 0;
        m_air = a;
        a.center = vec3(airCenter - scene.camera.position);
        f.atmosphere = a;
        const CloudDesc& clouds = scene.clouds;
        if (clouds.enabled && settings.clouds && settings.debugView == DebugView::Off) {
            f.clouds.bottomRadius = static_cast<f32>(groundRadius + clouds.base);
            f.clouds.topRadius = static_cast<f32>(groundRadius + clouds.top);
            f.clouds.coverage = clouds.coverage;
            f.clouds.extinction = clouds.extinction;
            f.clouds.drift = clouds.wind * static_cast<f32>(std::fmod(scene.time, 86400.0));
            f.clouds.dither = antiAlias ? static_cast<u32>(m_device.frameNumber() % 64) : 0u;
        }
        f.transmittanceLut = m_device.get(m_airTables[0]).sampledIndex;
        f.multiScatteringLut = m_device.get(m_airTables[1]).sampledIndex;
        f.skyLightLut = m_device.get(m_airTables[2]).sampledIndex;
    }

    // --- passes ---
    std::memcpy(frame, &f, sizeof(f));
    m_graph.begin();
    const auto hdr = m_graph.createTexture({.width = size.x, .height = size.y, .format = kHdrFormat, .name = "hdr"});
    const auto depth =
        m_graph.createTexture({.width = size.x, .height = size.y, .format = kDepthFormat, .name = "depth"});
    const auto output =
        m_graph.createTexture({.width = size.x, .height = size.y, .format = kOutputFormat, .name = "output"});
    const auto vertices = m_graph.importBuffer("vertices", m_meshes->vertexBuffer());
    const auto indices = m_graph.importBuffer("indices", m_meshes->indexBuffer());
    const auto shadowAtlas = m_graph.createTexture({.width = settings.shadows.atlasSize,
                                                    .height = settings.shadows.atlasSize,
                                                    .format = kDepthFormat,
                                                    .name = "shadow atlas"});
    // One buffer of draw commands: for every view first the meshes, then the terrain patches.
    const u32 capacity = std::max(1024u, std::bit_ceil(count));
    const u32 terrainCapacity = std::max(256u, std::bit_ceil(terrain.count));
    const u32 perView = capacity + terrainCapacity;
    const auto draws = m_graph.createBuffer(
        {u64{kViews} * perView * sizeof(shader::DrawCommand), gpu::MemoryKind::Gpu, "draw commands"});
    const auto drawCounts = m_graph.createBuffer({kCounters * sizeof(u32), gpu::MemoryKind::Gpu, "draw counts"});
    const u64 meshTable = m_device.get(m_meshes->meshBuffer()).address;
    const u32 views = shadows ? kViews : 1;
    const std::array<f32, shader::SHADOW_CASCADES> cascadeTexel = {
        f.cascades[0].texelMetres, f.cascades[1].texelMetres, f.cascades[2].texelMetres, f.cascades[3].texelMetres};

    // Draws what culling left of one view.
    const u32 foliageCount = count - opaqueCount;
    const auto drawMeshes = [=, this](PassContext& c, u32 view, gpu::PipelineHandle pipeline,
                                      gpu::PipelineHandle foliage) {
        if (count == 0) return;
        c.cmd.bindIndexBuffer(m_meshes->indexBuffer());
        const auto draw = [&](gpu::PipelineHandle p, u32 first, u32 instances, u32 counter) {
            if (instances == 0) return;
            c.cmd.bind(p);
            c.cmd.push(shader::ScenePush{frameAddress, m_device.get(m_meshes->vertexBuffer()).address, meshTable,
                                         materials, instanceAddress, view - 1});
            c.cmd.drawIndexedIndirectCount(c.buffer(draws), c.buffer(drawCounts), instances,
                                           (u64{view} * perView + first) * sizeof(shader::DrawCommand),
                                           (3 * view + counter) * sizeof(u32));
            ++m_stats.drawCalls;
        };
        draw(pipeline, 0, opaqueCount, 0);
        draw(foliage, opaqueCount, foliageCount, 2);
    };
    const auto drawTerrain = [=, this](PassContext& c, u32 view, gpu::PipelineHandle pipeline) {
        if (terrain.count == 0) return;
        c.cmd.bind(pipeline);
        c.cmd.push(shader::TerrainPush{frameAddress, terrain.view, view - 1});
        c.cmd.bindIndexBuffer(terrain.indices);
        c.cmd.drawIndexedIndirectCount(c.buffer(draws), c.buffer(drawCounts), terrain.count,
                                       (u64{view} * perView + capacity) * sizeof(shader::DrawCommand),
                                       (3 * view + 1) * sizeof(u32));
        ++m_stats.drawCalls;
    };
    m_stats.drawCalls = 0;

    m_graph.addPass(
        "cull reset", PassKind::Transfer, [&](PassBuilder& p) { p.use(drawCounts, Access::TransferWrite); },
        [=](PassContext& c) { c.cmd.fill(c.buffer(drawCounts), 0); });
    m_graph.addPass(
        "cull", PassKind::Compute,
        [&](PassBuilder& p) {
            p.use(drawCounts, Access::StorageReadWrite);
            p.use(draws, Access::StorageWrite);
        },
        [=, this](PassContext& c) {
            c.cmd.bind(m_cull);
            for (u32 view = 0; view < views; ++view) {
                const u64 planes = frameAddress + (view == 0 ? offsetof(shader::FrameData, frustum)
                                                             : offsetof(shader::FrameData, cascades) +
                                                                   (view - 1) * sizeof(shader::ShadowCascade) +
                                                                   offsetof(shader::ShadowCascade, planes));
                const u32 enabled = settings.gpuCulling ? 1u : 0u;
                const f32 smallest = view == 0 ? 0.0f : cascadeTexel[view - 1]; // thinner than its shadow's texels
                const u64 commands = c.address(draws) + u64{view} * perView * sizeof(shader::DrawCommand);
                const u64 counts = c.address(drawCounts) + 3 * view * sizeof(u32);
                const u32 patches = view == 0 ? terrain.visible : terrain.count;
                c.cmd.push(shader::CullPush{planes, meshTable, instanceAddress, commands, counts, opaqueCount, enabled,
                                            smallest, 0});
                c.cmd.dispatch((opaqueCount + 63) / 64);
                c.cmd.push(shader::CullPush{planes, meshTable, instanceAddress,
                                            commands + opaqueCount * sizeof(shader::DrawCommand),
                                            counts + 2 * sizeof(u32), foliageCount, enabled, smallest, opaqueCount});
                c.cmd.dispatch((foliageCount + 63) / 64);
                c.cmd.push(shader::CullPush{planes, terrain.meshes, terrain.instances,
                                            commands + capacity * sizeof(shader::DrawCommand), counts + sizeof(u32),
                                            patches, enabled, smallest, 0});
                c.cmd.dispatch((patches + 63) / 64);
            }
        });
    if (shadows)
        m_graph.addPass(
            "sun shadows", PassKind::Graphics,
            [&](PassBuilder& p) {
                p.depth(shadowAtlas, LoadOp::Clear);
                p.use(draws, Access::IndirectRead);
                p.use(drawCounts, Access::IndirectRead);
                p.use(vertices, Access::ShaderReadGraphics);
                p.use(indices, Access::IndexRead);
            },
            [=, this](PassContext& c) {
                for (u32 i = 0; i < shader::SHADOW_CASCADES; ++i) {
                    c.cmd.setViewport(ivec2(i & 1, i >> 1) * static_cast<i32>(cascadeTexels), uvec2(cascadeTexels));
                    drawMeshes(c, i + 1, m_meshShadow, m_foliageShadow);
                    drawTerrain(c, i + 1, m_terrainShadow);
                }
            });
    // The tables are made again only when the air changes.
    TextureRef tables[3];
    if (air) {
        const Access before = m_airReady ? Access::SampledGraphics : Access::None;
        const char* const names[3] = {"transmittance", "multiple scattering", "sky light"};
        const gpu::PipelineHandle pipelines[3] = {m_transmittance, m_multiScattering, m_skyLight};
        const uvec2 sizes[3] = {{256, 64}, {32, 32}, {64, 32}};
        for (u32 i = 0; i < 3; ++i)
            tables[i] = m_graph.importTexture(names[i], m_airTables[i], before, Access::SampledGraphics);
        if (makeTables) {
            for (u32 i = 0; i < 3; ++i)
                m_graph.addPass(
                    names[i], PassKind::Compute,
                    [&](PassBuilder& p) {
                        for (u32 earlier = 0; earlier < i; ++earlier) p.use(tables[earlier], Access::SampledCompute);
                        p.use(tables[i], Access::StorageWrite);
                    },
                    [=, this, table = tables[i], pipeline = pipelines[i], extent = sizes[i]](PassContext& c) {
                        c.cmd.bind(pipeline);
                        c.cmd.push(shader::AtmosphereLutPush{frameAddress, c.storage(table)});
                        c.cmd.dispatchPixels(extent.x, extent.y);
                    });
            m_airReady = true;
        }
    }
    m_graph.addPass(
        "opaque", PassKind::Graphics,
        [&](PassBuilder& p) {
            p.color(hdr, LoadOp::Clear);
            p.depth(depth, LoadOp::Clear);
            p.use(draws, Access::IndirectRead);
            p.use(drawCounts, Access::IndirectRead);
            p.use(vertices, Access::ShaderReadGraphics);
            p.use(indices, Access::IndexRead);
            if (shadows) p.use(shadowAtlas, Access::SampledGraphics);
            if (air)
                for (const TextureRef t : tables) p.use(t, Access::SampledGraphics);
        },
        [=, this](PassContext& c) {
            // The atlas is a graph resource, so its index is known only now; nothing on the GPU has read this yet.
            if (shadows) frame->shadowAtlas = c.sampled(shadowAtlas);
            drawMeshes(c, 0, settings.wireframe ? m_meshWire : m_mesh,
                       settings.wireframe ? m_meshWire : m_foliage);
            drawTerrain(c, 0, settings.wireframe ? m_terrainWire : m_terrainPipeline);
        });

    // Statistics for the overlay.
    gpu::BufferHandle& readback = m_countReadback[m_device.frameSlot()];
    if (!readback) {
        readback = m_device.createBuffer({kCounters * sizeof(u32), gpu::MemoryKind::Readback, "draw count readback"});
        std::memset(m_device.get(readback).mapped, 0, kCounters * sizeof(u32));
    }
    const auto countOut = m_graph.importBuffer("draw count readback", readback);
    m_graph.addPass(
        "read back draw counts", PassKind::Transfer,
        [&](PassBuilder& p) {
            p.use(drawCounts, Access::TransferRead);
            p.use(countOut, Access::TransferWrite);
        },
        [=](PassContext& c) { c.cmd.copy(c.buffer(drawCounts), c.buffer(countOut), 0, 0, kCounters * sizeof(u32)); });

    const bool occluded = settings.ambientOcclusion && settings.debugView == DebugView::Off && count + terrain.count > 0;
    TextureRef occlusion;
    if (occluded) {
        const uvec2 half = (size + 1u) / 2u;
        occlusion =
            m_graph.createTexture({.width = half.x, .height = half.y, .format = Format::R8Unorm, .name = "occlusion"});
        const f32 radius = settings.occlusionRadius;
        const u32 dither = antiAlias ? static_cast<u32>(m_device.frameNumber() % 64) : 0u;
        m_graph.addPass(
            "ambient occlusion", PassKind::Compute,
            [&](PassBuilder& p) {
                p.use(depth, Access::SampledCompute);
                p.use(occlusion, Access::StorageWrite);
            },
            [=, this](PassContext& c) {
                c.cmd.bind(m_occlusion);
                c.cmd.push(shader::OcclusionPush{frameAddress, c.sampled(depth), c.storage(occlusion), radius, dither});
                c.cmd.dispatchPixels(half.x, half.y);
            });
    }

    // The sea goes over the land and its bed, and under the air.
    if (water.count > 0)
        m_graph.addPass(
            "water", PassKind::Graphics,
            [&](PassBuilder& p) {
                p.color(hdr, LoadOp::Load);
                p.depth(depth, LoadOp::Load);
                if (shadows) p.use(shadowAtlas, Access::SampledGraphics);
                if (air)
                    for (const TextureRef t : tables) p.use(t, Access::SampledGraphics);
            },
            [=, this](PassContext& c) {
                c.cmd.bind(m_waterPipeline);
                c.cmd.push(shader::WaterPush{frameAddress, water.view});
                m_water->draw(c.cmd, water);
            });

    // The air goes over the finished surfaces; what follows draws over the result.
    TextureRef lit = hdr;
    if ((air || occluded || scene.stars) && settings.debugView == DebugView::Off) {
        lit = m_graph.createTexture({.width = size.x, .height = size.y, .format = kHdrFormat, .name = "lit"});
        TextureRef clouds;
        const bool cloudy = f.clouds.bottomRadius > 0.0f; // only with air
        if (cloudy) {
            const uvec2 half = (size + 1u) / 2u;
            clouds = m_graph.createTexture({.width = half.x, .height = half.y, .format = kHdrFormat, .name = "clouds"});
            m_graph.addPass(
                "clouds", PassKind::Compute,
                [&](PassBuilder& p) {
                    p.use(depth, Access::SampledCompute);
                    for (const TextureRef t : tables) p.use(t, Access::SampledCompute);
                    p.use(clouds, Access::StorageWrite);
                },
                [=, this](PassContext& c) {
                    c.cmd.bind(m_clouds);
                    c.cmd.push(shader::CloudPush{frameAddress, c.sampled(depth), c.storage(clouds)});
                    c.cmd.dispatchPixels(half.x, half.y);
                });
        }
        m_graph.addPass(
            "atmosphere", PassKind::Compute,
            [&](PassBuilder& p) {
                p.use(hdr, Access::SampledCompute);
                p.use(depth, Access::SampledCompute);
                if (air)
                    for (const TextureRef t : tables) p.use(t, Access::SampledCompute);
                if (occluded) p.use(occlusion, Access::SampledCompute);
                if (cloudy) p.use(clouds, Access::SampledCompute);
                p.use(lit, Access::StorageWrite);
            },
            [=, this](PassContext& c) {
                c.cmd.bind(m_atmosphere);
                c.cmd.push(shader::AtmospherePush{frameAddress, c.sampled(hdr), c.sampled(depth), c.storage(lit),
                                                  cloudy ? c.sampled(clouds) : gpu::kNoTexture,
                                                  occluded ? c.sampled(occlusion) : gpu::kNoTexture});
                c.cmd.dispatchPixels(size.x, size.y);
            });
    }

    const SceneTargets targets{lit, depth, frameAddress, size};
    for (const auto& hook : m_hooks) hook(m_graph, targets);

    // Debug lines come after it, so that they stay crisp.
    if (antiAlias) {
        const u32 to = m_historyFrames & 1u;
        const TextureRef next = m_graph.importTexture("history", m_history[to], Access::None, Access::SampledCompute);
        TextureRef last;
        if (history)
            last = m_graph.importTexture("last history", m_history[1 - to], Access::SampledCompute,
                                         Access::SampledCompute);
        m_graph.addPass(
            "anti-aliasing", PassKind::Compute,
            [&](PassBuilder& p) {
                p.use(lit, Access::SampledCompute);
                p.use(depth, Access::SampledCompute);
                if (history) p.use(last, Access::SampledCompute);
                p.use(next, Access::StorageWrite);
            },
            [=, this, scene = lit](PassContext& c) {
                c.cmd.bind(m_antiAlias);
                c.cmd.push(shader::AntiAliasPush{frameAddress, c.sampled(scene), c.sampled(depth),
                                                 history ? c.sampled(last) : gpu::kNoTexture, c.storage(next)});
                c.cmd.dispatchPixels(size.x, size.y);
            });
        lit = next;
        ++m_historyFrames;
    }

    if (!scene.debugLines.empty()) {
        auto* lines = m_lines.write<shader::LineVertex>(scene.debugLines.size() * 2);
        const u64 lineAddress = m_lines.address();
        u32 n = 0;
        for (const auto& l : scene.debugLines)
            for (const dvec3& end : {l.from, l.to})
                lines[n++] = {vec3(end - scene.camera.position), glm::packUnorm4x8(l.color)};
        m_graph.addPass(
            "debug lines", PassKind::Graphics,
            [&](PassBuilder& p) {
                p.color(lit, LoadOp::Load);
                p.depthTestOnly(depth);
            },
            [=, this](PassContext& c) {
                c.cmd.bind(m_line);
                c.cmd.push(shader::LinePush{frameAddress, lineAddress});
                c.cmd.draw(n);
            });
    }

    const ColorGrade grade = settings.debugView == DebugView::Off ? scene.grade : ColorGrade{};
    m_graph.addPass(
        "tonemap", PassKind::Compute,
        [&](PassBuilder& p) {
            p.use(lit, Access::SampledCompute);
            p.use(output, Access::StorageWrite);
        },
        [=, this](PassContext& c) {
            c.cmd.bind(m_tonemap);
            c.cmd.push(shader::TonemapPush{frameAddress, c.sampled(lit), c.storage(output), grade.tint, grade.saturation,
                                           grade.shadowLift});
            c.cmd.dispatchPixels(size.x, size.y);
        });
    if (m_overlay)
        m_graph.addPass(
            "overlay", PassKind::Graphics, [&](PassBuilder& p) { p.color(output, LoadOp::Load); }, m_overlay);

    if (m_captureRequest) {
        const auto buffer = m_device.createBuffer({u64{size.x} * size.y * 4, gpu::MemoryKind::Readback, "screenshot"});
        m_screenshots.push_back({std::move(m_captureRequest), buffer, size, m_device.frameNumber()});
        m_captureRequest = nullptr;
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

bool Renderer::prepareHistory(const Camera& camera, uvec2 size, bool wanted) {
    if (!wanted || size != m_historySize) {
        for (auto& h : m_history) {
            m_device.destroy(h);
            h = {};
        }
        m_historySize = uvec2(0);
        m_historyFrames = 0;
    }
    if (!wanted) return false;
    if (!m_history[0]) {
        for (auto& h : m_history)
            h = m_device.createTexture({.width = size.x,
                                        .height = size.y,
                                        .format = kHdrFormat,
                                        .usage = gpu::TextureUsage::Sampled | gpu::TextureUsage::Storage |
                                                 gpu::TextureUsage::ColorTarget, // for the debug lines
                                        .name = "anti-aliasing history"});
        m_historySize = size;
    }
    // A camera in another reference frame has positions that cannot be compared with the last ones.
    if (camera.frame != m_previousFrame) m_historyFrames = 0;
    m_previousFrame = camera.frame;
    return m_historyFrames > 0;
}

void Renderer::requestScreenshot(std::string path) {
    requestCapture([path = std::move(path)](uvec2 size, std::span<const u8> pixels) {
        const Status saved = savePng(path, size, pixels);
        if (saved.ok())
            LOG_INFO("render", "saved {}", path);
        else
            LOG_ERROR("render", "{}", saved.error());
    });
}

void Renderer::finishScreenshots(bool wait) {
    if (m_screenshots.empty()) return;
    if (wait) m_device.waitIdle();
    std::erase_if(m_screenshots, [&](const Screenshot& s) {
        if (!wait && m_device.frameNumber() < s.frame + gpu::kFramesInFlight) return false;
        const auto* pixels = static_cast<const u8*>(m_device.get(s.buffer).mapped);
        s.done(s.size, std::span(pixels, size_t{s.size.x} * s.size.y * 4));
        m_device.destroy(s.buffer);
        return true;
    });
}

} // namespace exo::render
