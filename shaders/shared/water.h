// The ocean's waves, shared by C++ and GLSL. Scalar layout, like scene.h. engine/terrain/water.h fills them.
#ifndef EXO_SHARED_WATER_H
#define EXO_SHARED_WATER_H
#include "shared/scene.h"

#ifdef __cplusplus
namespace exo::shader {
#endif

const uint WATER_WAVES = 12u;
// Every wave repeats this often along each planet axis, so positions can be reduced by it in double precision before
// they become floats. The terrain's texture coordinates use the same length.
const float WATER_PERIOD = 4096.0f;
const float WATER_STEEPNESS = 0.8f; // sideways movement as a share of the height: sharpens the crests

struct WaterWave {
    vec3 cycles;     // whole numbers: waves per WATER_PERIOD metres along the planet's x, y and z
    float amplitude; // metres
    float time;      // how far the wave has travelled, in cycles, 0..1; changes every frame
};

struct WaterWaves {
    WaterWave wave[WATER_WAVES];
};

#ifndef __cplusplus
layout(buffer_reference, scalar) readonly buffer WaterWavesBuffer { WaterWaves w; };
#endif

#ifdef __cplusplus
} // namespace exo::shader
#endif
#endif
