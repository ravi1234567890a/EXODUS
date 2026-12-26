#include "render/biome_materials.h"

#include <algorithm>
#include <charconv>
#include <map>

namespace exo::render {

Result<std::vector<BiomeMaterialNames>> parseBiomeMaterials(const Config& config,
                                                            std::span<const std::string> biomeNames) {
    for (const auto& [key, value] : config.values()) {
        const auto dot = key.rfind('.');
        const std::string section = dot == std::string::npos ? "" : key.substr(0, dot);
        const std::string name = key.substr(dot == std::string::npos ? 0 : dot + 1);
        if (std::find(biomeNames.begin(), biomeNames.end(), section) == biomeNames.end())
            return Error{"no biome is called '" + section + "'"};
        if (name != "flat" && name != "steep" && name != "slope" && name != "color" && name != "steep_color")
            return Error{"unknown key '" + key + "'"};
    }
    std::vector<BiomeMaterialNames> out;
    for (const std::string& biome : biomeNames) {
        BiomeMaterialNames m;
        m.flat = config.getString(biome + ".flat");
        m.steep = config.getString(biome + ".steep");
        if (m.flat.empty() || m.steep.empty()) return Error{"biome '" + biome + "' needs flat and steep"};
        const std::string slope = config.getString(biome + ".slope");
        const char* end = slope.data() + slope.size();
        const auto first = std::from_chars(slope.data(), end, m.slopeStart);
        const char* second = first.ptr;
        while (second != end && *second == ' ') ++second;
        const auto last = std::from_chars(second, end, m.slopeEnd);
        if (first.ec != std::errc{} || last.ec != std::errc{} || last.ptr != end ||
            !(0 <= m.slopeStart && m.slopeStart < m.slopeEnd && m.slopeEnd <= 1))
            return Error{"biome '" + biome + "' needs slope = start end, with 0 <= start < end <= 1"};
        for (const auto& [key, color] : {std::pair{".color", &m.flatColor}, {".steep_color", &m.steepColor}}) {
            const std::string text = config.getString(biome + key);
            if (text.empty()) continue;
            vec3 c{0.0f};
            const char* at = text.data();
            const char* stop = at + text.size();
            for (int i = 0; i < 3; ++i) {
                while (at != stop && *at == ' ') ++at;
                const auto read = std::from_chars(at, stop, c[i]);
                if (read.ec != std::errc{} || !(c[i] >= 0.0f && c[i] <= 1.0f))
                    return Error{"biome '" + biome + "' needs colours as three numbers from 0 to 1"};
                at = read.ptr;
            }
            if (at != stop) return Error{"biome '" + biome + "' needs colours as three numbers from 0 to 1"};
            *color = c;
        }
        out.push_back(std::move(m));
    }
    return out;
}

Result<std::vector<MaterialHandle>> loadBiomeMaterials(Renderer& renderer, const std::string& assetDirectory,
                                                       const std::string& file,
                                                       std::span<const std::string> biomeNames) {
    auto config = Config::load(assetDirectory + "/" + file);
    if (!config) return Error{config.error()};
    auto names = parseBiomeMaterials(*config, biomeNames);
    if (!names) return Error{file + ": " + names.error()};

    // Read every definition first, so that a mistake leaves the renderer unchanged.
    std::map<std::string, MaterialDef> definitions;
    for (const BiomeMaterialNames& n : *names)
        for (const std::string& name : {n.flat, n.steep}) {
            if (definitions.contains(name)) continue;
            const std::string path = assetDirectory + "/materials/" + name + ".material";
            auto material = Config::load(path);
            if (!material) return Error{material.error()};
            auto definition = MaterialDef::fromConfig(*material);
            if (!definition) return Error{path + ": " + definition.error()};
            definitions.emplace(name, *definition);
        }
    renderer.textures().setRoot(assetDirectory);
    // Biomes may share a material but not a fallback colour, so there is one handle per pair.
    std::map<std::string, MaterialHandle> handles;
    const auto handle = [&](const std::string& name, const std::optional<vec3>& color) {
        std::string key = name;
        if (color) key += " " + std::to_string(color->x) + " " + std::to_string(color->y) + " " + std::to_string(color->z);
        auto [it, added] = handles.try_emplace(key);
        if (added) it->second = renderer.addStreamedMaterial(definitions.at(name), color);
        return it->second;
    };
    std::vector<BiomeMaterials> table;
    for (const BiomeMaterialNames& n : *names)
        table.push_back({handle(n.flat, n.flatColor), handle(n.steep, n.steepColor), n.slopeStart, n.slopeEnd});
    renderer.terrain().setBiomes(table);
    std::vector<MaterialHandle> added;
    for (const auto& [key, h] : handles) added.push_back(h);
    return added;
}

} // namespace exo::render
