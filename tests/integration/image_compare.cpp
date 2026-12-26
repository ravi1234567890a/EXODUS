#include "image_compare.h"

#include <SDL3/SDL_surface.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

namespace exo::test {

Result<Image> loadPng(const std::string& path) {
    SDL_Surface* file = SDL_LoadPNG(path.c_str());
    if (!file) return Error{"cannot load " + path + ": " + SDL_GetError()};
    SDL_Surface* rgba = SDL_ConvertSurface(file, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(file);
    if (!rgba) return Error{"cannot convert " + path + ": " + SDL_GetError()};
    Image image;
    image.size = uvec2(static_cast<u32>(rgba->w), static_cast<u32>(rgba->h));
    image.rgba.resize(size_t{image.size.x} * image.size.y * 4);
    for (u32 y = 0; y < image.size.y; ++y)
        std::memcpy(&image.rgba[size_t{y} * image.size.x * 4],
                    static_cast<const u8*>(rgba->pixels) + size_t{y} * static_cast<size_t>(rgba->pitch),
                    size_t{image.size.x} * 4);
    SDL_DestroySurface(rgba);
    return image;
}

std::string ImageDifference::describe() const {
    return std::format("{:.4f}% of pixels differ, {:.1f}% in the worst tile (at {},{}), largest difference {}/255, "
                       "mean shift {:.3f}/255",
                       differentPixels * 100, worstTile * 100, worstTileAt.x, worstTileAt.y, maxChannel, meanShift);
}

Result<ImageDifference> compareImages(const Image& reference, const Image& actual, const ImageTolerance& tolerance,
                                      Image* heatmap) {
    if (reference.size != actual.size)
        return Error{std::format("sizes differ: the reference is {}x{}, the image {}x{}", reference.size.x,
                                 reference.size.y, actual.size.x, actual.size.y)};
    const uvec2 size = reference.size;
    if (size.x == 0 || size.y == 0) return Error{"empty image"};
    constexpr u32 kTile = 16;
    if (heatmap) *heatmap = {size, std::vector<u8>(reference.rgba.size())};
    ImageDifference d;
    u64 different = 0, lit = 0;
    i64 shift[3] = {};
    for (u32 ty = 0; ty < size.y; ty += kTile)
        for (u32 tx = 0; tx < size.x; tx += kTile) {
            u32 inTile = 0;
            const u32 bottom = std::min(ty + kTile, size.y), right = std::min(tx + kTile, size.x);
            for (u32 y = ty; y < bottom; ++y)
                for (u32 x = tx; x < right; ++x) {
                    const u8 *a = reference.at(x, y), *b = actual.at(x, y);
                    int worst = 0;
                    lit += std::max({a[0], a[1], a[2], b[0], b[1], b[2]}) > 8;
                    for (int c = 0; c < 3; ++c) {
                        const int delta = int{b[c]} - int{a[c]};
                        shift[c] += delta;
                        worst = std::max(worst, std::abs(delta));
                    }
                    d.maxChannel = std::max(d.maxChannel, worst);
                    inTile += worst > tolerance.channel;
                    if (heatmap) {
                        u8* out = &heatmap->rgba[(size_t{y} * size.x + x) * 4];
                        const int grey = (a[0] + a[1] + a[2]) / 12;
                        out[0] = static_cast<u8>(std::min(255, grey + worst * 8));
                        out[1] = out[2] = static_cast<u8>(grey);
                        out[3] = 255;
                    }
                }
            different += inTile;
            // Against a full tile even at the border, where a sliver of a few pixels would otherwise decide.
            if (const f64 part = static_cast<f64>(inTile) / (kTile * kTile); part > d.worstTile) {
                d.worstTile = part;
                d.worstTileAt = {tx, ty};
            }
        }
    const f64 pixels = static_cast<f64>(size.x) * size.y;
    d.differentPixels = static_cast<f64>(different) / pixels;
    for (i64 s : shift)
        if (const f64 mean = static_cast<f64>(s) / static_cast<f64>(std::max<u64>(lit, 1));
            std::abs(mean) > std::abs(d.meanShift))
            d.meanShift = mean;
    d.pass = d.differentPixels <= tolerance.differentPixels && d.worstTile <= tolerance.differentInTile &&
             std::abs(d.meanShift) <= tolerance.meanShift;
    return d;
}

} // namespace exo::test
