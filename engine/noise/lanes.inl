// Four points at a time: the noise library on SIMD lanes, for code that samples many points.
//
// Include this inside a .cpp file, within a namespace of its own, after the headers it lists. Define EXO_LANES_AVX2 to 1
// for AVX2 or 0 for the portable version. Both, and the one-point functions in simplex.h and fractal.h, do the same
// arithmetic in the same order and return the same bits; tests/unit/noise_test.cpp checks it.
//
// Needs: noise/fractal.h, noise/simplex.h, <algorithm>, <cmath>, and <immintrin.h> for AVX2.

using noise::Fractal;
using noise::DomainWarp;
using noise::LatticeSeed;
using noise::CornerCache;

// Left to themselves, GCC and Clang keep some of these tiny functions as calls, which costs more than the arithmetic.
// Visual Studio is the other way round: forced to inline all of it into the kernels, it was still compiling them after
// 40 minutes. There only the intrinsic wrappers are forced, and the large functions stay calls.
#if defined(_MSC_VER) && !defined(__clang__)
#if EXO_LANES_AVX2
#define EXO_LANE_INLINE __forceinline
#else
#define EXO_LANE_INLINE inline
#endif
#if defined(EXO_T_FORCE) && EXO_LANES_AVX2
#define EXO_LANE_MATH __forceinline
#else
#define EXO_LANE_MATH inline
#endif
#define EXO_LANE_CALL __declspec(noinline)
#else
#define EXO_LANE_INLINE __attribute__((always_inline)) inline
#define EXO_LANE_MATH __attribute__((always_inline)) inline
#define EXO_LANE_CALL inline
#endif

#if EXO_LANES_AVX2

struct F4 {
    __m256d v;
    F4() : v(_mm256_setzero_pd()) {}
    F4(__m256d x) : v(x) {}
    F4(f64 x) : v(_mm256_set1_pd(x)) {}
};
struct Mask4 {
    __m256d v;
};
struct U4 {
    __m128i v;
    U4(__m128i x) : v(x) {}
    U4(u32 x) : v(_mm_set1_epi32(static_cast<int>(x))) {}
};
EXO_LANE_INLINE F4 load(const f64* p) { return _mm256_loadu_pd(p); }
EXO_LANE_INLINE void store(f64* p, F4 a) { _mm256_storeu_pd(p, a.v); }
EXO_LANE_INLINE F4 operator+(F4 a, F4 b) { return _mm256_add_pd(a.v, b.v); }
EXO_LANE_INLINE F4 operator-(F4 a, F4 b) { return _mm256_sub_pd(a.v, b.v); }
EXO_LANE_INLINE F4 operator*(F4 a, F4 b) { return _mm256_mul_pd(a.v, b.v); }
EXO_LANE_INLINE F4 operator/(F4 a, F4 b) { return _mm256_div_pd(a.v, b.v); }
EXO_LANE_INLINE F4 operator-(F4 a) { return _mm256_xor_pd(a.v, _mm256_set1_pd(-0.0)); }
EXO_LANE_INLINE Mask4 operator<(F4 a, F4 b) { return {_mm256_cmp_pd(a.v, b.v, _CMP_LT_OQ)}; }
EXO_LANE_INLINE Mask4 operator>=(F4 a, F4 b) { return {_mm256_cmp_pd(a.v, b.v, _CMP_GE_OQ)}; }
EXO_LANE_INLINE Mask4 operator&(Mask4 a, Mask4 b) { return {_mm256_and_pd(a.v, b.v)}; }
EXO_LANE_INLINE Mask4 operator|(Mask4 a, Mask4 b) { return {_mm256_or_pd(a.v, b.v)}; }
EXO_LANE_INLINE Mask4 operator!(Mask4 a) { return {_mm256_xor_pd(a.v, _mm256_castsi256_pd(_mm256_set1_epi64x(-1)))}; }
EXO_LANE_INLINE F4 select(Mask4 m, F4 yes, F4 no) { return _mm256_blendv_pd(no.v, yes.v, m.v); }
EXO_LANE_INLINE F4 oneIf(Mask4 m) { return _mm256_and_pd(m.v, _mm256_set1_pd(1.0)); }
EXO_LANE_INLINE i32 bits(Mask4 m) { return _mm256_movemask_pd(m.v); }
EXO_LANE_INLINE bool any(Mask4 m) { return bits(m) != 0; }
EXO_LANE_INLINE Mask4 same(F4 a, F4 b) { return {_mm256_cmp_pd(a.v, b.v, _CMP_EQ_OQ)}; }
EXO_LANE_INLINE f64 first(F4 a) { return _mm256_cvtsd_f64(a.v); }
EXO_LANE_INLINE F4 max(F4 a, F4 b) { return _mm256_max_pd(a.v, b.v); }
EXO_LANE_INLINE F4 min(F4 a, F4 b) { return _mm256_min_pd(a.v, b.v); }
EXO_LANE_INLINE F4 squareRoot(F4 a) { return _mm256_sqrt_pd(a.v); }
EXO_LANE_INLINE F4 floor4(F4 a) { return _mm256_floor_pd(a.v); }
EXO_LANE_INLINE F4 absolute(F4 a) { return _mm256_andnot_pd(_mm256_set1_pd(-0.0), a.v); }
EXO_LANE_INLINE F4 withSign(F4 magnitude, F4 sign) {
    return _mm256_or_pd(magnitude.v, _mm256_and_pd(_mm256_set1_pd(-0.0), sign.v));
}
EXO_LANE_INLINE U4 toInteger(F4 a) { return _mm256_cvttpd_epi32(a.v); }
EXO_LANE_INLINE F4 fromSigned(U4 a) { return _mm256_cvtepi32_pd(a.v); }
EXO_LANE_INLINE U4 operator+(U4 a, U4 b) { return _mm_add_epi32(a.v, b.v); }
EXO_LANE_INLINE U4 operator*(U4 a, U4 b) { return _mm_mullo_epi32(a.v, b.v); }
EXO_LANE_INLINE U4 operator^(U4 a, U4 b) { return _mm_xor_si128(a.v, b.v); }
template <int N> EXO_LANE_INLINE U4 shiftRight(U4 a) { return _mm_srli_epi32(a.v, N); }

#else

#define EXO_EACH_LANE for (int n = 0; n < 4; ++n)
struct F4 {
    f64 v[4];
    F4() : v{} {}
    F4(f64 x) : v{x, x, x, x} {}
};
struct Mask4 {
    bool v[4];
};
struct U4 {
    u32 v[4];
    U4() : v{} {}
    U4(u32 x) : v{x, x, x, x} {}
};
#define EXO_LANE_OP(Out, In, signature, expression)                                                                    \
    EXO_LANE_INLINE Out signature {                                                                                           \
        Out r;                                                                                                         \
        EXO_EACH_LANE r.v[n] = expression;                                                                             \
        return r;                                                                                                      \
    }
EXO_LANE_OP(F4, F4, load(const f64* p), p[n])
EXO_LANE_INLINE void store(f64* p, const F4& a) { EXO_EACH_LANE p[n] = a.v[n]; }
EXO_LANE_OP(F4, F4, operator+(const F4& a, const F4& b), a.v[n] + b.v[n])
EXO_LANE_OP(F4, F4, operator-(const F4& a, const F4& b), a.v[n] - b.v[n])
EXO_LANE_OP(F4, F4, operator*(const F4& a, const F4& b), a.v[n] * b.v[n])
EXO_LANE_OP(F4, F4, operator/(const F4& a, const F4& b), a.v[n] / b.v[n])
EXO_LANE_OP(F4, F4, operator-(const F4& a), -a.v[n])
EXO_LANE_OP(Mask4, F4, operator<(const F4& a, const F4& b), a.v[n] < b.v[n])
EXO_LANE_OP(Mask4, F4, operator>=(const F4& a, const F4& b), a.v[n] >= b.v[n])
EXO_LANE_OP(Mask4, Mask4, operator&(const Mask4& a, const Mask4& b), a.v[n] && b.v[n])
EXO_LANE_OP(Mask4, Mask4, operator|(const Mask4& a, const Mask4& b), a.v[n] || b.v[n])
EXO_LANE_OP(Mask4, Mask4, operator!(const Mask4& a), !a.v[n])
EXO_LANE_OP(F4, F4, select(const Mask4& m, const F4& yes, const F4& no), m.v[n] ? yes.v[n] : no.v[n])
EXO_LANE_OP(F4, F4, oneIf(const Mask4& m), m.v[n] ? 1.0 : 0.0)
EXO_LANE_INLINE i32 bits(const Mask4& m) {
    i32 r = 0;
    EXO_EACH_LANE r |= m.v[n] ? 1 << n : 0;
    return r;
}
EXO_LANE_INLINE bool any(const Mask4& m) { return bits(m) != 0; }
EXO_LANE_OP(Mask4, F4, same(const F4& a, const F4& b), a.v[n] == b.v[n])
EXO_LANE_INLINE f64 first(const F4& a) { return a.v[0]; }
EXO_LANE_OP(F4, F4, max(const F4& a, const F4& b), a.v[n] > b.v[n] ? a.v[n] : b.v[n])
EXO_LANE_OP(F4, F4, min(const F4& a, const F4& b), a.v[n] < b.v[n] ? a.v[n] : b.v[n])
EXO_LANE_OP(F4, F4, squareRoot(const F4& a), std::sqrt(a.v[n]))
EXO_LANE_OP(F4, F4, floor4(const F4& a), std::floor(a.v[n]))
EXO_LANE_OP(F4, F4, absolute(const F4& a), std::fabs(a.v[n]))
EXO_LANE_OP(F4, F4, withSign(const F4& magnitude, const F4& sign), std::copysign(magnitude.v[n], sign.v[n]))
EXO_LANE_OP(U4, F4, toInteger(const F4& a), static_cast<u32>(static_cast<i32>(a.v[n])))
EXO_LANE_OP(F4, U4, fromSigned(const U4& a), static_cast<f64>(static_cast<i32>(a.v[n])))
EXO_LANE_OP(U4, U4, operator+(const U4& a, const U4& b), a.v[n] + b.v[n])
EXO_LANE_OP(U4, U4, operator*(const U4& a, const U4& b), a.v[n] * b.v[n])
EXO_LANE_OP(U4, U4, operator^(const U4& a, const U4& b), a.v[n] ^ b.v[n])
template <int N> EXO_LANE_OP(U4, U4, shiftRight(const U4& a), a.v[n] >> N)
#undef EXO_LANE_OP
#undef EXO_EACH_LANE

#endif

// --- noise::Jet and its functions, on lanes. See jet.h.

struct Vec4 {
    F4 x, y, z;
};
struct Jet4 {
    F4 value;
    Vec4 gradient;
    Jet4() = default;
    Jet4(f64 v) : value(v) {}
    Jet4(const F4& v, const Vec4& g) : value(v), gradient(g) {}
};
EXO_LANE_MATH Vec4 operator+(const Vec4& a, const Vec4& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
EXO_LANE_MATH Vec4 operator-(const Vec4& a, const Vec4& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
EXO_LANE_MATH Vec4 operator-(const Vec4& a) { return {-a.x, -a.y, -a.z}; }
EXO_LANE_MATH Vec4 operator*(const Vec4& a, const F4& s) { return {a.x * s, a.y * s, a.z * s}; }
EXO_LANE_MATH Jet4 operator+(const Jet4& a, const Jet4& b) { return {a.value + b.value, a.gradient + b.gradient}; }
EXO_LANE_MATH Jet4 operator-(const Jet4& a, const Jet4& b) { return {a.value - b.value, a.gradient - b.gradient}; }
EXO_LANE_MATH Jet4 operator-(const Jet4& a) { return {-a.value, -a.gradient}; }
EXO_LANE_MATH Jet4 operator*(const Jet4& a, const Jet4& b) {
    return {a.value * b.value, b.gradient * a.value + a.gradient * b.value};
}
EXO_LANE_MATH Jet4 operator*(const Jet4& a, f64 s) { return {a.value * F4(s), a.gradient * F4(s)}; }
EXO_LANE_MATH Jet4 operator*(f64 s, const Jet4& a) { return a * s; }
EXO_LANE_MATH Jet4 operator+(const Jet4& a, f64 s) { return {a.value + F4(s), a.gradient}; }
EXO_LANE_MATH Jet4 operator+(f64 s, const Jet4& a) { return a + s; }
EXO_LANE_MATH Jet4 operator-(const Jet4& a, f64 s) { return {a.value - F4(s), a.gradient}; }
EXO_LANE_MATH Jet4 operator-(f64 s, const Jet4& a) { return {F4(s) - a.value, -a.gradient}; }
EXO_LANE_MATH Jet4& operator+=(Jet4& a, const Jet4& b) { return a = a + b; }
EXO_LANE_MATH Jet4 chain(const Jet4& a, const F4& value, const F4& derivative) { return {value, a.gradient * derivative}; }
EXO_LANE_MATH Jet4 square(const Jet4& a) { return chain(a, a.value * a.value, F4(2.0) * a.value); }
EXO_LANE_MATH Jet4 softAbs(const Jet4& a, f64 eps) {
    const F4 r = squareRoot(a.value * a.value + F4(eps));
    return chain(a, r, a.value / r);
}
EXO_LANE_MATH Jet4 smoothstep(f64 e0, f64 e1, const Jet4& a) {
    const f64 inv = 1.0 / (e1 - e0);
    const F4 t = min(max((a.value - F4(e0)) * F4(inv), F4(0.0)), F4(1.0));
    return chain(a, t * t * (F4(3.0) - F4(2.0) * t), F4(6.0) * t * (F4(1.0) - t) * F4(inv));
}
EXO_LANE_MATH Jet4 lerp(const Jet4& a, const Jet4& b, const Jet4& t) { return a + (b - a) * t; }
EXO_LANE_MATH bool anyPositive(const Jet4& a) { return any(F4(0.0) < a.value); }

// --- simplex3. See simplex.cpp for the reasoning.

template <int Shift> EXO_LANE_MATH U4 scramble(const U4& v, u32 m) {
    const U4 r = v * U4(m);
    return r ^ shiftRight<Shift>(r);
}

EXO_LANE_CALL Vec4 hashedGradient(const U4& x, const U4& y, const U4& z, const LatticeSeed& seed) {
    const U4 hx = scramble<15>(x ^ U4(seed.x), 0x9E3779B1u), hy = scramble<14>(y ^ U4(seed.y), 0x85EBCA77u),
             hz = scramble<16>(z ^ U4(seed.z), 0xC2B2AE3Du);
    U4 a = scramble<15>(hx + hz, 0x27D4EB2Fu);
    U4 b = scramble<13>((hy ^ hz) + a + U4(seed.w), 0x165667B1u);
    a = scramble<16>(a + b, 0x9E3779B1u);
    b = scramble<15>(b ^ a, 0x85EBCA77u);

    F4 gx = fromSigned(a) * F4(0x1p-31), gy = fromSigned(b) * F4(0x1p-31);
    const F4 ax = absolute(gx), ay = absolute(gy);
    const F4 gz = (F4(1.0) - ax) - ay;
    const Mask4 lower = gz < F4(0.0);
    gx = select(lower, withSign(F4(1.0) - ay, gx), gx);
    gy = select(lower, withSign(F4(1.0) - ax, gy), gy);
    const F4 q = (gx * gx + gy * gy) + gz * gz;
    const F4 y0 = F4(noise::kRootC0) + q * (F4(noise::kRootC1) + q * F4(noise::kRootC2));
    const F4 inverse = y0 * (F4(1.5) - (F4(0.5) * q) * (y0 * y0));
    return {gx * inverse, gy * inverse, gz * inverse};
}

EXO_LANE_MATH void addCorner(Jet4& sum, const Vec4& d, const Vec4& g) {
    const F4 t = max(F4(0.5) - ((d.x * d.x + d.y * d.y) + d.z * d.z), F4(0.0));
    const F4 t2 = t * t, t4 = t2 * t2;
    const F4 along = (g.x * d.x + g.y * d.y) + g.z * d.z;
    const F4 pull = ((t2 * t) * along) * F4(-8.0);
    sum.value = sum.value + t4 * along;
    sum.gradient = sum.gradient + (g * t4 + d * pull);
}

EXO_LANE_CALL Jet4 simplex(const Vec4& p, const LatticeSeed& seed, CornerCache::Entry& cache) {
    const F4 skew = (p.x + p.y + p.z) * F4(1.0 / 3.0);
    const F4 i = floor4(p.x + skew), j = floor4(p.y + skew), k = floor4(p.z + skew);
    const F4 u = ((i + j) + k) * F4(1.0 / 6.0);
    const Vec4 d0{p.x - (i - u), p.y - (j - u), p.z - (k - u)};
    const Mask4 xy = d0.x >= d0.y, yz = d0.y >= d0.z, zx = d0.z >= d0.x;
    const Vec4 s1{oneIf(xy & !zx), oneIf(yz & !xy), oneIf(zx & !yz)};
    const Vec4 s2{oneIf(xy | !zx), oneIf(yz | !xy), oneIf(zx | !yz)};
    const Vec4 d1{(d0.x - s1.x) + F4(1.0 / 6.0), (d0.y - s1.y) + F4(1.0 / 6.0), (d0.z - s1.z) + F4(1.0 / 6.0)};
    const Vec4 d2{(d0.x - s2.x) + F4(1.0 / 3.0), (d0.y - s2.y) + F4(1.0 / 3.0), (d0.z - s2.z) + F4(1.0 / 3.0)};
    const Vec4 d3{(d0.x - F4(1.0)) + F4(0.5), (d0.y - F4(1.0)) + F4(0.5), (d0.z - F4(1.0)) + F4(0.5)};

    const i32 order = bits(xy) | bits(yz) << 4 | bits(zx) << 8;
    const auto allIn = [&](f64 cx, f64 cy, f64 cz) {
        return bits(same(i, F4(cx)) & same(j, F4(cy)) & same(k, F4(cz))) == 15;
    };
    Jet4 n;
    bool cached = order == cache.order && allIn(cache.x, cache.y, cache.z);
    if (!cached && ((order & 0x111) * 15 == order) && allIn(first(i), first(j), first(k))) {
        cache.x = first(i);
        cache.y = first(j);
        cache.z = first(k);
        cache.order = order;
        const i32 x = static_cast<i32>(cache.x), y = static_cast<i32>(cache.y), z = static_cast<i32>(cache.z);
        const auto step = [](const F4& s) { return static_cast<i32>(first(s)); };
        cache.gradient[0] = noise::cornerGradient(seed, x, y, z);
        cache.gradient[1] = noise::cornerGradient(seed, x + step(s1.x), y + step(s1.y), z + step(s1.z));
        cache.gradient[2] = noise::cornerGradient(seed, x + step(s2.x), y + step(s2.y), z + step(s2.z));
        cache.gradient[3] = noise::cornerGradient(seed, x + 1, y + 1, z + 1);
        cached = true;
    }
    if (cached) {
        const auto corner = [&cache](int c) {
            const dvec3& g = cache.gradient[c];
            return Vec4{F4(g.x), F4(g.y), F4(g.z)};
        };
        addCorner(n, d0, corner(0));
        addCorner(n, d1, corner(1));
        addCorner(n, d2, corner(2));
        addCorner(n, d3, corner(3));
    } else {
        const U4 x = toInteger(i), y = toInteger(j), z = toInteger(k);
        addCorner(n, d0, hashedGradient(x, y, z, seed));
        addCorner(n, d1, hashedGradient(x + toInteger(s1.x), y + toInteger(s1.y), z + toInteger(s1.z), seed));
        addCorner(n, d2, hashedGradient(x + toInteger(s2.x), y + toInteger(s2.y), z + toInteger(s2.z), seed));
        addCorner(n, d3, hashedGradient(x + U4(1u), y + U4(1u), z + U4(1u), seed));
    }
    return n * noise::kSimplexScale;
}

// --- Fractal and DomainWarp. See fractal.cpp. Fractals that share a cache need slots of their own: assignSlots().

EXO_LANE_MATH Jet4 sampleOctave(const Fractal::Octave& o, const Vec4& p, CornerCache::Entry& cache) {
    const f64* m = o.m;
    const auto row = [&](int r, f64 offset) {
        return ((F4(m[r]) * p.x + F4(m[r + 1]) * p.y) + F4(m[r + 2]) * p.z) + F4(offset);
    };
    const Jet4 n = simplex({row(0, o.offset.x), row(3, o.offset.y), row(6, o.offset.z)}, o.seed, cache);
    const Vec4& g = n.gradient;
    const auto column = [&](int c) { return (F4(m[c]) * g.x + F4(m[c + 3]) * g.y) + F4(m[c + 6]) * g.z; };
    return {n.value, {column(0), column(1), column(2)}};
}

EXO_LANE_CALL Jet4 fbm(const Fractal& f, const Vec4& p, f64 minWavelength, CornerCache& cache) {
    CornerCache::Entry* entry = &cache.entries[static_cast<size_t>(f.firstSlot())];
    Jet4 total;
    for (const Fractal::Octave& o : f.data()) {
        const f64 w = noise::detailWeight(o.wavelength, minWavelength);
        if (w == 0.0) break;
        total += sampleOctave(o, p, *entry++) * (o.amplitude * w);
    }
    return total * f.fbmScale();
}

EXO_LANE_CALL Jet4 ridged(const Fractal& f, const Vec4& p, f64 minWavelength, CornerCache& cache) {
    CornerCache::Entry* entry = &cache.entries[static_cast<size_t>(f.firstSlot())];
    Jet4 total, weight(1.0);
    for (const Fractal::Octave& o : f.data()) {
        const f64 w = noise::detailWeight(o.wavelength, minWavelength);
        Jet4 ridge(noise::kRidgeMean);
        if (w > 0.0) {
            const Jet4 n = sampleOctave(o, p, *entry++) * (noise::kRidgeRms / noise::kSimplexRms);
            ridge = lerp(ridge, square(1.0 - softAbs(n, noise::kRidgeRounding)), Jet4(w));
        }
        const Jet4 v = ridge * weight;
        total += v * o.amplitude;
        weight = smoothstep(-0.45, 0.7, v);
    }
    return total * f.ridgedScale();
}

struct Warped {
    Vec4 position;
    Jet4 x, y, z;
    Jet4 pullBack(const Jet4& f) const {
        return {f.value, (x.gradient * f.gradient.x + y.gradient * f.gradient.y) + z.gradient * f.gradient.z};
    }
};
EXO_LANE_CALL Warped warp(const DomainWarp& w, const Vec4& p, f64 minWavelength, CornerCache& cache) {
    const F4 one(1.0), zero(0.0);
    Warped r;
    r.x = Jet4(p.x, {one, zero, zero}) + fbm(w.axis(0), p, minWavelength, cache) * w.amplitude();
    r.y = Jet4(p.y, {zero, one, zero}) + fbm(w.axis(1), p, minWavelength, cache) * w.amplitude();
    r.z = Jet4(p.z, {zero, zero, one}) + fbm(w.axis(2), p, minWavelength, cache) * w.amplitude();
    r.position = {r.x.value, r.y.value, r.z.value};
    return r;
}
