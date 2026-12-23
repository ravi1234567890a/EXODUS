#pragma once
// A material as authored on disk (assets/materials/*.material):
//
//   [material]
//   base_color = 1 1 1        # linear; multiplies the texture
//   roughness = 1             # multiplies the texture
//   metallic = 0
//   emissive = 0 0 0          # cd/m^2
//   tile_metres = 2           # world size of one texture repeat
//   height_metres = 0.05      # displacement range of the height map
//   alpha_cutoff = 0.5        # base color alpha below this is cut out (leaves); 0, the default, is opaque
//   two_sided = true          # also drawn from behind
//   [textures]                # paths relative to the assets directory; every one is optional
//   base_color = textures/rock/albedo.ktx2
//   normal = textures/rock/normal.ktx2          # tangent space, +Y up (OpenGL convention), BC5
//   orm = textures/rock/orm.ktx2                # R occlusion, G roughness, B metallic
//   height = textures/rock/height.ktx2
#include "core/config.h"

#include <string>

namespace exo {

struct MaterialDef {
    vec3 baseColor{1.0f};
    f32 roughness = 1.0f;
    f32 metallic = 0.0f;
    vec3 emissive{0.0f};
    f32 tileMetres = 1.0f;
    f32 heightMetres = 0.0f;
    f32 alphaCutoff = 0.0f;
    bool twoSided = false;
    std::string baseColorTexture, normalTexture, ormTexture, heightTexture;

    static Result<MaterialDef> fromConfig(const Config& config);
};

} // namespace exo
