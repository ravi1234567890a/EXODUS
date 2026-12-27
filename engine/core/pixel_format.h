#pragma once
// Pixel formats shared by the asset pipeline and the GPU layer.
#include "core/types.h"

namespace exo {

enum class Format : u8 {
    Undefined,
    R8Unorm, RG8Unorm, RGBA8Unorm, RGBA8Srgb,
    RGB10A2Unorm, R11G11B10Float,
    R16Float, RG16Float, RGBA16Float,
    R32Float, RG32Float, RGBA32Float, R32Uint,
    D32Float,
    BC1Unorm, BC1Srgb, BC3Unorm, BC3Srgb, BC4Unorm, BC5Unorm, BC6HFloat, BC7Unorm, BC7Srgb,
    Count
};

struct FormatInfo {
    const char* name;
    u8 blockBytes; // per pixel, or per 4x4 block when compressed
    bool compressed;
    bool depth;
};

[[nodiscard]] constexpr FormatInfo formatInfo(Format f) {
    constexpr FormatInfo table[] = {
        {"undefined", 0, false, false},
        {"r8", 1, false, false}, {"rg8", 2, false, false}, {"rgba8", 4, false, false}, {"rgba8_srgb", 4, false, false},
        {"rgb10a2", 4, false, false}, {"r11g11b10f", 4, false, false},
        {"r16f", 2, false, false}, {"rg16f", 4, false, false}, {"rgba16f", 8, false, false},
        {"r32f", 4, false, false}, {"rg32f", 8, false, false}, {"rgba32f", 16, false, false}, {"r32u", 4, false, false},
        {"d32f", 4, false, true},
        {"bc1", 8, true, false}, {"bc1_srgb", 8, true, false}, {"bc3", 16, true, false}, {"bc3_srgb", 16, true, false},
        {"bc4", 8, true, false}, {"bc5", 16, true, false}, {"bc6h", 16, true, false},
        {"bc7", 16, true, false}, {"bc7_srgb", 16, true, false},
    };
    static_assert(sizeof(table) / sizeof(table[0]) == static_cast<size_t>(Format::Count));
    return table[static_cast<size_t>(f)];
}

[[nodiscard]] constexpr u64 levelBytes(Format f, u32 width, u32 height) {
    const FormatInfo i = formatInfo(f);
    if (i.compressed) return u64{(width + 3) / 4} * ((height + 3) / 4) * i.blockBytes;
    return u64{width} * height * i.blockBytes;
}

} // namespace exo
