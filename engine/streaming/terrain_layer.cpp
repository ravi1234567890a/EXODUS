#include "streaming/terrain_layer.h"

#include "core/assert.h"

namespace exo::streaming {

PatchId patchFromKey(u64 key) {
    PatchId id;
    id.face = static_cast<u8>(key >> 61);
    id.level = static_cast<u8>((key >> 56) & 0x1F);
    id.y = static_cast<u32>((key >> 28) & 0xFFFFFFF);
    id.x = static_cast<u32>(key & 0xFFFFFFF);
    return id;
}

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
        return builder->build(patchFromKey(input.id), input.version, cancel);
    };
    desc.byteSize = patchBytes;
    return desc;
}

} // namespace exo::streaming
