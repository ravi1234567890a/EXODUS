// Scattering in a planet's air: Rayleigh, Mie and ozone, with the look-up tables of Hillaire, "A Scalable and
// Production Ready Sky and Atmosphere Rendering Technique" (2020). Light is per unit of sun illuminance.
// Include after shared/scene.h and common.glsl.
#ifndef EXO_ATMOSPHERE_GLSL
#define EXO_ATMOSPHERE_GLSL

const ivec2 kTransmittanceSize = ivec2(256, 64);
const ivec2 kMultiScatteringSize = ivec2(32, 32);
const ivec2 kSkyLightSize = ivec2(64, 32);

struct Medium {
    vec3 rayleigh; // scattering
    float mie;     // scattering
    vec3 extinction;
};

Medium mediumAt(Atmosphere a, float radius) {
    float h = max(radius - a.bottomRadius, 0.0);
    float rayleigh = exp(-h / a.rayleighScaleHeight);
    float mie = exp(-h / a.mieScaleHeight);
    float ozone = max(1.0 - abs(h - a.ozoneHeight) / a.ozoneHalfWidth, 0.0);
    Medium m;
    m.rayleigh = a.rayleighScattering * rayleigh;
    m.mie = a.mieScattering * mie;
    m.extinction = m.rayleigh + vec3((a.mieScattering + a.mieAbsorption) * mie) + a.ozoneAbsorption * ozone;
    return m;
}

float rayleighPhase(float cosine) { return 3.0 / (16.0 * PI) * (1.0 + cosine * cosine); }

float miePhase(float g, float cosine) { // Cornette-Shanks
    float k = 3.0 / (8.0 * PI) * (1.0 - g * g) / (2.0 + g * g);
    return k * (1.0 + cosine * cosine) / pow(1.0 + g * g - 2.0 * g * cosine, 1.5);
}

// Distances along a ray to a sphere around the planet's centre; `origin` is relative to that centre. The form keeps
// single precision usable at planet scale. Returns false when the line misses.
bool raySphere(vec3 origin, vec3 direction, float radius, out vec2 t) {
    float b = dot(origin, direction);
    float closest = length(origin - b * direction);
    float h = (radius - closest) * (radius + closest);
    if (h < 0.0) return false;
    h = sqrt(h);
    t = vec2(-b - h, -b + h);
    return true;
}

// Texel centres at 0 and 1, so that the ends of a table are exact.
vec2 tableUv(vec2 x, ivec2 size) { return (clamp(x, 0.0, 1.0) * vec2(size - 1) + 0.5) / vec2(size); }
vec2 tableUnit(ivec2 texel, ivec2 size) { return vec2(texel) / vec2(size - 1); }

vec3 readTable(uint table, vec2 x, ivec2 size) {
    return textureLod(sampler2D(gTextures[table], gSamplers[SAMPLER_LINEAR_CLAMP]), tableUv(x, size), 0.0).rgb;
}

// Bruneton's mapping, which spends the table's texels near the horizon.
vec2 transmittanceParameters(Atmosphere a, float r, float mu) {
    float h = sqrt((a.topRadius - a.bottomRadius) * (a.topRadius + a.bottomRadius));
    float rho = sqrt(max((r - a.bottomRadius) * (r + a.bottomRadius), 0.0));
    float d = max(-r * mu + sqrt(max(r * r * (mu * mu - 1.0) + a.topRadius * a.topRadius, 0.0)), 0.0);
    float shortest = a.topRadius - r, longest = rho + h;
    return vec2((d - shortest) / (longest - shortest), rho / h);
}

// What is left of the sun's light at radius `r`, `mu` being the cosine between up and the sun. The planet's shadow is
// included, softened over the sun's disc.
vec3 sunTransmittance(FrameData frame, Atmosphere a, float r, float mu) {
    r = max(r, a.bottomRadius);
    float horizon = -sqrt(max(1.0 - (a.bottomRadius / r) * (a.bottomRadius / r), 0.0));
    float softness = max(frame.sunAngularRadius, 1e-4);
    float visible = smoothstep(-softness, softness, asin(clamp(mu, -1.0, 1.0)) - asin(horizon));
    if (visible <= 0.0) return vec3(0.0);
    if (r >= a.topRadius) return vec3(visible); // above the air; rays that graze it on the way are ignored
    return visible * readTable(frame.transmittanceLut, transmittanceParameters(a, r, max(mu, horizon)),
                               kTransmittanceSize);
}

vec2 sunAltitudeParameters(Atmosphere a, float r, float mu) {
    return vec2(mu * 0.5 + 0.5, (r - a.bottomRadius) / (a.topRadius - a.bottomRadius));
}

struct Scattering {
    vec3 light;         // towards the ray's origin, per unit of sun illuminance
    vec3 transmittance; // of what lies behind
};

// Marches from `tMin` to `tMax`. `spread` above 1 puts more steps near the start.
Scattering marchAtmosphere(FrameData frame, Atmosphere a, vec3 origin, vec3 direction, float tMin, float tMax,
                           int steps, float spread) {
    float cosine = dot(direction, frame.sunDirection);
    float phaseR = rayleighPhase(cosine), phaseM = miePhase(a.miePhaseG, cosine);
    Scattering s = Scattering(vec3(0.0), vec3(1.0));
    float previous = tMin;
    for (int i = 0; i < steps; ++i) {
        float next = tMin + (tMax - tMin) * pow(float(i + 1) / float(steps), spread);
        float dt = next - previous;
        vec3 p = origin + direction * (previous + 0.5 * dt);
        previous = next;
        float r = length(p);
        float mu = dot(p, frame.sunDirection) / r;
        Medium m = mediumAt(a, r);
        vec3 multiple = readTable(frame.multiScatteringLut, sunAltitudeParameters(a, r, mu), kMultiScatteringSize);
        vec3 source = sunTransmittance(frame, a, r, mu) * (m.rayleigh * phaseR + vec3(m.mie * phaseM)) +
                      multiple * (m.rayleigh + vec3(m.mie));
        vec3 through = exp(-m.extinction * dt);
        // Integrates the step exactly for constant density (Hillaire, eq. 4).
        s.light += s.transmittance * source * (1.0 - through) / max(m.extinction, vec3(1e-9));
        s.transmittance *= through;
    }
    return s;
}

// Cuts a ray to the part inside the air and above the ground sphere. False when it sees no air.
bool atmosphereSegment(Atmosphere a, vec3 origin, vec3 direction, out float tMin, out float tMax, out bool ground) {
    vec2 top, bottom;
    ground = false;
    if (!raySphere(origin, direction, a.topRadius, top) || top.y <= 0.0) return false;
    tMin = max(top.x, 0.0);
    tMax = top.y;
    // From below the ground sphere (a deep valley) the sphere is not a surface.
    if (length(origin) >= a.bottomRadius && raySphere(origin, direction, a.bottomRadius, bottom) && bottom.x > 0.0) {
        tMax = bottom.x;
        ground = true;
    }
    return tMax > tMin;
}

// Starlight and moonlight, as the uniform luminance of the night sky. Far brighter than the real thing, which at the
// game's daylight exposure would be black; eyes adjust to the night and a screen cannot make them.
const vec3 kNightSky = vec3(4500.0, 5800.0, 8500.0);

// 0 in daylight to 1 in the night, by the sine of the sun's height.
float nightShare(float sunHeight) { return 1.0 - smoothstep(-0.2, 0.08, sunHeight); }

#endif
