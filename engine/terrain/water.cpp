#include "terrain/water.h"

#include "core/assert.h"

#include <algorithm>
#include <cmath>
#include <span>

namespace exo::terrain {
namespace {

constexpr f64 kTau = 6.283185307179586;
const f64 kPeriod = shader::WATER_PERIOD;
constexpr f64 kSkirtDepth = 0.02;  // of the vertex spacing, as for land
constexpr f64 kDryMargin = 0.5;    // of the vertex spacing: ground this high above the water cannot hide an inlet
constexpr f64 kNoWater = -1e8;     // below this, elevationsAndWater means there is none
constexpr f64 kInlandDepth = 0.35; // metres: how deep inland water is to the waves
constexpr f64 kInlandRise = 1.0;   // metres above sea level by which water counts as inland

struct Wave {
    f64 x, y, z;   // cycles per period
    f64 amplitude; // metres
    f64 offset;    // cycles
};

// Wavelengths from 160 m down to 4.5 m, in directions spread around the six axes of an icosahedron. A wave that runs
// straight up out of the ground fades away, so wherever one axis is vertical, the other five still carry waves.
constexpr std::array<Wave, shader::WATER_WAVES> kWaves{{
    {-2, 14, 21, 0.70, 0.604},
    {23, 27, -7, 0.50, 0.837},
    {38, -5, 35, 0.38, 0.470},
    {9, 39, -60, 0.28, 0.151},
    {62, -78, 1, 0.20, 0.741},
    {-110, -22, 86, 0.14, 0.591},
    {-14, -135, -140, 0.10, 0.473},
    {-144, -231, 25, 0.075, 0.921},
    {-316, 38, -194, 0.055, 0.936},
    {70, -346, 371, 0.040, 0.217},
    {-271, 626, 34, 0.030, 0.301},
    {752, -36, -511, 0.022, 0.585},
}};

f64 wavelengthOf(const Wave& w) { return kPeriod / std::sqrt(w.x * w.x + w.y * w.y + w.z * w.z); }

template <typename T> T ramp(T from, T to, T x) {
    const T t = std::clamp((x - from) / (to - from), T(0), T(1));
    return t * t * (T(3) - T(2) * t);
}

// waterWaves in shaders/water_waves.glsl, in float to check the shader and in double for the query.
template <typename T> struct Shape {
    glm::vec<3, T> offset, normal;
};
template <typename T>
Shape<T> shape(const shader::WaterWaves& set, const glm::vec<3, T>& wrapped, const glm::vec<3, T>& up, T depth,
               T spacing) {
    using V = glm::vec<3, T>;
    const V e1 = glm::normalize(glm::cross(std::abs(up.y) < T(0.9) ? V(0, 1, 0) : V(1, 0, 0), up));
    const V e2 = glm::cross(up, e1);
    V offset(0), t1 = e1, t2 = e2;
    for (const shader::WaterWave& w : set.wave) {
        const V cycles(w.cycles);
        const T count = glm::length(cycles);
        const T wavelength = T(kPeriod) / count;
        const V along = cycles / count;
        const V t = along - up * glm::dot(along, up);
        const T amplitude = T(w.amplitude);
        T fade = ramp(T(0), T(4) * amplitude + T(0.25), depth);
        if (spacing > T(0)) fade *= ramp(T(2), T(4), wavelength / spacing);
        const T turn = glm::dot(cycles, wrapped) / T(kPeriod) - T(w.time);
        const T angle = T(kTau) * (turn - std::floor(turn));
        const T s = std::sin(angle), c = std::cos(angle);
        const T height = amplitude * glm::dot(t, t) * fade;
        const V side = t * (T(shader::WATER_STEEPNESS) * amplitude * fade);
        const V wavenumber = t * (T(kTau) / wavelength);
        offset += up * (height * s) + side * c;
        const V change = up * (height * c) - side * s;
        t1 += change * glm::dot(wavenumber, e1);
        t2 += change * glm::dot(wavenumber, e2);
    }
    return {offset, glm::normalize(glm::cross(t1, t2))};
}

dvec3 wrap(const dvec3& p) { return p - kPeriod * glm::floor(p / kPeriod); }

} // namespace

shader::WaterWaves waterWaves(f64 seconds, f64 gravity) {
    shader::WaterWaves out{};
    for (size_t i = 0; i < kWaves.size(); ++i) {
        const Wave& w = kWaves[i];
        const f64 frequency = std::sqrt(gravity / (kTau * wavelengthOf(w))); // deep water: w^2 = g k
        const f64 turns = frequency * seconds + w.offset;
        out.wave[i].cycles = vec3(static_cast<f32>(w.x), static_cast<f32>(w.y), static_cast<f32>(w.z));
        out.wave[i].amplitude = static_cast<f32>(w.amplitude);
        out.wave[i].time = static_cast<f32>(turns - std::floor(turns));
    }
    return out;
}

f64 waveReach() {
    f64 sum = 0;
    for (const Wave& w : kWaves) sum += w.amplitude;
    return sum;
}

f64 waveDepth(const PlanetDesc& planet, f64 level, f64 depth) {
    const f64 inland = planet.hasOcean ? ramp(0.0, kInlandRise, level - planet.seaLevel) : 1.0;
    return depth + (std::min(depth, kInlandDepth) - depth) * inland;
}

std::optional<WaterPoint> waterAt(const PlanetSurface& surface, const dvec3& direction, f64 seconds) {
    const PlanetDesc& planet = surface.desc();
    f64 ground = 0, level = 0;
    surface.elevationsAndWater({&direction, 1}, 0.0, {&ground, 1}, {&level, 1});
    const f64 depth = level - ground;
    if (level < kNoWater || depth <= 0) return std::nullopt;

    const shader::WaterWaves waves = waterWaves(seconds, planet.surfaceGravity);
    const f64 flat = planet.radius + level, felt = waveDepth(planet, level, depth);
    // Waves move water sideways, so find the point of the flat water that ends up above `direction`. The steepness sum
    // is well below 1, so each step closes most of the remaining gap.
    dvec3 from = direction;
    Shape<f64> s{};
    dvec3 point{};
    for (int k = 0; k < 12; ++k) {
        s = shape<f64>(waves, wrap(from * flat), from, felt, 0.0);
        point = from * flat + s.offset;
        const dvec3 miss = direction - glm::normalize(point);
        if (glm::dot(miss, miss) * flat * flat < 1e-8) break; // 0.1 mm
        from = glm::normalize(from + miss);
    }
    return WaterPoint{glm::length(point) - planet.radius, depth, s.normal};
}

WaterMesher::WaterMesher(const PlanetSurface& surface, const MeshSettings& settings)
    : m_surface(surface), m_settings(settings) {
    EXO_ASSERT(settings.cells >= 4 && settings.cells % 2 == 0);
}

std::unique_ptr<WaterPatch> WaterMesher::build(const PatchId& id, u32 version, const CancelToken& cancel) const {
    const PlanetDesc& planet = m_surface.desc();
    const u32 n = m_settings.cells, side = n + 1;
    const f64 wavelength = levelWavelength(planet, n, id.level);

    auto patch = std::make_unique<WaterPatch>();
    patch->id = id;
    patch->version = version;
    patch->spacing = vertexSpacing(planet, n, id.level);

    std::vector<dvec3> directions(gridVertexCount(n));
    std::vector<f64> ground(directions.size()), level(directions.size()), depth(directions.size());
    f64 lowest = 1e30, highest = -1e30, shallowest = 1e30, deepest = -1e30;
    bool water = false;
    for (u32 j = 0; j < side; ++j) {
        if (cancel.cancelled()) return nullptr;
        const size_t first = size_t{j} * side;
        const std::span row = std::span(directions).subspan(first, side);
        for (u32 i = 0; i < side; ++i) row[i] = patchDirection(id, i, j, n);
        m_surface.elevationsAndWater(row, wavelength, std::span(ground).subspan(first, side),
                                     std::span(level).subspan(first, side));
        for (size_t at = first; at < first + side; ++at) {
            water = water || level[at] >= kNoWater;
            // Where there is no water at all, keep a flat level below the ground.
            if (level[at] < kNoWater) level[at] = std::min(planet.seaLevel, ground[at] - 1.0);
            depth[at] = level[at] - ground[at];
            const f64 seen = std::max(level[at], ground[at]);
            lowest = std::min(lowest, seen);
            highest = std::max(highest, seen);
            shallowest = std::min(shallowest, depth[at]);
            deepest = std::max(deepest, depth[at]);
        }
    }
    patch->minSurface = static_cast<f32>(lowest);
    patch->maxSurface = static_cast<f32>(highest);
    patch->minDepth = static_cast<f32>(shallowest);
    patch->maxDepth = static_cast<f32>(deepest);
    const size_t centre = size_t{n / 2} * side + n / 2;
    patch->origin = directions[centre] * (planet.radius + level[centre]);
    if (!water || deepest < -kDryMargin * patch->spacing) return patch; // dry all over

    // What the parent has at its vertices: every second point of every second row.
    std::vector<f64> parentLevel = level, parentDepth = depth;
    std::vector<dvec3> coarse(side);
    std::vector<f64> coarseGround(side), coarseLevel(side);
    for (u32 j = 0; id.level > 0 && j < side; j += 2) {
        if (cancel.cancelled()) return nullptr;
        const u32 count = n / 2 + 1;
        for (u32 k = 0; k < count; ++k) coarse[k] = directions[j * side + 2 * k];
        m_surface.elevationsAndWater(std::span(coarse).first(count), 2.0 * wavelength,
                                     std::span(coarseGround).first(count), std::span(coarseLevel).first(count));
        for (u32 k = 0; k < count; ++k) {
            const size_t at = j * side + 2 * k;
            parentLevel[at] =
                coarseLevel[k] < kNoWater ? std::min(planet.seaLevel, coarseGround[k] - 1.0) : coarseLevel[k];
            parentDepth[at] = parentLevel[at] - coarseGround[k];
        }
    }

    patch->vertices.resize(patchVertexCount(n));
    for (u32 j = 0; j < side; ++j)
        for (u32 i = 0; i < side; ++i) {
            const u32 at = j * side + i;
            const dvec3 position = directions[at] * (planet.radius + level[at]);
            WaterVertex& v = patch->vertices[at];
            v.position = vec3(position - patch->origin);
            v.level = static_cast<f32>(level[at]);
            v.depth = static_cast<f32>(depth[at]);
            v.waveDepth = static_cast<f32>(waveDepth(planet, level[at], depth[at]));
            v.morphOffset = v.parentStep = vec3(0);
            v.parentWaveDepths[0] = v.parentWaveDepths[1] = v.waveDepth;
            if (id.level == 0) continue;
            const ParentEnds e = parentEnds(i, j);
            const u32 a = e.j0 * side + e.i0, b = e.j1 * side + e.i1;
            const dvec3 pa = directions[a] * (planet.radius + parentLevel[a]);
            const dvec3 pb = directions[b] * (planet.radius + parentLevel[b]);
            v.morphOffset = vec3(0.5 * (pa + pb) - position);
            v.parentStep = vec3(0.5 * (pb - pa));
            v.parentWaveDepths[0] = static_cast<f32>(waveDepth(planet, parentLevel[a], parentDepth[a]));
            v.parentWaveDepths[1] = static_cast<f32>(waveDepth(planet, parentLevel[b], parentDepth[b]));
        }

    const f64 skirt = kSkirtDepth * patch->spacing;
    for (u32 k = gridVertexCount(n); k < patchVertexCount(n); ++k) {
        const uvec2 p = gridPoint(k, n);
        WaterVertex& v = patch->vertices[k];
        v = patch->vertices[p.y * side + p.x];
        v.position -= vec3(directions[p.y * side + p.x] * skirt);
    }
    for (const WaterVertex& v : patch->vertices)
        patch->boundingRadius = std::max(
            {patch->boundingRadius, f64{glm::length(v.position)}, f64{glm::length(v.position + v.morphOffset)}});
    patch->boundingRadius += waveReach() * (1.0 + shader::WATER_STEEPNESS);
    return patch;
}

PlanetDesc waterPlanet(const PlanetDesc& planet) {
    PlanetDesc sea = planet;
    sea.minElevation = planet.seaLevel - waveReach();
    sea.maxElevation = std::max(planet.maxElevation, planet.seaLevel) + waveReach();
    return sea;
}

std::vector<f64> waterLevelErrors(const PlanetDesc& planet, u32 cells, u32 maxLevel) {
    std::vector<f64> errors(maxLevel + 1);
    for (u32 level = 0; level <= maxLevel; ++level) {
        const f64 spacing = vertexSpacing(planet, cells, level);
        f64 error = spacing * spacing / (8.0 * planet.radius);
        for (const Wave& w : kWaves) error += w.amplitude * (1.0 - ramp(2.0, 4.0, wavelengthOf(w) / spacing));
        errors[level] = error;
    }
    return errors;
}

u32 waterMaxLevel(const PlanetDesc& planet, u32 cells) {
    const f64 shortest = wavelengthOf(kWaves.back()); // the table runs from long to short
    u32 level = 0;
    while (level < PatchId::kMaxLevel && vertexSpacing(planet, cells, level) > shortest / 4.0) ++level;
    return level;
}

WaterSurfacePoint waterWaveShape(const shader::WaterWaves& waves, const vec3& wrapped, const vec3& up, f32 depth,
                                 f32 spacing) {
    const Shape<f32> s = shape<f32>(waves, wrapped, up, depth, spacing);
    return {s.offset, s.normal};
}

WaterSurfacePoint waterVertexShape(const shader::WaterWaves& waves, const vec3& wrappedOrigin, const vec3& origin,
                                   const WaterVertex& v, f32 spacing, f32 morph) {
    const auto at = [&](const vec3& position, f32 depth, f32 gap) {
        return waterWaveShape(waves, wrappedOrigin + position, glm::normalize(origin + position), depth, gap);
    };
    WaterSurfacePoint p = at(v.position, v.waveDepth, spacing);
    if (morph > 0.0f) {
        const vec3 middle = v.position + v.morphOffset;
        const WaterSurfacePoint a = at(middle - v.parentStep, v.parentWaveDepths[0], 2.0f * spacing);
        const WaterSurfacePoint b = at(middle + v.parentStep, v.parentWaveDepths[1], 2.0f * spacing);
        p.offset = glm::mix(p.offset, 0.5f * (a.offset + b.offset), morph);
        p.normal = glm::normalize(glm::mix(p.normal, glm::normalize(a.normal + b.normal), morph));
    }
    p.offset += v.position + morph * v.morphOffset;
    return p;
}

vec3 waterWrap(const dvec3& position) { return vec3(wrap(position)); }

} // namespace exo::terrain
