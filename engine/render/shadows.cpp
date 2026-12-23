#include "render/shadows.h"

#include <algorithm>
#include <cmath>

namespace exo::render {

f32 shadowDistanceAt(f32 distance, f64 altitude) {
    constexpr f64 kFarthest = 400e3; // beyond this, relief is too small against the planet to matter
    const f64 wanted = std::clamp(3.0 * altitude, f64{distance}, std::max(kFarthest, f64{distance}));
    const f64 steps = std::ceil(std::log2(wanted / f64{distance}) - 1e-9);
    return distance * static_cast<f32>(std::exp2(steps));
}

void computeCascades(const Camera& camera, f32 aspect, vec3 sunDirection, f32 distance, u32 cascadeTexels,
                     std::span<shader::ShadowCascade, shader::SHADOW_CASCADES> out) {
    const dvec3 sun = glm::normalize(dvec3(sunDirection));
    const dvec3 helper = std::abs(sun.y) < 0.9 ? dvec3(0, 1, 0) : dvec3(1, 0, 0);
    const dvec3 right = glm::normalize(glm::cross(helper, sun)), up = glm::cross(sun, right);
    const dvec3 forward = camera.orientation * dvec3(0, 0, -1);

    const f64 tanY = std::tan(0.5 * f64{camera.verticalFov}), tanX = tanY * f64{aspect};
    const f64 spread = tanX * tanX + tanY * tanY; // squared distance of a view corner from the axis, at depth 1
    // Equal ratios give equal texel density on screen in every cascade.
    const f64 first = std::max(0.5, f64{camera.nearPlane});
    const f64 ratio = std::pow(std::max(f64{distance} / first, 1.0), 1.0 / shader::SHADOW_CASCADES);

    f64 start = 0.0, end = first;
    for (shader::ShadowCascade& c : out) {
        end *= ratio;
        // Smallest sphere, centred on the view axis, around the part of the view between start and end.
        const f64 middle = std::min(0.5 * (start + end) * (1.0 + spread), end);
        const f64 radius = std::sqrt(std::max((end - middle) * (end - middle) + end * end * spread,
                                              (middle - start) * (middle - start) + start * start * spread));
        const f64 texel = 2.0 * radius / cascadeTexels;
        // Offsets from the camera, snapped to a grid that is fixed in the reference frame.
        const auto snapped = [&](const dvec3& axis) {
            const f64 eye = glm::dot(camera.position, axis);
            return std::floor((eye + glm::dot(forward, axis) * middle) / texel) * texel - eye;
        };
        const f64 x = snapped(right), y = snapped(up), z = glm::dot(forward, sun) * middle;
        c.row0 = vec4(vec3(right / radius), static_cast<f32>(-x / radius));
        c.row1 = vec4(vec3(up / radius), static_cast<f32>(-y / radius));
        c.row2 = vec4(vec3(sun / (2.0 * radius)), static_cast<f32>(0.5 - z / (2.0 * radius)));
        c.planes[0] = vec4(vec3(right), static_cast<f32>(radius - x));
        c.planes[1] = vec4(vec3(-right), static_cast<f32>(radius + x));
        c.planes[2] = vec4(vec3(up), static_cast<f32>(radius - y));
        c.planes[3] = vec4(vec3(-up), static_cast<f32>(radius + y));
        c.planes[4] = vec4(vec3(sun), static_cast<f32>(radius - z));
        c.texelMetres = static_cast<f32>(texel);
        start = end;
    }
}

} // namespace exo::render
