#include "streaming/terrain_layer.h"

#include "core/assert.h"

namespace exo::streaming {

size_t patchBytes(const TerrainPatch& patch) {
    return sizeof(TerrainPatch) + patch.vertices.capacity() * sizeof(TerrainVertex);
}

LayerDesc<TerrainPatch> terrainLayer(std::shared_ptr<const TerrainPatchBuilder> builder) {
    EXO_ASSERT(builder != nullptr);
    LayerDesc<TerrainPatch> desc;
    desc.name = "terrain";
    desc.role = LayerRole::Terrain;
    desc.memTag = MemTag::Terrain;
    desc.build = [builder = std::move(builder)](const BuildInput& input, const CancelToken& cancel) {
        return builder->build(PatchId::fromKey(input.id), input.version, cancel);
    };
    desc.byteSize = patchBytes;
    return desc;
}

} // namespace exo::streaming
