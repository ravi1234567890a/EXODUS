// Correctness of the noise library: hashing, distribution, continuity, gradients, repetition, exact reference values.
#include "noise/fractal.h"
#include "noise/hash.h"
#include "noise/simplex.h"

#include <doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <initializer_list>

using namespace exo;
using namespace exo::noise;

namespace {

constexpr Seed kSeed{0x0123456789ABCDEFull};

dvec3 randomPoint(Random& rng, f64 extent) {
    const f64 x = rng.range(-extent, extent), y = rng.range(-extent, extent), z = rng.range(-extent, extent);
    return {x, y, z};
}

// Largest difference between the analytic gradient and central differences.
template <class F> f64 gradientError(F&& f, f64 extent, f64 h, int samples) {
    Random rng(Seed{77});
    f64 worst = 0.0;
    for (int i = 0; i < samples; ++i) {
        const dvec3 p = randomPoint(rng, extent);
        const Jet j = f(p);
        const f64 nx = (f(dvec3{p.x + h, p.y, p.z}).value - f(dvec3{p.x - h, p.y, p.z}).value) / (2 * h);
        const f64 ny = (f(dvec3{p.x, p.y + h, p.z}).value - f(dvec3{p.x, p.y - h, p.z}).value) / (2 * h);
        const f64 nz = (f(dvec3{p.x, p.y, p.z + h}).value - f(dvec3{p.x, p.y, p.z - h}).value) / (2 * h);
        worst =
            std::max({worst, std::fabs(nx - j.gradient.x), std::fabs(ny - j.gradient.y), std::fabs(nz - j.gradient.z)});
    }
    return worst;
}

template <class F, class G> f64 correlation(F&& f, G&& g, f64 extent, int samples) {
    Random rng(Seed{99});
    f64 a = 0, b = 0, aa = 0, bb = 0, ab = 0;
    for (int i = 0; i < samples; ++i) {
        const dvec3 p = randomPoint(rng, extent);
        const f64 u = f(p), v = g(p);
        a += u;
        b += v;
        aa += u * u;
        bb += v * v;
        ab += u * v;
    }
    const f64 n = samples;
    return (ab / n - a / n * b / n) / std::sqrt((aa / n - a / n * a / n) * (bb / n - b / n * b / n));
}

// FNV-1a over the exact bits: any rounding difference changes it.
struct BitDigest {
    u64 hash = 0xCBF29CE484222325ull;
    void add(f64 v) {
        const u64 bits = std::bit_cast<u64>(v);
        for (int i = 0; i < 8; ++i) hash = (hash ^ ((bits >> (8 * i)) & 0xFF)) * 0x100000001B3ull;
    }
};

} // namespace

TEST_CASE("noise hash: every input bit changes every output bit half the time") {
    // Flipping any one input bit must flip each bit of the two words used for
    // gradients about half the time.
    Random rng(Seed{1});
    constexpr int kTrials = 20000;
    f64 worst = 0.0;
    for (int bit = 0; bit < 160; ++bit) {
        std::array<int, 64> flips{};
        for (int t = 0; t < kTrials; ++t) {
            // Small coordinates, as in real use.
            i32 c[3];
            for (auto& v : c) v = static_cast<i32>(rng.nextU64() % 4096) - 2048;
            Seed seed{rng.nextU64()};
            const Hash2 a = hashCell(prepareSeed(seed), c[0], c[1], c[2]);
            if (bit < 96)
                c[bit / 32] = static_cast<i32>(static_cast<u32>(c[bit / 32]) ^ (1u << (bit % 32)));
            else
                seed.value ^= 1ull << (bit - 96);
            const Hash2 b = hashCell(prepareSeed(seed), c[0], c[1], c[2]);
            const u64 d = (static_cast<u64>(a.a ^ b.a) << 32) | (a.b ^ b.b);
            for (int o = 0; o < 64; ++o) flips[static_cast<std::size_t>(o)] += static_cast<int>((d >> o) & 1);
        }
        for (int f : flips) worst = std::max(worst, std::fabs(f / f64(kTrials) - 0.5));
    }
    CHECK(worst < 0.03);
}

TEST_CASE("simplex noise: zero mean, stated RMS, bounded by 1, no favoured axis") {
    Random rng(Seed{2});
    constexpr int kSamples = 2000000;
    f64 sum = 0, squares = 0, largest = 0, gx = 0, gy = 0, gz = 0;
    for (int i = 0; i < kSamples; ++i) {
        const Jet n = simplex3(randomPoint(rng, 1e5), kSeed);
        sum += n.value;
        squares += n.value * n.value;
        largest = std::max(largest, std::fabs(n.value));
        gx += n.gradient.x * n.gradient.x;
        gy += n.gradient.y * n.gradient.y;
        gz += n.gradient.z * n.gradient.z;
    }
    const f64 rms = std::sqrt(squares / kSamples);
    CHECK(std::fabs(sum / kSamples - (0.0)) < 0.002);
    CHECK(std::fabs(rms - (kSimplexRms)) < 0.002);
    CHECK(largest <= 1.0);
    CHECK(largest > 0.9);
    // No axis is favoured.
    const f64 mean = (gx + gy + gz) / 3;
    CHECK(std::fabs(gx / mean - (1.0)) < 0.01);
    CHECK(std::fabs(gy / mean - (1.0)) < 0.01);
    CHECK(std::fabs(gz / mean - (1.0)) < 0.01);
}

TEST_CASE("simplex noise: value and gradient are continuous across cell borders") {
    // Walk across many cells in tiny steps: value and gradient may only move
    // by about step times a bounded slope.
    Random rng(Seed{3});
    f64 worstValue = 0, worstGradient = 0;
    constexpr f64 kStep = 1e-6;
    for (int i = 0; i < 300000; ++i) {
        // Points on and around cell borders, where a bad lattice walk breaks.
        dvec3 p = randomPoint(rng, 50);
        if (i % 2) p.y = p.x;
        if (i % 3 == 0) p.z = std::floor(p.z);
        if (i % 5 == 0) p = {std::floor(p.x), std::floor(p.y), std::floor(p.z)};
        const Jet a = simplex3({p.x - kStep, p.y + kStep, p.z - kStep}, kSeed);
        const Jet b = simplex3({p.x + kStep, p.y - kStep, p.z + kStep}, kSeed);
        worstValue = std::max(worstValue, std::fabs(a.value - b.value));
        worstGradient = std::max(worstGradient, std::fabs(a.gradient.x - b.gradient.x));
    }
    CHECK(worstValue < 4e-5);
    CHECK(worstGradient < 4e-4);
}

TEST_CASE("simplex noise: does not repeat at the old period or at powers of two") {
    // The old 2D noise repeated every 209 units. Compare the field with itself
    // shifted by that period, by powers of two, and by the seed-shift trap.
    const auto base = [](dvec3 p) { return simplex3(p, kSeed).value; };
    for (const dvec3 shift : {dvec3{201.90, -54.10, 0}, dvec3{256, 0, 0}, dvec3{0, 65536, 0}, dvec3{0, 0, 1048576},
                              dvec3{256, 256, 256}, dvec3{16777216, 0, 0}}) {
        const auto moved = [&](dvec3 p) {
            return simplex3({p.x + shift.x, p.y + shift.y, p.z + shift.z}, kSeed).value;
        };
        CHECK(std::fabs(correlation(base, moved, 100, 200000)) < 0.03);
    }
}

TEST_CASE("noise: neighbouring and degenerate seeds give unrelated, normal fields") {
    const auto base = [](dvec3 p) { return simplex3(p, kSeed).value; };
    // Neighbouring seeds and single-bit changes in both halves.
    for (const u64 other : std::initializer_list<u64>{kSeed.value + 1, kSeed.value - 1, kSeed.value ^ (1ull << 32),
                                                      kSeed.value ^ (1ull << 63), ~kSeed.value, 0})
        CHECK(
            std::fabs(correlation(base, [&](dvec3 p) { return simplex3(p, Seed{other}).value; }, 100, 200000)) < 0.03);

    // Degenerate seeds must still give normal noise.
    for (const u64 seed : std::initializer_list<u64>{0, 1, ~0ull, 0xFFFFFFFFull, 0xFFFFFFFF00000000ull}) {
        Random rng(Seed{4});
        f64 squares = 0;
        for (int i = 0; i < 100000; ++i) {
            const f64 v = simplex3(randomPoint(rng, 1e4), Seed{seed}).value;
            squares += v * v;
        }
        CHECK(std::fabs(std::sqrt(squares / 100000) - (kSimplexRms)) < 0.01);
    }

    const Fractal a({500, 6}, kSeed), b({500, 6}, Seed{kSeed.value + 1});
    CHECK(std::fabs(correlation([&](dvec3 p) { return a.fbm(p).value; }, [&](dvec3 p) { return b.fbm(p).value; }, 1e5,
                                100000)) < 0.03);
}

TEST_CASE("noise: analytic gradients match finite differences, including warps and ridges") {
    CHECK(gradientError([](dvec3 p) { return simplex3(p, kSeed); }, 100, 1e-5, 20000) < 1e-6);
    const Fractal f({1.0, 5}, kSeed);
    CHECK(gradientError([&](dvec3 p) { return f.fbm(p); }, 100, 1e-6, 20000) < 1e-5);
    CHECK(gradientError([&](dvec3 p) { return f.fbm(p, 0.15); }, 100, 1e-6, 20000) < 1e-5);
    CHECK(gradientError([&](dvec3 p) { return f.ridged(p); }, 100, 1e-6, 20000) < 1e-3);
    const DomainWarp warp({2.0, 2}, 0.7, kSeed.child("warp"));
    CHECK(gradientError(
              [&](dvec3 p) {
                  const auto q = warp.apply(p);
                  return q.pullBack(f.fbm(q.position));
              },
              100, 1e-6, 20000) < 1e-3);
}

TEST_CASE("fractals: unit RMS at any octave count, and cutting detail keeps the mean") {
    for (const int octaves : {1, 4, 9}) {
        const Fractal f({1000, octaves}, kSeed);
        Random rng(Seed{5});
        constexpr int kSamples = 200000;
        f64 sum = 0, squares = 0, ridge = 0, ridgeCoarse = 0, lo = 1, hi = 0;
        for (int i = 0; i < kSamples; ++i) {
            const dvec3 p = randomPoint(rng, 1e7);
            const f64 v = f.fbm(p).value, r = f.ridged(p).value;
            sum += v;
            squares += v * v;
            ridge += r;
            ridgeCoarse += f.ridged(p, 300).value;
            lo = std::min(lo, r);
            hi = std::max(hi, r);
        }
        CHECK(std::fabs(sum / kSamples - (0.0)) < 0.02);
        CHECK(std::fabs(std::sqrt(squares / kSamples) - (1.0)) < 0.02);
        CHECK(lo >= 0.0);
        CHECK(hi <= 1.0);
        // Dropping detail must not raise or lower the terrain as a whole.
        CHECK(std::fabs(ridgeCoarse / kSamples - (ridge / kSamples)) < 0.015);
    }
}

TEST_CASE("fractals: detail fades continuously with the cutoff") {
    const Fractal f({1000, 8}, kSeed), coarse({1000, 3}, kSeed);
    Random rng(Seed{6});
    f64 worst = 0;
    for (int i = 0; i < 20000; ++i) {
        const dvec3 p = randomPoint(rng, 1e5);
        // A cutoff well below the last octave changes nothing at all.
        CHECK(f.fbm(p, 1.0).value == f.fbm(p).value);
        // Moving the cutoff slightly moves the result slightly: no popping.
        for (const f64 cut : {500.0, 250.0, 125.0, 100.0}) {
            worst = std::max(worst, std::fabs(f.fbm(p, cut * 0.9999).value - f.fbm(p, cut * 1.0001).value));
            worst = std::max(worst, std::fabs(f.ridged(p, cut * 0.9999).value - f.ridged(p, cut * 1.0001).value));
        }
    }
    CHECK(worst < 1e-3);
}

TEST_CASE("noise: 1 mm steps resolve at a 6,400 km radius") {
    // At a 6,400 km radius, 1 mm steps must still resolve 1 m wavelength noise.
    const Fractal f({1.0, 1}, kSeed);
    Random rng(Seed{7});
    f64 worst = 0;
    for (int i = 0; i < 20000; ++i) {
        const dvec3 p{6.4e6 + rng.range(0, 100), rng.range(-100, 100), rng.range(-100, 100)};
        const Jet a = f.fbm(p), b = f.fbm({p.x + 1e-3, p.y, p.z});
        worst = std::max(worst, std::fabs((b.value - a.value) / 1e-3 - 0.5 * (a.gradient.x + b.gradient.x)));
    }
    CHECK(worst < 1e-3);
}

TEST_CASE("simplex noise: the SIMD kernel matches the portable one to the last bit") {
    Random rng(Seed{9});
    int differences = 0;
    for (int i = 0; i < 300000; ++i) {
        dvec3 p = randomPoint(rng, i % 2 ? 50 : 1e8);
        if (i % 7 == 0) p = glm::floor(p); // exact lattice borders
        const Seed seed{rng.nextU64()};
        const Jet a = simplex3(p, seed), b = simplex3Reference(p, seed);
        BitDigest da, db;
        for (const f64 v : {a.value, a.gradient.x, a.gradient.y, a.gradient.z}) da.add(v);
        for (const f64 v : {b.value, b.gradient.x, b.gradient.y, b.gradient.z}) db.add(v);
        differences += da.hash != db.hash;
    }
    CHECK(differences == 0);
}

TEST_CASE("noise: exact reference values; a change here changes every generated world") {
    struct Reference {
        dvec3 p;
        u64 bits;
    };
    const Reference references[] = {
        {{0.1, 0.2, 0.3}, 0xBFCE64B3F569339Aull},
        {{1.5, -2.25, 0.75}, 0xBFE43E19122AE637ull},
        {{-7.3, 4.4, 11.9}, 0xBFC1502312DC5A47ull},
        {{123.456, -654.321, 42.0}, 0x3FD521F078E7F3F4ull},
        {{6371000.125, -12.5, 98765.4321}, 0x3FDDBD0A08E62410ull},
        {{-250000000.5, 125000000.25, 3.0}, 0x3FA440ABEDA593EAull},
    };
    for (const auto& r : references) CHECK(std::bit_cast<u64>(simplex3(r.p, kSeed).value) == r.bits);

    BitDigest digest;
    Random rng(Seed{8});
    const Fractal f({1000, 7, 2.03, 0.47}, kSeed);
    const DomainWarp warp({4000, 2}, 300, kSeed);
    for (int i = 0; i < 20000; ++i) {
        const dvec3 p = randomPoint(rng, 6.4e6);
        const auto q = warp.apply(p);
        for (const Jet& j : {simplex3(p, Seed{rng.nextU64()}), f.fbm(p, 37), q.pullBack(f.ridged(q.position))}) {
            digest.add(j.value);
            digest.add(j.gradient.x);
            digest.add(j.gradient.y);
            digest.add(j.gradient.z);
        }
    }
    CHECK(digest.hash == 0x6DCAF43017D216A2ull);
}
