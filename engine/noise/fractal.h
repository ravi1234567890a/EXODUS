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

// Shape of a ridge, tuned for noise with this RMS (see the audit, 3.3), and its mean over simplex3.
inline constexpr f64 kRidgeRms = 0.437;
inline constexpr f64 kRidgeRounding = 0.006;
inline constexpr f64 kRidgeMean = 0.46394;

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

    // For the four-lane version in lanes.inl.
    // Each octave has its own seed, rotation and offset. That stops the
    // lattices of successive octaves from lining up.
    struct Octave {
        f64 m[9];          // rotation times frequency
        dvec3 offset{0.0}; // lattice units
        LatticeSeed seed;  // from prepareSeed
        f64 wavelength;
        f64 amplitude;
    };
    // Numbers this fractal's octaves from `first` in a CornerCache and returns the next free number.
    int assignSlots(int first) {
        m_firstSlot = first;
        return first + m_count;
    }
    [[nodiscard]] int firstSlot() const { return m_firstSlot; }
    [[nodiscard]] std::span<const Octave> data() const { return {m_octaves.data(), static_cast<size_t>(m_count)}; }
    [[nodiscard]] f64 fbmScale() const { return m_fbmScale; }
    [[nodiscard]] f64 ridgedScale() const { return m_ridgedScale; }

private:
    static Jet sample(const Octave& o, const dvec3& p);

    std::array<Octave, kMaxOctaves> m_octaves{};
    int m_count = 0;
    int m_firstSlot = 0;
    f64 m_fbmScale = 0.0;
    f64 m_ridgedScale = 0.0;
};

// Gradients of the last cell visited, one entry per octave. Neighbouring points share a cell in every octave much
// coarser than their spacing, and then need no hashing. It only saves work; results do not depend on it. Use one per
// thread and set of fractals.
struct CornerCache {
    static constexpr int kSlots = 128;
    struct Entry {
        f64 x, y, z;    // the cell
        i32 order = -1; // which tetrahedron of it; -1 for an empty entry
        dvec3 gradient[4];
    };
    std::array<Entry, kSlots> entries;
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

    int assignSlots(int first) {
        for (Fractal& f : m_axis) first = f.assignSlots(first);
        return first;
    }
    [[nodiscard]] const Fractal& axis(int i) const { return m_axis[i]; }
    [[nodiscard]] f64 amplitude() const { return m_amplitude; }

private:
    Fractal m_axis[3];
    f64 m_amplitude = 0.0;
};

} // namespace exo::noise
