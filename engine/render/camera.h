#pragma once
#include "core/types.h"
#include "world/frames.h"

namespace exo::render {

struct Camera {
    FrameId frame;
    dvec3 position{0.0};
    dquat orientation{1.0, 0.0, 0.0, 0.0}; // camera -> frame; looks down -Z
    f32 verticalFov = 1.0f;                // radians
    f32 nearPlane = 0.1f;                  // metres; there is no far plane
};

// Reversed-Z projection with the far plane at infinity: depth is nearPlane / distance. With a float depth buffer the
// relative precision is nearly the same at 1 m and at 10,000 km, so one depth range covers cockpit and planets.
[[nodiscard]] mat4 infiniteReversedProjection(f32 verticalFov, f32 aspect, f32 nearPlane);

// World axes, camera at the origin.
[[nodiscard]] mat4 cameraRelativeView(const dquat& orientation);

// Inward-facing planes (left, right, bottom, top, near) of a view-projection matrix built from the two above.
void frustumPlanes(const mat4& viewProjection, vec4 out[5]);

} // namespace exo::render
