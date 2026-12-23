// EXODUS noise: fractal sums and domain warping, with analytic gradients.
//
// Positions are in metres and features are described by wavelength in metres.
// Construct a fractal once (it precomputes one transform per octave) and
// evaluate it from any thread: evaluation is const and does not allocate.
#pragma once

#include <array>
#include <span>

#include "core/random.h"
#include "noise/hash.h"
#include "noise/jet.h"

namespace exo::noise {

struct FractalDesc {
    f64 wavelength = 1000.0; // first octave, metres
    int octaves = 5;         // 1 to kMaxOctaves
    f64 lacunarity = 2.0;    // frequency ratio between octaves
    f64 gain = 0.5;          // amplitude ratio between octaves
};

inline constexpr int kMaxOctaves = 24;

// Weight of a feature when details below minWavelength are not wanted:
// 0 at or below minWavelength, 1 from twice that, smooth in between. Detail
// therefore fades in as a cutoff falls, instead of popping.
constexpr f64 detailWeight(f64 wavelength, f64 minWavelength) {
    if (minWavelength <= 0.0 || wavelength >= 2.0 * minWavelength) return 1.0;
    if (wavelength <= minWavelength) return 0.0;
    const f64 t = wavelength / minWavelength - 1.0;
    return t * t * (3.0 - 2.0 * t);
}

// One octave around an origin, for shaders. Same layout as NoiseOctave in shaders/noise.glsl.
struct LatticeOctave {
    vec3 rows[3]{vec3(0.0f), vec3(0.0f), vec3(0.0f)}; // metres from the origin to lattice units
    f32 amplitude = 0.0f;                             // includes the fractal's scale and the detail fade
    glm::ivec3 cell{0};
    vec3 offset{0.0f};
    LatticeSeed seed;
};
static_assert(sizeof(LatticeOctave) == 80);

class Fractal {
public:
    Fractal() = default;
    Fractal(const FractalDesc& desc, Seed seed);

    // Fractional Brownian motion. Mean 0 and RMS 1 for any octave count and
    // gain, so thresholds can be written in standard deviations.
    [[nodiscard]] Jet fbm(const dvec3& p, f64 minWavelength = 0.0) const;

    // Ridged multifractal with rounded crests, about 0 to 1. Detail is
    // strongest on the ridges and softer in the valleys. Octaves removed by
    // minWavelength are replaced by their mean, so coarse levels keep the
    // same average height.
    [[nodiscard]] Jet ridged(const dvec3& p, f64 minWavelength = 0.0) const;

    // Octaves of fbm() for evaluation near `origin` in a shader. Writes at most out.size() of them, clears the rest
    // to zero amplitude, and returns how many contribute.
    int octavesAt(const dvec3& origin, f64 minWavelength, std::span<LatticeOctave> out) const;

    [[nodiscard]] int octaves() const { return m_count; }

private:
    // Each octave has its own seed, rotation and offset. That stops the
    // lattices of successive octaves from lining up.
    struct Octave {
        f64 m[9];          // rotation times frequency
        dvec3 offset{0.0}; // lattice units
        LatticeSeed seed;  // from prepareSeed
        f64 wavelength;
        f64 amplitude;
    };
    static Jet sample(const Octave& o, const dvec3& p);

    std::array<Octave, kMaxOctaves> m_octaves{};
    int m_count = 0;
    f64 m_fbmScale = 0.0;
    f64 m_ridgedScale = 0.0;
};

// Moves the sample position by a smooth random displacement:
// q = p + amplitude * (a(p), b(p), c(p)), each component with RMS 1.
class DomainWarp {
public:
    DomainWarp() = default;
    DomainWarp(const FractalDesc& desc, f64 amplitude, Seed seed);

    struct Result {
        dvec3 position{0.0}; // displaced position
        Jet x, y, z;         // the same coordinates, with their gradients
        // Turns a gradient taken at the displaced position into one with
        // respect to the original position.
        [[nodiscard]] Jet pullBack(const Jet& f) const {
            return {f.value, f.gradient.x * x.gradient + f.gradient.y * y.gradient + f.gradient.z * z.gradient};
        }
    };
    [[nodiscard]] Result apply(const dvec3& p, f64 minWavelength = 0.0) const;

private:
    Fractal m_axis[3];
    f64 m_amplitude = 0.0;
};

} // namespace exo::noise
