#pragma once
// Stores terrain patches on the GPU and prepares them for drawing. The Renderer draws them, in the main view and in
// the shadow cascades.
//
//   auto& terrain = renderer.terrain();
//   terrain.setTopology(64);                          // once
//   terrain.setBiomes(materials);                     // one entry per biome index
//   auto patch = terrain.upload(*generated);          // as patches arrive
//   scene.terrain.items.push_back({*patch, drawn});   // every frame, from LodFrame::drawn
//   terrain.remove(*patch);                           // any time; reused once no frame in flight reads it
#include "gpu/device.h"
#include "render/frame_buffer.h"
#include "shared/terrain.h"
#include "terrain/lod.h"
#include "world/patch.h"

#include <span>
#include <vector>

namespace exo::render {

struct MaterialTag;
using MaterialHandle = Handle<MaterialTag>;
struct TerrainPatchTag;
using TerrainPatchHandle = Handle<TerrainPatchTag>;

struct BiomeMaterials {
    MaterialHandle flat, steep;
    f32 slopeStart = 0.24f, slopeEnd = 0.42f; // 1 - cos(angle from horizontal): from flat to steep
};

// The planet in view; empty items draw nothing. Positions are in the camera's reference frame.
struct TerrainScene {
    dvec3 center{0.0};
    dquat orientation{1.0, 0.0, 0.0, 0.0}; // planet surface frame -> camera's frame
    terrain::MorphFrame morph;
    struct Item {
        TerrainPatchHandle patch;
        terrain::DrawnPatch lod;
    };
    std::vector<Item> items;
};

// Texture coordinates come from planet positions, reduced modulo this so that floats resolve a texel. Every texture
// repeats a whole number of times within it, also after enlargement.
inline constexpr f64 kTextureWrap = 4096.0;
inline constexpr u32 kLargestTextureScale = 64;
inline constexpr f32 kTerrainFirstScaleTiles = 12;        // enlarged beyond this many repeats; as in terrain.frag
[[nodiscard]] f32 terrainRepeatsPerMetre(f32 tileMetres); // the nearest that fits kTextureWrap

struct PackedTerrainPatch {
    std::vector<shader::TerrainGpuVertex> vertices;
    u32 palette[shader::TERRAIN_PALETTE] = {};
    u32 paletteSize = 0; // a patch with more biomes keeps the strongest
    f32 positionScale = 1, morphScale = 1, elevationMin = 0, elevationRange = 1;
};
[[nodiscard]] PackedTerrainPatch packTerrainPatch(const TerrainPatch& patch);
void packMorphLimits(const terrain::DrawnPatch& patch, u32 (&out)[5]);

class TerrainRenderer : NonCopyable {
public:
    explicit TerrainRenderer(gpu::Device& device);
    ~TerrainRenderer();

    // Between beginFrame and endFrame, before the first upload. `cells` as in terrain::MeshSettings.
    void setTopology(u32 cells);
    void setBiomes(std::span<const BiomeMaterials> biomes);
    // Limit for patch storage; memory is taken in blocks of 64 patches as needed and returned when a block is empty.
    void setBudget(u64 bytes) { m_budget = bytes; }

    // Between beginFrame and endFrame. Fails when the budget is used up.
    Result<TerrainPatchHandle> upload(const TerrainPatch& patch);
    void remove(TerrainPatchHandle h);
    [[nodiscard]] bool alive(TerrainPatchHandle h) const { return m_patches.get(h) != nullptr; }

    struct GpuUse {
        u64 used = 0;     // by live patches
        u64 retired = 0;  // removed, but a frame in flight may still read them
        u64 reserved = 0; // allocated from the driver
        u64 budget = 0;
        u64 bytesPerPatch = 0;
    };
    [[nodiscard]] GpuUse gpuUse() const;

    // --- used by Renderer ---
    struct Prepared {
        u32 visible = 0;                         // the first ones may be seen directly ...
        u32 count = 0;                           // ... and all of them may cast shadows
        u64 view = 0, instances = 0, meshes = 0; // addresses
        gpu::BufferHandle indices;
    };
    void beginFrame();
    [[nodiscard]] Prepared prepare(const TerrainScene& scene, const dvec3& camera, u64 materials);
    [[nodiscard]] u32 trianglesPerPatch() const { return m_indexCount / 3; }
    // Calls f(material, metres to the nearest patch that uses it).
    template <typename F> void forEachMaterialDistance(F&& f) const {
        for (size_t b = 0; b < m_biomes.size(); ++b)
            if (m_biomeDistance[b] < kUnused)
                f(m_biomes[b].flat, m_biomeDistance[b]), f(m_biomes[b].steep, m_biomeDistance[b]);
    }

private:
    static constexpr u32 kBlockPatches = 64;
    static constexpr f32 kUnused = 1e30f;
    struct Block {
        gpu::BufferHandle buffer;
        std::vector<u32> freeSlots;
    };
    struct Entry {
        u32 block = 0, slot = 0;
        dvec3 origin{0.0};
        f32 radius = 0;
        PackedTerrainPatch packed; // without its vertices
    };
    struct Retired {
        u64 frame;
        u32 block, slot;
    };
    [[nodiscard]] u64 patchBytes() const { return u64{m_vertexCount} * sizeof(shader::TerrainGpuVertex); }

    gpu::Device& m_device;
    u32 m_cells = 0, m_vertexCount = 0, m_indexCount = 0;
    u64 m_budget = u64{640} << 20;
    gpu::BufferHandle m_indices, m_biomeBuffer;
    std::vector<BiomeMaterials> m_biomes;
    std::vector<f32> m_biomeDistance; // this frame
    std::vector<Block> m_blocks;      // an empty buffer handle marks a free entry
    HandlePool<Entry, TerrainPatchTag> m_patches;
    std::vector<Retired> m_retired;
    FrameBuffer m_view, m_instances, m_terrainInstances, m_meshes;
};

} // namespace exo::render
