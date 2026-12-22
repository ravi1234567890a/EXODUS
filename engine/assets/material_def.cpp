#include "assets/material_def.h"

#include <set>

namespace exo {

Result<MaterialDef> MaterialDef::fromConfig(const Config& c) {
    static const std::set<std::string> known = {
        "material.base_color", "material.roughness",     "material.metallic",      "material.emissive",
        "material.tile_metres", "material.height_metres", "textures.base_color",    "textures.normal",
        "textures.orm",        "textures.height"};
    for (const auto& [key, value] : c.values())
        if (!known.contains(key)) return Error{"unknown material key '" + key + "'"}; // catches typos

    MaterialDef m;
    m.baseColor = c.getVec3("material.base_color", m.baseColor);
    m.roughness = static_cast<f32>(c.getFloat("material.roughness", m.roughness));
    m.metallic = static_cast<f32>(c.getFloat("material.metallic", m.metallic));
    m.emissive = c.getVec3("material.emissive", m.emissive);
    m.tileMetres = static_cast<f32>(c.getFloat("material.tile_metres", m.tileMetres));
    m.heightMetres = static_cast<f32>(c.getFloat("material.height_metres", m.heightMetres));
    m.baseColorTexture = c.getString("textures.base_color");
    m.normalTexture = c.getString("textures.normal");
    m.ormTexture = c.getString("textures.orm");
    m.heightTexture = c.getString("textures.height");
    if (!(m.tileMetres > 0.0f)) return Error{"tile_metres must be positive"};
    return m;
}

} // namespace exo
