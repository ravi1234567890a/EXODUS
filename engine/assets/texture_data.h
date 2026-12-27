#pragma once
// A decoded texture in system memory, ready to upload. File loaders (KTX2, ...) produce this.
#include "core/pixel_format.h"
#include "core/result.h"

#include <functional>
#include <span>
#include <string>
#include <vector>

namespace exo {

struct TextureData {
    struct Level {
        size_t offset = 0, size = 0;
        u32 width = 0, height = 0;
    };
    Format format = Format::Undefined;
    std::vector<Level> levels; // level 0 is the largest
    std::vector<u8> bytes;

    [[nodiscard]] Status validate() const; // sizes match the format, and every level lies inside `bytes`
};

using TextureLoader = std::function<Result<TextureData>(std::span<const u8> file)>;

// Loaders are chosen by file extension (".ktx2"). Register at start-up, before the first request.
void registerTextureLoader(const std::string& extension, TextureLoader loader);
Result<TextureData> loadTexture(const std::string& path);

} // namespace exo
