#include "platform/image_io.h"

#include <SDL3/SDL_surface.h>
#include <filesystem>

namespace exo {

Status savePng(const std::string& path, uvec2 size, std::span<const u8> rgba8) {
    EXO_ASSERT(rgba8.size() == size_t{size.x} * size.y * 4);
    std::error_code ec;
    if (const auto parent = std::filesystem::path(path).parent_path(); !parent.empty())
        std::filesystem::create_directories(parent, ec);
    SDL_Surface* surface =
        SDL_CreateSurfaceFrom(static_cast<int>(size.x), static_cast<int>(size.y), SDL_PIXELFORMAT_RGBA32,
                              const_cast<u8*>(rgba8.data()), static_cast<int>(size.x * 4)); // only read from
    if (!surface) return Error{std::string("SDL_CreateSurfaceFrom: ") + SDL_GetError()};
    const bool ok = SDL_SavePNG(surface, path.c_str());
    SDL_DestroySurface(surface);
    if (!ok) return Error{"cannot save " + path + ": " + SDL_GetError()};
    return Ok{};
}

} // namespace exo
