// The comparison itself: what it must notice, and what it must let through.
#include "image_compare.h"

#include <doctest.h>

#include <algorithm>

using namespace exo;
using namespace exo::test;

namespace {
Image gradient(uvec2 size = {640, 400}) {
    Image i{size, std::vector<u8>(size_t{size.x} * size.y * 4)};
    for (u32 y = 0; y < size.y; ++y)
        for (u32 x = 0; x < size.x; ++x) {
            u8* p = &i.rgba[(size_t{y} * size.x + x) * 4];
            p[0] = static_cast<u8>(20 + x * 200 / size.x);
            p[1] = static_cast<u8>(20 + y * 200 / size.y);
            p[2] = 90;
            p[3] = 255;
        }
    return i;
}
void addToBlock(Image& i, uvec2 at, uvec2 size, int amount) {
    for (u32 y = at.y; y < at.y + size.y; ++y)
        for (u32 x = at.x; x < at.x + size.x; ++x)
            for (u32 c = 0; c < 3; ++c) {
                u8& v = i.rgba[(size_t{y} * i.size.x + x) * 4 + c];
                v = static_cast<u8>(std::clamp(int{v} + amount, 0, 255));
            }
}
} // namespace

TEST_CASE("image comparison: accepts dithering noise") {
    const Image a = gradient();
    Image b = a;
    for (size_t i = 0; i < b.rgba.size(); ++i)
        if (i % 4 != 3) b.rgba[i] = static_cast<u8>(b.rgba[i] + (i * 7919 % 3) - 1);
    auto d = compareImages(a, b);
    REQUIRE(d.ok());
    CHECK(d->pass);
    CHECK(d->maxChannel == 1);
}

TEST_CASE("image comparison: notices a small object, a slight shift of everything, and a wrong size") {
    const Image a = gradient();
    Image small = a;
    addToBlock(small, {330, 210}, {8, 8}, 30); // 64 of 256,000 pixels
    auto d = compareImages(a, small);
    REQUIRE(d.ok());
    CHECK_FALSE(d->pass);
    CHECK(d->differentPixels < ImageTolerance{}.differentPixels); // only the tile limit sees it

    Image brighter = a;
    addToBlock(brighter, {0, 0}, a.size, 1);
    d = compareImages(a, brighter);
    REQUIRE(d.ok());
    CHECK_FALSE(d->pass);

    CHECK_FALSE(compareImages(a, gradient({640, 401})).ok());
    CHECK_FALSE(compareImages(Image{}, Image{}).ok());
}
