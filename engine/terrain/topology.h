#pragma once
// How patches touch each other on the cube-sphere, and how far they are from a point.
#include "world/patch.h"

#include <array>
#include <optional>

namespace exo::terrain {

// Sides in patch coordinates, then corners. Edge e and corner c index arrays of 4; `kNeighbours` lists all 8.
enum class Edge : u8 { MinS, MaxS, MinT, MaxT };
enum class Corner : u8 { MinSMinT, MaxSMinT, MinSMaxT, MaxSMaxT };

struct Step {
    i32 s, t; // -1, 0 or +1 patches
};
inline constexpr std::array<Step, 4> kEdgeSteps{{{-1, 0}, {1, 0}, {0, -1}, {0, 1}}};
inline constexpr std::array<Step, 4> kCornerSteps{{{-1, -1}, {1, -1}, {-1, 1}, {1, 1}}};

// The patch of the same level one step away, across cube edges if need be. Empty only for a diagonal step at a
// corner of the cube, where three patches meet instead of four.
[[nodiscard]] std::optional<PatchId> neighbour(const PatchId& id, Step step);
[[nodiscard]] inline PatchId neighbour(const PatchId& id, Edge edge) {
    return *neighbour(id, kEdgeSteps[static_cast<size_t>(edge)]);
}

// Largest distance between two points of any patch of a level, on the unit sphere.
[[nodiscard]] f64 maxPatchDiameter(u32 level);

// The outline of a patch on the unit sphere, kept so that repeated distance queries are cheap.
class PatchOutline {
public:
    PatchOutline() = default;
    explicit PatchOutline(const PatchId& id);
    // Straight-line distance from a unit direction to the nearest point of the patch; 0 inside it.
    [[nodiscard]] f64 distance(const dvec3& direction) const;

private:
    std::array<dvec3, 4> m_corners{}; // counter-clockwise from outside
    std::array<dvec3, 4> m_inward{};  // unit normal of the plane through corners k and k + 1
};

} // namespace exo::terrain
