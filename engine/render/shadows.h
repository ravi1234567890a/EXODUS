#pragma once
// Cascaded shadow maps for the sun: four orthographic views, each covering a longer part of the camera's view.
#include "render/camera.h"
#include "shared/scene.h"

#include <span>

namespace exo::render {

struct ShadowSettings {
    bool enabled = true;
    u32 atlasSize = 4096;   // texels; each cascade gets a quarter
    f32 distance = 4000.0f; // metres from the camera; grows with height above a planet
};

// Shadow distance for a camera `altitude` metres above a planet's lowest ground. Doubles in steps, because a cascade
// that changed size every frame would make shadow edges crawl.
[[nodiscard]] f32 shadowDistanceAt(f32 distance, f64 altitude);

// Every cascade is a sphere around its part of the view, so its size does not change when the camera turns, and its
// centre moves in whole texels, so edges stay still when the camera moves.
void computeCascades(const Camera& camera, f32 aspect, vec3 sunDirection, f32 distance, u32 cascadeTexels,
                     std::span<shader::ShadowCascade, shader::SHADOW_CASCADES> out);

} // namespace exo::render
