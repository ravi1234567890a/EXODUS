// The portable four-lane noise against the one-point functions. planet_test.cpp compares the AVX2 lanes with these.
#include "core/random.h"
#include "noise/fractal.h"
#include "noise/simplex.h"

#include <doctest.h>

#include <algorithm>
#include <bit>
#include <cmath>

using namespace exo;

#define EXO_LANES_AVX2 0
namespace {
namespace lanes {
#include "noise/lanes.inl"
}

bool sameBits(const lanes::Jet4& a, int n, const noise::Jet& b) {
    const auto same = [](f64 x, f64 y) { return std::bit_cast<u64>(x) == std::bit_cast<u64>(y); };
    return same(a.value.v[n], b.value) && same(a.gradient.x.v[n], b.gradient.x) &&
           same(a.gradient.y.v[n], b.gradient.y) && same(a.gradient.z.v[n], b.gradient.z);
}
} // namespace

TEST_CASE("noise lanes: four points at once give the one-point results to the last bit") {
    noise::Fractal fractal({500, 7, 2.1, 0.47}, Seed{31});
    noise::DomainWarp warp({900, 2}, 130, Seed{32});
    noise::CornerCache cache; // kept throughout, so stale and shared entries are exercised
    int slots = fractal.assignSlots(0);
    slots = warp.assignSlots(slots);
    const noise::LatticeSeed seed = noise::prepareSeed(Seed{33});
    Random random(Seed{34});
    int differences = 0;
    for (int i = 0; i < 20000; ++i) {
        // Spreads from one shared cell to four unrelated places; whole numbers put points exactly on cell borders.
        const f64 spread = i % 4 == 0 ? 1e6 : i % 4 == 1 ? 300.0 : 0.5;
        dvec3 centre{0.0};
        centre.x = random.range(-1e6, 1e6);
        centre.y = random.range(-1e6, 1e6);
        centre.z = random.range(-1e6, 1e6);
        dvec3 p[4];
        f64 x[4], y[4], z[4];
        for (int n = 0; n < 4; ++n) {
            p[n] = centre;
            p[n].x += random.range(-spread, spread);
            p[n].y += random.range(-spread, spread);
            p[n].z += random.range(-spread, spread);
            if (i % 9 == 0) p[n] = glm::floor(p[n]);
            x[n] = p[n].x;
            y[n] = p[n].y;
            z[n] = p[n].z;
        }
        const lanes::Vec4 q{lanes::load(x), lanes::load(y), lanes::load(z)};
        const f64 cutoff = i % 3 == 0 ? 0.0 : random.range(1, 400);
        const auto simplex = lanes::simplex(q, seed, cache.entries[static_cast<size_t>(slots)]);
        const auto fbm = lanes::fbm(fractal, q, cutoff, cache);
        const auto ridged = lanes::ridged(fractal, q, cutoff, cache);
        const auto warped = lanes::warp(warp, q, cutoff, cache);
        const auto pulled = warped.pullBack(fbm);
        for (int n = 0; n < 4; ++n) {
            const auto w = warp.apply(p[n], cutoff);
            differences += !sameBits(simplex, n, noise::simplex3(p[n], seed));
            differences += !sameBits(fbm, n, fractal.fbm(p[n], cutoff));
            differences += !sameBits(ridged, n, fractal.ridged(p[n], cutoff));
            differences += !sameBits(pulled, n, w.pullBack(fractal.fbm(p[n], cutoff)));
        }
    }
    CHECK(differences == 0);
}
