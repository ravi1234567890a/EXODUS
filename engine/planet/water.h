#pragma once
// Rivers, lakes and the valleys they cut. Internal to engine/planet.
//
// Where water goes depends on the whole planet, so it is worked out once, from heights on a coarse grid of about
// 100,000 points some 18 km apart. Everything finer follows from the few river stretches near the sample point.
#include "noise/jet.h"
#include "core/random.h"

#include <array>
#include <functional>
#include <span>
#include <vector>

namespace exo::planet {

class WaterNetwork {
public:
    static constexpr int kGrid = 128; // drainage points along one edge of a cube face
    static constexpr int kNodes = 6 * kGrid * kGrid;
    static constexpr f64 kSampleWavelength = 6000; // detail the drainage heights are taken at

    // The points whose height and moisture build() needs.
    [[nodiscard]] static std::vector<dvec3> nodeDirections(Seed seed);
    // `heightAt` answers like `heights`, anywhere; it is used to find where each river meets the sea.
    void build(f64 radius, Seed seed, std::span<const dvec3> directions, std::span<const f64> heights,
               std::span<const f64> moisture, const std::function<f64(const dvec3&)>& heightAt);

    struct Ground {
        f64 elevation = 0.0;
        dvec3 slope{0.0};
        f64 water = 0.0;    // surface of the water here, or below the ground; sea level away from fresh water
        f64 moisture = 0.0; // 0..1, raised along valley floors
        f64 bed = 0.0;      // 0..1, under fresh water
    };
    // The meander displacement at the point: its value and gradient along each axis. It bends rivers and shores.
    struct Shift {
        noise::Jet x, y, z;
    };
    static constexpr f64 kMeanderSize = 650; // metres, RMS of each component
    // Cuts valleys and channels into `ground` and fills in its water.
    void apply(const dvec3& direction, const Shift& shift, f64 minWavelength, Ground& ground) const;

    // For tests and statistics.
    struct Reach {
        dvec3 a{0.0}, b{0.0};           // metres, flattened onto the plane across `up`; a is upstream
        dvec3 up{0.0};                  // unit
        f64 levelA = 0.0, levelB = 0.0; // water surface, metres
        f64 widthA = 0.0, widthB = 0.0; // half widths, metres; 0 for a dry valley
        f64 depth = 0.0;                // below the water surface, metres
        dvec3 centre{0.0};
        f64 boundSquared = 0.0; // nothing is changed farther than this from `centre`
        bool lake = false;
    };
    [[nodiscard]] std::span<const Reach> reaches() const { return m_reaches; }

private:
    static constexpr int kLookup = 96; // lookup cells along one edge of a cube face
    void index();

    f64 m_radius = 0.0;
    std::vector<Reach> m_reaches;
    std::vector<u32> m_cellStart; // reaches of lookup cell c are m_cellReach[m_cellStart[c] .. m_cellStart[c + 1])
    std::vector<u32> m_cellReach;
};

} // namespace exo::planet
