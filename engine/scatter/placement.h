#pragma once
// Places the objects of one cell. The result depends only on the planet, the rules and the arguments, never on the
// camera, the graphics settings (beyond the density given) or the order in which cells are built.
#include "scatter/rules.h"
#include "world/patch.h"
#include "world/planet.h"

#include <memory>
#include <vector>

namespace exo::scatter {

struct Instance {
    u64 id = 0;                // the same object has the same id on every visit
    vec3 position{0.0f};       // metres from ScatterCell::origin, planet surface frame
    quat rotation{1, 0, 0, 0}; // takes the model's +Y up to the planet surface frame
    f32 scale = 1.0f;
    u16 kind = 0; // index into Rules::kinds
};

struct ScatterCell {
    PatchId id;
    dvec3 origin{0.0};               // planet surface frame
    std::vector<Instance> instances; // grouped by kind, in the order of Rules::kinds
};

class Placer {
public:
    // `surface` must outlive the placer.
    Placer(const PlanetSurface& surface, Rules rules);

    [[nodiscard]] const Rules& rules() const { return m_rules; }
    [[nodiscard]] const PlanetDesc& planet() const { return m_surface.desc(); }

    // Objects of this range and role. `density` in 0..1 keeps that share of cosmetic objects; a lower density gives a
    // subset of a higher one. Gameplay objects ignore it. Null when cancelled.
    [[nodiscard]] std::unique_ptr<ScatterCell> build(const PatchId& cell, Range range, bool gameplay, f32 density,
                                                     const CancelToken& cancel) const;
    // Ground height without fine detail, metres.
    [[nodiscard]] f64 surfaceElevation(const dvec3& direction) const { return m_surface.elevation(direction, 1.0); }
    // Upper bound of the number of objects build() returns.
    [[nodiscard]] size_t mostInstances(const PatchId& cell, Range range, bool gameplay) const;

private:
    struct CellShape;
    [[nodiscard]] CellShape shape(const PatchId& cell) const;
    [[nodiscard]] static u32 candidates(const CellShape& shape, const Kind& kind, Seed seed);
    [[nodiscard]] Seed cellSeed(const Kind& kind, const PatchId& cell) const;

    const PlanetSurface& m_surface;
    Rules m_rules;
};

} // namespace exo::scatter
