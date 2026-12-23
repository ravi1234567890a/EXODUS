#pragma once
// Compares a rendered image with a reference.
#include "core/result.h"
#include "core/types.h"

#include <string>
#include <vector>

namespace exo::test {

struct Image {
    uvec2 size{0};
    std::vector<u8> rgba;
    [[nodiscard]] const u8* at(u32 x, u32 y) const { return &rgba[(size_t{y} * size.x + x) * 4]; }
};
Result<Image> loadPng(const std::string& path);

struct ImageTolerance {
    int channel = 6;            // of 255; a pixel further off than this in any channel is "different"
    f64 differentPixels = 5e-4; // of the whole image
    f64 differentInTile = 0.10; // of the worst 16x16 tile, so that a small broken object can't hide in a large image
    f64 meanShift = 0.4;        // of 255, signed, averaged over pixels that aren't black: a slight change everywhere
};

struct ImageDifference {
    int maxChannel = 0;
    f64 differentPixels = 0, worstTile = 0;
    uvec2 worstTileAt{0}; // its top-left pixel
    f64 meanShift = 0;    // of the channel with the largest shift
    bool pass = false;
    [[nodiscard]] std::string describe() const;
};

// Fails if the sizes differ. `heatmap`, if given, receives the differences, amplified, over a dimmed reference.
Result<ImageDifference> compareImages(const Image& reference, const Image& actual, const ImageTolerance& tolerance = {},
                                      Image* heatmap = nullptr);

} // namespace exo::test
