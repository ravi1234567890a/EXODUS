#pragma once
// Stores water patches on the GPU and draws the ocean. The Renderer draws it over the finished opaque surfaces.
//
//   auto& water = renderer.water();
//   water.setTopology(32);                         // once, as terrain::WaterMesher's cells
//   auto patch = water.upload(*generated);         // as patches arrive; no reference is kept
//   scene.water.items.push_back({*patch, drawn});  // every frame, from the water selector's LodFrame::drawn
//   scene.water.waves = terrain::waterWaves(seconds, gravity);
//   water.remove(*patch);
#include "gpu/device.h"
#include "render/frame_buffer.h"
#include "shared/water_draw.h"
#include "terrain/lod.h"
#include "terrain/water.h"

#include <vector>

namespace exo::render {

struct WaterPatchTag;
using WaterPatchHandle = Handle<WaterPatchTag>;

// The sea in view; empty items draw nothing. Positions are in the camera's reference frame.
struct WaterScene {
    dvec3 center{0.0};
    dquat orientation{1.0, 0.0, 0.0, 0.0}; // planet surface frame -> camera's frame
    terrain::MorphFrame morph;             // of the water's own selector
    f64 seaLevel = 0.0;                    // metres relative to morph.planetRadius
    shader::WaterWaves waves{};
    struct Item {
        WaterPatchHandle patch;
        terrain::DrawnPatch lod;
    };
    std::vector<Item> items;
};

class WaterRenderer : NonCopyable {
public:
    explicit WaterRenderer(gpu::Device& device);
    ~WaterRenderer();

    // Between beginFrame and endFrame, before the first upload.
    void setTopology(u32 cells);
    // Between beginFrame and endFrame. A patch of dry land takes no memory.
    WaterPatchHandle upload(const terrain::WaterPatch& patch);
    void remove(WaterPatchHandle h);
    [[nodiscard]] bool alive(WaterPatchHandle h) const { return m_patches.get(h) != nullptr; }
    [[nodiscard]] u64 gpuBytes() const { return m_bytes; }

    // --- used by Renderer ---
    struct Prepared {
        u32 count = 0; // patches to draw, nearest first
        u64 view = 0;  // address
    };
    // `viewProjection` as in FrameData: rotation only.
    [[nodiscard]] Prepared prepare(const WaterScene& scene, const dvec3& camera, const mat4& viewProjection);
    void draw(gpu::CommandList& cmd, const Prepared& prepared) const; // with the water pipeline bound and pushed

private:
    struct Entry {
        gpu::BufferHandle vertices; // empty: dry land
        dvec3 origin{0.0};
        f64 spacing = 0.0;
        f32 radius = 0;
    };
    gpu::Device& m_device;
    u32 m_cells = 0, m_surfaceIndices = 0;
    u64 m_bytes = 0;
    gpu::BufferHandle m_indices;
    HandlePool<Entry, WaterPatchTag> m_patches;
    FrameBuffer m_view, m_waves, m_instances;
};

} // namespace exo::render
