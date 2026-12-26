#pragma once
// What the animals look like. No free source offers creatures, so their shapes are made here and animated by moving
// rigid parts: legs swing with the distance walked, the neck drops to graze. Surfaces are plain colours until there
// are sourced hide textures.
//
// Model space: metres for an adult of shoulder height 1, +Y up, the animal faces -Z, origin on the ground.
#include "ecosystem/ecosystem.h"

#include <vector>

namespace exo::ecosystem {

struct Mesh {
    std::vector<vec3> positions, normals;
    std::vector<vec2> uvs;
    std::vector<u32> indices; // triangles, counter-clockwise seen from outside
};

struct BodyPart {
    Mesh mesh; // around the part's joint
    vec3 color{0.2f};  // linear
    vec3 glow{0.0f};   // cd/m^2, for eyes
};

struct BodyModel {
    std::vector<BodyPart> parts;
};

[[nodiscard]] BodyModel makeBody(BodyPlan plan);
[[nodiscard]] Mesh makeFootprint(); // one metre across, lying on the ground, toes towards -Z

struct PartPose {
    vec3 position{0.0f}; // of the joint, model space
    quat rotation{1, 0, 0, 0};
};
// One pose for each part of makeBody(plan). `time` is in seconds, for breathing and tail movement.
void pose(BodyPlan plan, const Animal& animal, f64 time, std::vector<PartPose>& out);

// The turn from model space to the planet surface frame for an animal standing at `position`.
[[nodiscard]] dquat stance(const dvec3& position, const dvec3& heading);

} // namespace exo::ecosystem
