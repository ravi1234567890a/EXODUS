#include "assets/texture_data.h"

#include "core/file.h"

#include <algorithm>
#include <filesystem>
#include <unordered_map>

namespace exo {
namespace {
std::unordered_map<std::string, TextureLoader>& loaders() {
    static std::unordered_map<std::string, TextureLoader> map;
    return map;
}
} // namespace

Status TextureData::validate() const {
    if (format == Format::Undefined || format >= Format::Count) return Error{"texture has no format"};
    if (levels.empty()) return Error{"texture has no levels"};
    for (size_t i = 0; i < levels.size(); ++i) {
        const Level& l = levels[i];
        if (l.width == 0 || l.height == 0) return Error{std::format("level {} is empty", i)};
        if (l.size != levelBytes(format, l.width, l.height))
            return Error{std::format("level {} has {} bytes, {} needs {}", i, l.size, formatInfo(format).name,
                                     levelBytes(format, l.width, l.height))};
        if (l.offset > bytes.size() || l.size > bytes.size() - l.offset)
            return Error{std::format("level {} lies outside the file", i)};
        if (i > 0 && (l.width != std::max(1u, levels[0].width >> i) || l.height != std::max(1u, levels[0].height >> i)))
            return Error{std::format("level {} has the wrong size for a mip chain", i)};
    }
    return Ok{};
}

void registerTextureLoader(const std::string& extension, TextureLoader loader) {
    loaders()[extension] = std::move(loader);
}

Result<TextureData> loadTexture(const std::string& path) {
    const auto it = loaders().find(std::filesystem::path(path).extension().string());
    if (it == loaders().end()) return Error{"no texture loader for " + path};
    auto file = readFile(path);
    if (!file) return Error{file.error()};
    auto texture = it->second(*file);
    if (!texture) return Error{path + ": " + texture.error()};
    if (Status valid = texture->validate(); !valid) return Error{path + ": " + valid.error()};
    return texture;
}

} // namespace exo
