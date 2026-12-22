#include "noise/fractal.h"

#include <algorithm>
#include <cmath>

#include "noise/simplex.h"

namespace exo::noise {
namespace {

// Rotation from the quaternion (4,1,2,3), about 86 degrees around (1,2,3).
// Rational entries keep it exact enough to need no trigonometry.
constexpr f64 kRotation[9] = {
    4.0 / 30.0, -20.0 / 30.0, 22.0 / 30.0, 28.0 / 30.0, 10.0 / 30.0, 4.0 / 30.0, -10.0 / 30.0, 20.0 / 30.0, 20.0 / 30.0,
};

// The ridge profile was tuned for noise with this RMS (see the audit, 3.3).
constexpr f64 kRidgeRms = 0.437;
constexpr f64 kRidgeRounding = 0.006;
// Mean of the ridge profile over simplex3, before the ridge feedback weight.
constexpr f64 kRidgeMean = 0.46394;

} // namespace

Fractal::Fractal(const FractalDesc& desc, Seed seed) : m_count(std::clamp(desc.octaves, 1, kMaxOctaves)) {
    f64 rotation[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    f64 frequency = 1.0 / desc.wavelength;
    f64 amplitude = 1.0, sum = 0.0, sumSquares = 0.0;
    for (int i = 0; i < m_count; ++i) {
        Octave& o = m_octaves[static_cast<std::size_t>(i)];
        const Seed octaveSeed = seed.child("octave", static_cast<u64>(i));
        o.seed = prepareSeed(octaveSeed);
        const u64 r = octaveSeed.child("offset").value;
        for (int e = 0; e < 9; ++e) o.m[e] = rotation[e] * frequency;
        // Offsets within 64 lattice cells, in steps of 1/16384.
        o.offset = {static_cast<f64>(r & 0xFFFFF) * 0x1p-14, static_cast<f64>((r >> 20) & 0xFFFFF) * 0x1p-14,
                    static_cast<f64>((r >> 40) & 0xFFFFF) * 0x1p-14};
        o.wavelength = 1.0 / frequency;
        o.amplitude = amplitude;
        sum += amplitude;
        sumSquares += amplitude * amplitude;

        f64 next[9];
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col)
                next[row * 3 + col] = kRotation[row * 3] * rotation[col] + kRotation[row * 3 + 1] * rotation[3 + col] +
                                      kRotation[row * 3 + 2] * rotation[6 + col];
        std::copy(next, next + 9, rotation);
        frequency *= desc.lacunarity;
        amplitude *= desc.gain;
    }
    m_fbmScale = 1.0 / (kSimplexRms * std::sqrt(sumSquares));
    m_ridgedScale = 1.0 / sum;
}

Jet Fractal::sample(const Octave& o, const dvec3& p) {
    const f64* m = o.m;
    const Jet n =
        simplex3({m[0] * p.x + m[1] * p.y + m[2] * p.z + o.offset.x, m[3] * p.x + m[4] * p.y + m[5] * p.z + o.offset.y,
                  m[6] * p.x + m[7] * p.y + m[8] * p.z + o.offset.z},
                 o.seed);
    const dvec3& g = n.gradient;
    return {n.value,
            {m[0] * g.x + m[3] * g.y + m[6] * g.z, m[1] * g.x + m[4] * g.y + m[7] * g.z,
             m[2] * g.x + m[5] * g.y + m[8] * g.z}};
}

Jet Fractal::fbm(const dvec3& p, f64 minWavelength) const {
    Jet total;
    for (int i = 0; i < m_count; ++i) {
        const Octave& o = m_octaves[static_cast<std::size_t>(i)];
        const f64 w = detailWeight(o.wavelength, minWavelength);
        if (w == 0.0) break;
        total += sample(o, p) * (o.amplitude * w);
    }
    return total * m_fbmScale;
}

int Fractal::octavesAt(const dvec3& origin, f64 minWavelength, std::span<LatticeOctave> out) const {
    int used = 0;
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = {};
        if (static_cast<int>(i) >= m_count) continue;
        const Octave& o = m_octaves[i];
        const f64 w = detailWeight(o.wavelength, minWavelength);
        if (w == 0.0) continue;
        const f64* m = o.m;
        const LatticePoint at = toLattice({m[0] * origin.x + m[1] * origin.y + m[2] * origin.z + o.offset.x,
                                           m[3] * origin.x + m[4] * origin.y + m[5] * origin.z + o.offset.y,
                                           m[6] * origin.x + m[7] * origin.y + m[8] * origin.z + o.offset.z});
        for (int row = 0; row < 3; ++row) out[i].rows[row] = vec3(m[row * 3], m[row * 3 + 1], m[row * 3 + 2]);
        out[i].amplitude = static_cast<f32>(o.amplitude * w * m_fbmScale);
        out[i].cell = at.cell;
        out[i].offset = at.offset;
        out[i].seed = o.seed;
        ++used;
    }
    return used;
}

Jet Fractal::ridged(const dvec3& p, f64 minWavelength) const {
    Jet total;
    Jet weight(1.0);
    for (int i = 0; i < m_count; ++i) {
        const Octave& o = m_octaves[static_cast<std::size_t>(i)];
        const f64 w = detailWeight(o.wavelength, minWavelength);
        Jet ridge(kRidgeMean);
        if (w > 0.0) {
            const Jet n = sample(o, p) * (kRidgeRms / kSimplexRms);
            ridge = lerp(ridge, square(1.0 - softAbs(n, kRidgeRounding)), Jet(w));
        }
        const Jet v = ridge * weight;
        total += v * o.amplitude;
        // The audit's min(1, 1.6 v) without its crease, and with a floor of about a third: valleys that lose all
        // detail turn mountains into a web of thin ridges around flat cells.
        weight = smoothstep(-0.45, 0.7, v);
    }
    return total * m_ridgedScale;
}

DomainWarp::DomainWarp(const FractalDesc& desc, f64 amplitude, Seed seed)
    : m_axis{Fractal(desc, seed.child("x")), Fractal(desc, seed.child("y")), Fractal(desc, seed.child("z"))},
      m_amplitude(amplitude) {}

DomainWarp::Result DomainWarp::apply(const dvec3& p, f64 minWavelength) const {
    Result r;
    r.x = Jet(p.x, {1, 0, 0}) + m_axis[0].fbm(p, minWavelength) * m_amplitude;
    r.y = Jet(p.y, {0, 1, 0}) + m_axis[1].fbm(p, minWavelength) * m_amplitude;
    r.z = Jet(p.z, {0, 0, 1}) + m_axis[2].fbm(p, minWavelength) * m_amplitude;
    r.position = {r.x.value, r.y.value, r.z.value};
    return r;
}

} // namespace exo::noise
