#include "render/terrain_renderer.h"

#include "render/mesh_pool.h"
#include "terrain/patch_mesher.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <glm/gtc/packing.hpp>
#include <numeric>

namespace exo::render {

f32 terrainRepeatsPerMetre(f32 tileMetres) {
    constexpr f64 kCoarsest = kLargestTextureScale / kTextureWrap; // repeats once in kTextureWrap when enlarged fully
    return static_cast<f32>(std::max(std::round(1.0 / f64{tileMetres} / kCoarsest), 1.0) * kCoarsest);
}

// ---------------------------------------------------------------- packing

PackedTerrainPatch packTerrainPatch(const TerrainPatch& patch) {
    PackedTerrainPatch out;

    // The palette: the strongest biomes of the whole patch.
    std::array<u32, 256> total{};
    for (const TerrainVertex& v : patch.vertices)
        for (int k = 0; k < 4; ++k) total[v.biomes[k]] += v.weights[k];
    std::array<u8, 256> order;
    std::iota(order.begin(), order.end(), u8{0});
    std::stable_sort(order.begin(), order.end(), [&](u8 a, u8 b) { return total[a] > total[b]; });
    std::array<u8, 256> entryOf;
    entryOf.fill(0xFF);
    while (out.paletteSize < shader::TERRAIN_PALETTE && total[order[out.paletteSize]] > 0) {
        const u8 biome = order[out.paletteSize];
        entryOf[biome] = static_cast<u8>(out.paletteSize);
        out.palette[out.paletteSize++] = biome;
    }

    f32 reach = 0.0f, morphReach = 0.0f;
    for (const TerrainVertex& v : patch.vertices) {
        const vec3 p = glm::abs(v.position), m = glm::abs(v.morphOffset);
        reach = std::max({reach, p.x, p.y, p.z});
        morphReach = std::max({morphReach, m.x, m.y, m.z});
    }
    out.positionScale = std::max(reach, 1e-6f);
    out.morphScale = std::max(morphReach, 1e-6f);
    out.elevationMin = patch.minElevation;
    out.elevationRange = std::max(patch.maxElevation - patch.minElevation, 1e-3f);

    out.vertices.reserve(patch.vertices.size());
    for (const TerrainVertex& v : patch.vertices) {
        const vec3 p = v.position / out.positionScale, m = v.morphOffset / out.morphScale;
        u32 kept[4] = {}, entries = 0, sum = 0;
        for (int k = 0; k < 4; ++k) {
            const u8 entry = entryOf[v.biomes[k]];
            if (entry == 0xFF || v.weights[k] == 0) continue;
            kept[k] = v.weights[k];
            sum += kept[k];
            entries |= u32{entry} << (4 * k);
        }
        // Weights of dropped biomes go to the others in proportion, and rounding to the first kept one.
        u32 weights = 0, assigned = 0;
        int strongest = 0;
        for (int k = 0; k < 4; ++k)
            if (kept[k] > kept[strongest]) strongest = k;
        for (int k = 0; k < 4 && sum > 0; ++k) assigned += kept[k] = kept[k] * 255 / sum;
        kept[strongest] += 255 - assigned; // all of it for entry 0 if every biome was dropped
        for (int k = 0; k < 4; ++k) weights |= kept[k] << (8 * k);

        const f32 elevation = (v.elevation - out.elevationMin) / out.elevationRange;
        out.vertices.push_back({glm::packSnorm2x16(vec2(p.x, p.y)),
                                u32{glm::packSnorm1x16(p.z)} | u32{glm::packUnorm1x16(elevation)} << 16,
                                packOctahedral(v.normal), glm::packSnorm2x16(vec2(m.x, m.y)),
                                u32{glm::packSnorm1x16(m.z)} | entries << 16, packOctahedral(v.morphNormal), weights});
    }
    return out;
}

void packMorphLimits(const terrain::DrawnPatch& patch, u32 (&out)[5]) {
    terrain::MorphClamp limits[10];
    limits[0] = patch.interior;
    std::copy(patch.edges.begin(), patch.edges.end(), limits + 1);
    std::copy(patch.corners.begin(), patch.corners.end(), limits + 5);
    if (patch.id.level == 0) std::fill(std::begin(limits), std::end(limits), terrain::MorphClamp{0, 0}); // no parent
    for (int i = 0; i < 5; ++i)
        out[i] =
            glm::packUnorm4x8(vec4(limits[2 * i].lo, limits[2 * i].hi, limits[2 * i + 1].lo, limits[2 * i + 1].hi));
}

// ---------------------------------------------------------------- storage

TerrainRenderer::TerrainRenderer(gpu::Device& device)
    : m_device(device), m_view(device, "terrain view"), m_instances(device, "terrain instances"),
      m_terrainInstances(device, "terrain details"), m_meshes(device, "terrain bounds") {}

TerrainRenderer::~TerrainRenderer() {
    for (const Block& b : m_blocks) m_device.destroy(b.buffer);
    m_device.destroy(m_indices);
    m_device.destroy(m_biomeBuffer);
}

void TerrainRenderer::setTopology(u32 cells) {
    // Asked again for what is there, as when the world is rebuilt while removed patches are still being retired.
    if (cells == m_cells && m_indices) return;
    EXO_ASSERT(m_patches.size() == 0 && m_retired.empty(), "topology changed while patches exist");
    const std::vector<u32> indices = terrain::patchIndices(cells);
    m_cells = cells;
    m_vertexCount = terrain::patchVertexCount(cells);
    m_indexCount = static_cast<u32>(indices.size());
    m_device.destroy(m_indices);
    m_indices = m_device.createBuffer({indices.size() * sizeof(u32), gpu::MemoryKind::Gpu, "terrain indices"});
    m_device.upload<u32>(m_indices, 0, indices);
}

void TerrainRenderer::setBiomes(std::span<const BiomeMaterials> biomes) {
    m_biomes.assign(biomes.begin(), biomes.end());
    m_biomeDistance.assign(biomes.size(), kUnused);
    std::vector<shader::TerrainBiome> table;
    for (const BiomeMaterials& b : biomes) {
        EXO_ASSERT(b.flat && b.steep && b.slopeEnd > b.slopeStart, "biome {} is incomplete", table.size());
        table.push_back({b.flat.index, b.steep.index, b.slopeStart, b.slopeEnd});
    }
    m_device.destroy(m_biomeBuffer);
    m_biomeBuffer =
        m_device.createBuffer({table.size() * sizeof(shader::TerrainBiome), gpu::MemoryKind::Gpu, "terrain biomes"});
    m_device.upload<shader::TerrainBiome>(m_biomeBuffer, 0, table);
}

Result<TerrainPatchHandle> TerrainRenderer::upload(const TerrainPatch& patch) {
    EXO_ASSERT(patch.vertices.size() == m_vertexCount, "patch has {} vertices, the topology {}", patch.vertices.size(),
               m_vertexCount);
    // The fullest block with room, so that others can empty and be returned.
    u32 block = ~0u, unusedEntry = ~0u;
    u64 reserved = 0;
    for (u32 i = 0; i < m_blocks.size(); ++i) {
        const Block& b = m_blocks[i];
        if (!b.buffer) {
            unusedEntry = i;
            continue;
        }
        reserved += patchBytes() * kBlockPatches;
        if (!b.freeSlots.empty() && (block == ~0u || b.freeSlots.size() < m_blocks[block].freeSlots.size())) block = i;
    }
    if (block == ~0u) {
        const u64 bytes = patchBytes() * kBlockPatches;
        if (reserved + bytes > m_budget) return Error{"terrain patch memory is used up"};
        block = unusedEntry;
        if (block == ~0u) {
            block = static_cast<u32>(m_blocks.size());
            m_blocks.emplace_back();
        }
        m_blocks[block].buffer = m_device.createBuffer({bytes, gpu::MemoryKind::Gpu, "terrain patches"});
        for (u32 s = kBlockPatches; s-- > 0;) m_blocks[block].freeSlots.push_back(s);
    }
    Entry e;
    e.block = block;
    e.slot = m_blocks[block].freeSlots.back();
    m_blocks[block].freeSlots.pop_back();
    e.origin = patch.origin;
    e.radius = static_cast<f32>(patch.boundingRadius);
    e.packed = packTerrainPatch(patch);
    m_device.upload<shader::TerrainGpuVertex>(m_blocks[block].buffer, e.slot * patchBytes(), e.packed.vertices);
    e.packed.vertices = {};
    return m_patches.insert(std::move(e));
}

void TerrainRenderer::remove(TerrainPatchHandle h) {
    bool found = false;
    const Entry e = m_patches.remove(h, &found);
    if (found) m_retired.push_back({m_device.frameNumber(), e.block, e.slot});
}

void TerrainRenderer::beginFrame() {
    std::erase_if(m_retired, [&](const Retired& r) {
        if (m_device.frameNumber() < r.frame + gpu::kFramesInFlight) return false;
        Block& b = m_blocks[r.block];
        b.freeSlots.push_back(r.slot);
        if (b.freeSlots.size() == kBlockPatches) {
            m_device.destroy(b.buffer);
            b = {};
        }
        return true;
    });
}

TerrainRenderer::GpuUse TerrainRenderer::gpuUse() const {
    GpuUse use;
    use.bytesPerPatch = patchBytes();
    use.used = m_patches.size() * patchBytes();
    use.retired = m_retired.size() * patchBytes();
    for (const Block& b : m_blocks)
        if (b.buffer) use.reserved += patchBytes() * kBlockPatches;
    use.budget = m_budget;
    return use;
}

// ---------------------------------------------------------------- drawing

TerrainRenderer::Prepared TerrainRenderer::prepare(const TerrainScene& scene, const dvec3& camera, u64 materials) {
    Prepared out;
    std::fill(m_biomeDistance.begin(), m_biomeDistance.end(), kUnused);
    if (scene.items.empty()) return out;
    EXO_ASSERT(m_indices && m_biomeBuffer, "set the terrain's topology and biomes before drawing it");

    auto* instances = m_instances.write<shader::Instance>(scene.items.size());
    auto* details = m_terrainInstances.write<shader::TerrainInstance>(scene.items.size());
    auto* meshes = m_meshes.write<shader::Mesh>(scene.items.size());
    const dmat3 rotation = glm::mat3_cast(scene.orientation);
    const mat3 r(rotation);

    const auto add = [&](const TerrainScene::Item& item) {
        const Entry* e = m_patches.get(item.patch);
        if (!e) return;
        const PackedTerrainPatch& p = e->packed;
        const vec3 offset(scene.center + rotation * e->origin - camera); // doubles up to here
        shader::Instance i{};
        i.row0 = vec4(r[0].x, r[1].x, r[2].x, offset.x);
        i.row1 = vec4(r[0].y, r[1].y, r[2].y, offset.y);
        i.row2 = vec4(r[0].z, r[1].z, r[2].z, offset.z);
        i.mesh = out.count;
        i.maxScale = 1.0f;

        shader::TerrainInstance t{};
        t.vertices = m_device.get(m_blocks[e->block].buffer).address + e->slot * patchBytes();
        t.origin = vec3(e->origin);
        t.textureOrigin = vec3(e->origin - kTextureWrap * glm::round(e->origin / kTextureWrap));
        t.morphStart = item.lod.morphStart;
        t.morphEnd = item.lod.morphEnd;
        t.positionScale = p.positionScale;
        t.morphScale = p.morphScale;
        t.elevationMin = p.elevationMin;
        t.elevationRange = p.elevationRange;
        packMorphLimits(item.lod, t.morphLimits);
        const f32 distance = std::max(glm::length(offset) - e->radius, 0.0f);
        for (u32 k = 0; k < p.paletteSize; ++k) {
            EXO_ASSERT(p.palette[k] < m_biomes.size(), "no materials for biome {}", p.palette[k]);
            t.palette[k] = p.palette[k];
            m_biomeDistance[p.palette[k]] = std::min(m_biomeDistance[p.palette[k]], distance);
        }
        shader::Mesh m{};
        m.boundingSphere = vec4(0.0f, 0.0f, 0.0f, e->radius);
        m.indexCount = m_indexCount;

        std::memcpy(instances + out.count, &i, sizeof(i));
        std::memcpy(details + out.count, &t, sizeof(t));
        std::memcpy(meshes + out.count, &m, sizeof(m));
        ++out.count;
    };
    // Ground beyond the horizon cannot be seen but can still throw its shadow this way.
    for (const auto& item : scene.items)
        if (item.lod.aboveHorizon) add(item);
    out.visible = out.count;
    for (const auto& item : scene.items)
        if (!item.lod.aboveHorizon) add(item);

    shader::TerrainView view{};
    view.instances = m_instances.address();
    view.terrain = m_terrainInstances.address();
    view.biomes = m_device.get(m_biomeBuffer).address;
    view.materials = materials;
    view.cameraElevation = static_cast<f32>(scene.morph.cameraRadius - scene.morph.planetRadius);
    view.planetRadius = static_cast<f32>(scene.morph.planetRadius);
    view.lodScale = static_cast<f32>(scene.morph.lodRadius / scene.morph.cameraRadius * scene.morph.lodRadius);
    view.clearance = static_cast<f32>(scene.morph.clearance);
    view.cells = m_cells;
    std::memcpy(m_view.write<shader::TerrainView>(1), &view, sizeof(view));
    out.view = m_view.address();
    out.instances = view.instances;
    out.meshes = m_meshes.address();
    out.indices = m_indices;
    return out;
}

} // namespace exo::render
