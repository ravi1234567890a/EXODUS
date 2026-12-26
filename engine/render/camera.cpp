#include "render/camera.h"

#include <cmath>

namespace exo::render {

mat4 infiniteReversedProjection(f32 verticalFov, f32 aspect, f32 nearPlane) {
    const f32 f = 1.0f / std::tan(verticalFov * 0.5f);
    mat4 m(0.0f);
    m[0][0] = f / aspect;
    m[1][1] = f;
    m[2][3] = -1.0f;
    m[3][2] = nearPlane;
    return m;
}

mat4 cameraRelativeView(const dquat& orientation) { return glm::mat4_cast(quat(glm::conjugate(orientation))); }

void frustumPlanes(const mat4& vp, vec4 out[5]) {
    const mat4 t = glm::transpose(vp); // rows
    out[0] = t[3] + t[0];
    out[1] = t[3] - t[0];
    out[2] = t[3] + t[1];
    out[3] = t[3] - t[1];
    out[4] = t[3] - t[2]; // reversed Z: the near plane is where z == w
    for (int i = 0; i < 5; ++i) out[i] /= glm::length(vec3(out[i]));
}

} // namespace exo::render
