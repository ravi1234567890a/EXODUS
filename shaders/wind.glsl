// Sways leaves and blades in the wind. Include after shared/scene.h. Only cut-out materials lit from both sides move,
// which is what plants are drawn with, and only on a planet, where there is an up.
#ifndef EXO_WIND_GLSL
#define EXO_WIND_GLSL

// Metres to move the vertex at `local` (mesh space), which is at `position` (camera-relative).
vec3 windSway(FrameData frame, Material m, Instance i, vec3 local, vec3 position) {
    if (m.twoSided == 0u || m.alphaCutoff <= 0.0 || frame.planetRadius <= 0.0 || frame.debugView != 0u) return vec3(0.0);
    float height = max(local.y, 0.0) * i.maxScale;
    if (height <= 0.0) return vec3(0.0);
    vec3 up = normalize(position - frame.planetCenter);
    vec3 along = normalize(cross(up, vec3(0.31, 0.17, 0.93)));
    // The phase comes from how the object is turned, which stays the same as the camera moves. Gusts pass over all.
    float phase = 9.0 * (i.row0.x + i.row2.z) + 1.3 * local.x + 1.7 * local.z;
    float gust = 0.6 + 0.4 * sin(frame.time * 0.37 + phase * 0.21);
    float sway = gust * (0.7 * sin(frame.time * 1.9 + phase) + 0.3 * sin(frame.time * 4.3 + 2.1 * phase));
    return along * sway * min(0.09 * height, 0.12);
}

#endif
