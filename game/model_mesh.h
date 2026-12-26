#pragma once
// Turns the parts of an .emodel file into what the renderer draws.
#include "assets/model.h"
#include "render/renderer.h"

#include <string>

namespace exo::game {

// assets/materials/<name>.material, with its textures streamed in.
[[nodiscard]] Result<render::MaterialHandle> loadModelMaterial(render::Renderer& renderer,
                                                               const std::string& assetDirectory,
                                                               const std::string& name);

// One submesh of a level of detail, with only the vertices it uses.
[[nodiscard]] render::MeshData submeshData(const ModelLod& lod, const ModelSubmesh& submesh);

} // namespace exo::game
