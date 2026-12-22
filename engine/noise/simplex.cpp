#include "noise/simplex.h"

#include <algorithm>
#include <cmath>

#if defined(__x86_64__) || defined(_M_X64)
#define EXO_NOISE_AVX2 1
#include <immintrin.h>
#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#define EXO_TARGET_AVX2
#else
#define EXO_TARGET_AVX2 __attribute__((target("avx2")))
#endif
#endif

// The scalar and AVX2 kernels do the same arithmetic in the same order, so they return the same bits. Tests check that.
namespace exo::noise {
namespace {

constexpr f64 kSkew = 1.0 / 3.0;
constexpr f64 kUnskew = 1.0 / 6.0;
// Unskewed offset of each tetrahedron corner, before subtracting its integer step.
constexpr f64 kCornerOffset[4] = {0.0, kUnskew, 2.0 * kUnskew, 0.5};

inline i64 floorToInt(f64 v) {
    const auto i = static_cast<i64>(v);
    return i - static_cast<i64>(v < static_cast<f64>(i));
}

// Lattice steps from the first corner to all four, by the order of the point's coordinates in the cell.
struct Steps {
    alignas(16) i32 x[4], y[4], z[4];
};
constexpr Steps stepsFor(int order) {
    const i32 xy = order & 1, yz = (order >> 1) & 1, zx = (order >> 2) & 1;
    return {{0, xy & (1 - zx), xy | (1 - zx), 1},
            {0, yz & (1 - xy), yz | (1 - xy), 1},
            {0, zx & (1 - yz), zx | (1 - yz), 1}};
}
constexpr Steps kSteps[8] = {stepsFor(0), stepsFor(1), stepsFor(2), stepsFor(3),
                             stepsFor(4), stepsFor(5), stepsFor(6), stepsFor(7)};

struct Cell {
    dvec3 d0{0.0};           // from the first corner to the point
    i32 i = 0, j = 0, k = 0; // lattice coordinates of the first corner
    int order = 0;           // which of the six tetrahedra; index into kSteps
};

inline Cell locate(const dvec3& p) {
    const f64 s = (p.x + p.y + p.z) * kSkew;
    const i64 i = floorToInt(p.x + s), j = floorToInt(p.y + s), k = floorToInt(p.z + s);
    const f64 u = static_cast<f64>(i + j + k) * kUnskew;
    Cell c;
    c.d0.x = p.x - (static_cast<f64>(i) - u);
    c.d0.y = p.y - (static_cast<f64>(j) - u);
    c.d0.z = p.z - (static_cast<f64>(k) - u);
    c.i = static_cast<i32>(i);
    c.j = static_cast<i32>(j);
    c.k = static_cast<i32>(k);
    c.order = static_cast<int>(c.d0.x >= c.d0.y) | static_cast<int>(c.d0.y >= c.d0.z) << 1 |
              static_cast<int>(c.d0.z >= c.d0.x) << 2;
    return c;
}

// Gradients are unit vectors made from two hash words by octahedral mapping. The set of directions is symmetric under
// the cube group, so no axis is favoured, and there is no table to repeat.
Jet simplexScalar(const dvec3& p, const LatticeSeed& seed) {
    const Cell c = locate(p);
    const Steps& step = kSteps[c.order];
    f64 value[4], gx[4], gy[4], gz[4];
    for (int n = 0; n < 4; ++n) {
        const Hash2 h = hashCell(seed, c.i + step.x[n], c.j + step.y[n], c.k + step.z[n]);
        f64 x = static_cast<f64>(static_cast<i32>(h.a)) * 0x1p-31;
        f64 y = static_cast<f64>(static_cast<i32>(h.b)) * 0x1p-31;
        const f64 ax = std::fabs(x), ay = std::fabs(y);
        const f64 z = (1.0 - ax) - ay;
        if (z < 0.0) {
            x = std::copysign(1.0 - ay, x);
            y = std::copysign(1.0 - ax, y);
        }
        const f64 inverse = 1.0 / std::sqrt((x * x + y * y) + z * z);
        x *= inverse;
        y *= inverse;
        const f64 zn = z * inverse;

        const f64 dx = (c.d0.x - step.x[n]) + kCornerOffset[n];
        const f64 dy = (c.d0.y - step.y[n]) + kCornerOffset[n];
        const f64 dz = (c.d0.z - step.z[n]) + kCornerOffset[n];
        const f64 t = std::max(0.5 - ((dx * dx + dy * dy) + dz * dz), 0.0);
        const f64 t2 = t * t, t4 = t2 * t2;
        const f64 along = (x * dx + y * dy) + zn * dz;
        const f64 pull = ((t2 * t) * along) * -8.0;
        value[n] = t4 * along;
        gx[n] = t4 * x + pull * dx;
        gy[n] = t4 * y + pull * dy;
        gz[n] = t4 * zn + pull * dz;
    }
    const auto sum = [](const f64* v) { return ((v[0] + v[2]) + (v[1] + v[3])) * kSimplexScale; };
    return {sum(value), {sum(gx), sum(gy), sum(gz)}};
}

#if EXO_NOISE_AVX2

EXO_TARGET_AVX2 inline __m128i words(u32 v) { return _mm_set1_epi32(static_cast<int>(v)); }
// (v ^ (v >> shift)) after multiplying by m: the step every line of hashCell uses.
template <int Shift> EXO_TARGET_AVX2 inline __m128i scramble(__m128i v, u32 m) {
    v = _mm_mullo_epi32(v, words(m));
    return _mm_xor_si128(v, _mm_srli_epi32(v, Shift));
}

EXO_TARGET_AVX2 inline f64 sum4(__m256d v) {
    const __m128d pair = _mm_add_pd(_mm256_castpd256_pd128(v), _mm256_extractf128_pd(v, 1));
    return _mm_cvtsd_f64(_mm_add_sd(pair, _mm_unpackhi_pd(pair, pair))) * kSimplexScale;
}

EXO_TARGET_AVX2 Jet simplexAvx2(const dvec3& p, const LatticeSeed& seed) {
    const Cell c = locate(p);
    const Steps& step = kSteps[c.order];

    const __m128i sx = _mm_load_si128(reinterpret_cast<const __m128i*>(step.x));
    const __m128i sy = _mm_load_si128(reinterpret_cast<const __m128i*>(step.y));
    const __m128i sz = _mm_load_si128(reinterpret_cast<const __m128i*>(step.z));

    // hashCell for all four corners.
    const __m128i hx = scramble<15>(_mm_xor_si128(_mm_add_epi32(_mm_set1_epi32(c.i), sx), words(seed.x)), 0x9E3779B1u);
    const __m128i hy = scramble<14>(_mm_xor_si128(_mm_add_epi32(_mm_set1_epi32(c.j), sy), words(seed.y)), 0x85EBCA77u);
    const __m128i hz = scramble<16>(_mm_xor_si128(_mm_add_epi32(_mm_set1_epi32(c.k), sz), words(seed.z)), 0xC2B2AE3Du);
    __m128i a = scramble<15>(_mm_add_epi32(hx, hz), 0x27D4EB2Fu);
    __m128i b = scramble<13>(_mm_add_epi32(_mm_add_epi32(_mm_xor_si128(hy, hz), a), words(seed.w)), 0x165667B1u);
    a = scramble<16>(_mm_add_epi32(a, b), 0x9E3779B1u);
    b = scramble<15>(_mm_xor_si128(b, a), 0x85EBCA77u);

    const __m256d one = _mm256_set1_pd(1.0), zero = _mm256_setzero_pd(), sign = _mm256_set1_pd(-0.0);
    __m256d x = _mm256_mul_pd(_mm256_cvtepi32_pd(a), _mm256_set1_pd(0x1p-31));
    __m256d y = _mm256_mul_pd(_mm256_cvtepi32_pd(b), _mm256_set1_pd(0x1p-31));
    const __m256d ax = _mm256_andnot_pd(sign, x), ay = _mm256_andnot_pd(sign, y);
    __m256d z = _mm256_sub_pd(_mm256_sub_pd(one, ax), ay);
    const __m256d lower = _mm256_cmp_pd(z, zero, _CMP_LT_OQ);
    const __m256d foldedX = _mm256_or_pd(_mm256_sub_pd(one, ay), _mm256_and_pd(sign, x));
    const __m256d foldedY = _mm256_or_pd(_mm256_sub_pd(one, ax), _mm256_and_pd(sign, y));
    x = _mm256_blendv_pd(x, foldedX, lower);
    y = _mm256_blendv_pd(y, foldedY, lower);
    const __m256d lengthSquared =
        _mm256_add_pd(_mm256_add_pd(_mm256_mul_pd(x, x), _mm256_mul_pd(y, y)), _mm256_mul_pd(z, z));
    const __m256d inverse = _mm256_div_pd(one, _mm256_sqrt_pd(lengthSquared));
    x = _mm256_mul_pd(x, inverse);
    y = _mm256_mul_pd(y, inverse);
    z = _mm256_mul_pd(z, inverse);

    const __m256d offset = _mm256_loadu_pd(kCornerOffset);
    const __m256d dx = _mm256_add_pd(_mm256_sub_pd(_mm256_set1_pd(c.d0.x), _mm256_cvtepi32_pd(sx)), offset);
    const __m256d dy = _mm256_add_pd(_mm256_sub_pd(_mm256_set1_pd(c.d0.y), _mm256_cvtepi32_pd(sy)), offset);
    const __m256d dz = _mm256_add_pd(_mm256_sub_pd(_mm256_set1_pd(c.d0.z), _mm256_cvtepi32_pd(sz)), offset);
    const __m256d distanceSquared =
        _mm256_add_pd(_mm256_add_pd(_mm256_mul_pd(dx, dx), _mm256_mul_pd(dy, dy)), _mm256_mul_pd(dz, dz));
    const __m256d t = _mm256_max_pd(_mm256_sub_pd(_mm256_set1_pd(0.5), distanceSquared), zero);
    const __m256d t2 = _mm256_mul_pd(t, t), t4 = _mm256_mul_pd(t2, t2);
    const __m256d along =
        _mm256_add_pd(_mm256_add_pd(_mm256_mul_pd(x, dx), _mm256_mul_pd(y, dy)), _mm256_mul_pd(z, dz));
    const __m256d pull = _mm256_mul_pd(_mm256_mul_pd(_mm256_mul_pd(t2, t), along), _mm256_set1_pd(-8.0));
    return {sum4(_mm256_mul_pd(t4, along)),
            {sum4(_mm256_add_pd(_mm256_mul_pd(t4, x), _mm256_mul_pd(pull, dx))),
             sum4(_mm256_add_pd(_mm256_mul_pd(t4, y), _mm256_mul_pd(pull, dy))),
             sum4(_mm256_add_pd(_mm256_mul_pd(t4, z), _mm256_mul_pd(pull, dz)))}};
}

bool detectAvx2() {
#if defined(_MSC_VER) && !defined(__clang__)
    int info[4];
    __cpuid(info, 1);
    const bool osSavesYmm = (info[2] & (1 << 27)) != 0 && (_xgetbv(0) & 6) == 6;
    __cpuidex(info, 7, 0);
    return osSavesYmm && (info[1] & (1 << 5)) != 0;
#else
    __builtin_cpu_init();
    return __builtin_cpu_supports("avx2") != 0;
#endif
}
// Still false if another static initialiser calls in first; the scalar path then gives the same answer.
const bool kHasAvx2 = detectAvx2();

#endif

} // namespace

Jet simplex3(const dvec3& p, const LatticeSeed& preparedSeed) {
#if EXO_NOISE_AVX2
    if (kHasAvx2) return simplexAvx2(p, preparedSeed);
#endif
    return simplexScalar(p, preparedSeed);
}

Jet simplex3(const dvec3& p, Seed seed) { return simplex3(p, prepareSeed(seed)); }

Jet simplex3Reference(const dvec3& p, Seed seed) { return simplexScalar(p, prepareSeed(seed)); }

LatticePoint toLattice(const dvec3& p) {
    const Cell c = locate(p);
    return {glm::ivec3(c.i, c.j, c.k), vec3(c.d0)};
}

} // namespace exo::noise
