#pragma once
// Terrain patches as a streaming layer. Request ids are PatchId::key().
#include "streaming/scheduler.h"
#include "world/patch.h"

namespace exo::streaming {

[[nodiscard]] PatchId patchFromKey(u64 key); // inverse of PatchId::key()
[[nodiscard]] size_t patchBytes(const TerrainPatch& patch);
[[nodiscard]] LayerDesc<TerrainPatch> terrainLayer(std::shared_ptr<const TerrainPatchBuilder> builder);

} // namespace exo::streaming
