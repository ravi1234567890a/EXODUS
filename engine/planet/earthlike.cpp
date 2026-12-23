#include "planet/earthlike.h"

#include "core/assert.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace exo::planet {
namespace {

using noise::Jet;
using noise::smoothstep;

constexpr f64 kLapseRate = 0.0065; // kelvin per metre of altitude
constexpr f64 kMaxElevation = 8500, kMinElevation = -6500;

// Identity up to `knee`, then bends smoothly towards `limit` without reaching it. Makes the planet's bounds exact.
Jet softLimit(const Jet& a, f64 knee, f64 limit) {
    const f64 room = limit - knee;
    const f64 t = (a.value - knee) / room;
    if (t <= 0.0) return a;
    const f64 s = 1.0 / (1.0 + t);
    return noise::chain(a, knee + room * t * s, s * s);
}

} // namespace

EarthlikeSurface::EarthlikeSurface(const EarthlikeRecipe& recipe) : m_recipe(recipe) {
    EXO_ASSERT(recipe.radius > 1e5);
    EXO_ASSERT(recipe.oceanFraction > 0.0 && recipe.oceanFraction < 1.0);
    const f64 r = recipe.radius;
    const Seed seed = recipe.seed;

    m_desc.seed = seed;
    m_desc.radius = r;
    m_desc.maxElevation = kMaxElevation;
    m_desc.minElevation = kMinElevation;
    m_desc.seaLevel = 0.0;
    m_desc.hasOcean = true;
    m_desc.atmosphereHeight = 60e3;

    // Planet scale: wavelengths follow the radius. Octave counts carry each field down to where the next one starts.
    m_continentWarp = {{0.8 * r, 1}, 0.055 * r, seed.child("continent warp")};
    m_continent = {{1.7 * r, 9, 2.0, 0.54}, seed.child("continents")};
    m_belt = {{1.1 * r, 4, 2.2, 0.42}, seed.child("mountain belts")};
    m_beltGate = {{1.3 * r, 1}, seed.child("mountain gate")};
    m_roughness = {{0.35 * r, 2}, seed.child("roughness")};
    m_mesaProvince = {{0.4 * r, 3}, seed.child("mesa provinces")};
    m_volcanicProvince = {{0.45 * r, 3}, seed.child("volcanic provinces")};
    m_temperature = {{0.6 * r, 3}, seed.child("temperature")};
    m_moisture = {{0.5 * r, 4}, seed.child("moisture")};

    // Landforms: real sizes in metres.
    m_range = {{30e3, 10, 2.0, 0.45}, seed.child("mountain ridges")};
    m_crest = {{52e3, 2}, seed.child("mountain crests")};
    m_hills = {{9e3, 7, 2.0, 0.46}, seed.child("hills")};
    m_mesa = {{16e3, 8, 2.1, 0.45}, seed.child("mesas")};
    m_canyon = {{70e3, 7, 2.1, 0.45}, seed.child("canyons")};
    m_volcanic = {{11e3, 8, 2.0, 0.47}, seed.child("volcanic ridges")};
    m_duneWarp = {{2200, 2}, 95, seed.child("dune warp")};
    m_duneLarge = {{950, 1}, seed.child("large dunes")};
    m_duneSmall = {{260, 1}, seed.child("small dunes")};
    m_patches = {{250, 2}, seed.child("ground patches")};
    m_bumps = {{55, 5, 2.3, 0.42}, seed.child("ground bumps")};

    // A sphere holds only a few continents, so the field's average differs a lot between seeds. Measure it and put the
    // coastline at the requested quantile, or some planets would be all ocean and others have none.
    constexpr int kSamples = 4096;
    std::vector<f64> values;
    values.reserve(kSamples);
    Random random(seed.child("coastline samples"));
    while (values.size() < kSamples) {
        dvec3 d{0.0};
        d.x = random.range(-1, 1);
        d.y = random.range(-1, 1);
        d.z = random.range(-1, 1);
        const f64 lengthSquared = glm::dot(d, d);
        if (lengthSquared > 1.0 || lengthSquared < 0.01) continue;
        values.push_back(continent(d * (r / std::sqrt(lengthSquared)), 0.0).value);
    }
    std::sort(values.begin(), values.end());
    f64 mean = 0.0, square = 0.0;
    for (const f64 v : values) mean += v / kSamples;
    for (const f64 v : values) square += (v - mean) * (v - mean) / kSamples;
    m_shore = values[static_cast<std::size_t>(recipe.oceanFraction * (kSamples - 1))];
    m_continentScale = 1.0 / std::sqrt(square);
}

Jet EarthlikeSurface::continent(const dvec3& p, f64 minWavelength) const {
    const auto warped = m_continentWarp.apply(p, minWavelength);
    return warped.pullBack(m_continent.fbm(warped.position, minWavelength));
}

// Warped sand ridges. Sampling y at half rate stretches crests north to south; deserts stay away from the poles, where
// that direction would point out of the ground.
Jet EarthlikeSurface::dunes(const dvec3& p, f64 minWavelength) const {
    constexpr f64 kStretch = 0.47;
    const auto warped = m_duneWarp.apply(p, minWavelength);
    const dvec3 q{warped.position.x, warped.position.y * kStretch, warped.position.z};
    const auto layer = [&](const noise::Fractal& f, f64 wavelength, f64 height) {
        const f64 w = noise::detailWeight(wavelength, minWavelength);
        if (w == 0.0) return Jet(0.0);
        Jet n = f.fbm(q, 0.0);
        n.gradient.y *= kStretch;
        const Jet crest = smoothstep(1.7, 0.0, noise::softAbs(warped.pullBack(n), 0.004));
        return crest * (height * w);
    };
    return layer(m_duneLarge, 950, 42) + layer(m_duneSmall, 260, 9);
}

EarthlikeSurface::Ground EarthlikeSurface::evaluate(const dvec3& direction, f64 minWavelength) const {
    const f64 cut = minWavelength;
    const dvec3 p = direction * m_recipe.radius;
    Ground g;

    // --- Continents. `inland` is 0 at the coast and grows by standard deviations.
    const Jet inland = (continent(p, cut) - m_shore) * m_continentScale;
    const Jet land = smoothstep(-0.06, 0.12, inland);
    // Abyssal plain, continental slope, shelf, coastal plain, interior: the two-level shape of a real crust.
    Jet height = -4000.0 + 3860.0 * smoothstep(-1.0, -0.12, inland) + 480.0 * smoothstep(-0.15, 0.25, inland) +
                 800.0 * smoothstep(0.2, 1.9, inland);

    // --- Mountain belts follow the zero lines of a slow field, so they are long, thin and connected.
    const Jet nearBelt = smoothstep(0.55, 0.05, noise::softAbs(m_belt.fbm(p, cut), 0.0004));
    Jet mountain(0.0);
    if (nearBelt.value > 0.0 && land.value > 0.0)
        mountain = nearBelt * smoothstep(-0.02, 0.3, inland) * smoothstep(-0.9, 0.2, m_beltGate.fbm(p, cut));

    // --- Climate at the scale that shapes land. It must not depend on small relief, or dunes would follow bumps.
    const Jet sinLatitude(direction.y, {0, 1.0 / m_recipe.radius, 0});
    const Jet polar = noise::square(sinLatitude);
    const Jet seaLevelTemperature = m_recipe.equatorTemperature +
                                    (m_recipe.poleTemperature - m_recipe.equatorTemperature) * polar +
                                    2.5 * m_temperature.fbm(p, cut);
    // Wet tropics, dry subtropics, wet middle latitudes, dry poles; drier inland.
    const Jet moisture = 0.24 + 0.46 * smoothstep(0.12, 0.004, polar) + 0.36 * smoothstep(0.27, 0.52, polar) -
                         0.25 * smoothstep(0.7, 0.95, polar) - 0.14 * smoothstep(0.3, 1.6, inland) +
                         0.16 * m_moisture.fbm(p, cut);
    g.moisture = smoothstep(-0.35, 1.25, moisture);
    const Jet broadTemperature = seaLevelTemperature - kLapseRate * (land * 500.0 + mountain * 2000.0);
    const Jet arid = land * smoothstep(0.36, 0.22, g.moisture) * smoothstep(281, 289, broadTemperature);

    // --- Volcanic provinces.
    Jet volcanic(0.0);
    if (land.value > 0.0) volcanic = land * smoothstep(1.35, 2.2, m_volcanicProvince.fbm(p, cut));

    if (mountain.value > 0.0) {
        // Uneven crest height breaks the closed loops that ridged noise forms.
        const Jet crest = 0.45 + 0.75 * smoothstep(-1.4, 1.6, m_crest.fbm(p, cut));
        const Jet ridge = crest * m_range.ridged(p, cut);
        // A broad swell along the belt carries the ridges. Ridges alone would read as a web of cells from orbit.
        const Jet swell = 0.4 * noise::square(mountain);
        height += m_recipe.mountainHeight * (swell + mountain * (0.2 * ridge + 0.75 * noise::square(ridge)));
    }
    if (volcanic.value > 0.0) height += volcanic * (150.0 + 1500.0 * noise::square(m_volcanic.ridged(p, cut)));

    // --- Hills, from near-flat plains to rugged country. The deep sea floor keeps gentle ones.
    const Jet rugged = smoothstep(-0.9, 1.6, m_roughness.fbm(p, cut));
    height += (0.25 + 0.75 * land) * (12.0 + 150.0 * rugged) * (1.0 - 0.75 * arid) * m_hills.fbm(p, cut);

    if (arid.value > 0.0) {
        const Jet province = m_mesaProvince.fbm(p, cut);
        const Jet mesas = arid * smoothstep(0.1, 0.5, province);
        const Jet flats = arid * smoothstep(-0.7, -1.1, province);
        if (mesas.value > 0.0) {
            // A narrow threshold on ragged noise gives cliff lines; two of them give a terrace.
            const Jet m = m_mesa.fbm(p, cut);
            height += mesas * (130.0 * smoothstep(0.55, 0.70, m) + 170.0 * smoothstep(0.95, 1.12, m));
            const Jet gorge = noise::softAbs(m_canyon.fbm(p, cut), 0.0001);
            height += mesas * smoothstep(0.35, 0.9, inland) *
                      (-190.0 * smoothstep(0.10, 0.07, gorge) - 230.0 * smoothstep(0.055, 0.02, gorge));
        }
        const Jet sand = arid * (1.0 - smoothstep(-0.1, 0.2, province)) * (1.0 - flats) * (1.0 - mountain);
        if (sand.value > 0.0) height += sand * dunes(p, cut);
        g.saltBasin = flats.value;
    }

    // --- Ground detail, in patches so that smooth and rough ground alternate.
    const Jet patches = 0.35 + 0.65 * smoothstep(-0.7, 1.15, m_patches.fbm(p, cut));
    const Jet amplitude = (0.45 + 0.9 * rugged + 2.2 * mountain + 1.6 * volcanic) * (1.0 - 0.6 * arid);
    height += (0.2 + 0.8 * land) * amplitude * patches * m_bumps.fbm(p, cut);

    height = softLimit(height, 0.75 * kMaxElevation, kMaxElevation);
    g.elevation = -softLimit(-height, -0.75 * kMinElevation, -kMinElevation);
    g.temperature = seaLevelTemperature - kLapseRate * std::max(0.0, g.elevation.value);
    g.mountain = mountain.value;
    g.volcanic = volcanic.value;
    return g;
}

BiomeWeights EarthlikeSurface::classifyGround(const Ground& g, const dvec3& slope) {
    BiomeInputs in;
    in.elevation = g.elevation.value;
    in.temperature = g.temperature.value;
    in.moisture = g.moisture.value;
    in.steepness = std::sqrt(glm::dot(slope, slope));
    in.mountain = g.mountain;
    in.volcanic = g.volcanic;
    in.saltBasin = g.saltBasin;
    return classify(in);
}

namespace {
dvec3 tangential(const dvec3& gradient, const dvec3& direction) {
    return gradient - direction * glm::dot(gradient, direction);
}
} // namespace

f64 EarthlikeSurface::elevation(const dvec3& direction, f64 minWavelength) const {
    return evaluate(direction, minWavelength).elevation.value;
}

SurfaceSample EarthlikeSurface::sample(const dvec3& direction, f64 minWavelength) const {
    const Ground g = evaluate(direction, minWavelength);
    SurfaceSample s;
    s.elevation = g.elevation.value;
    s.slope = tangential(g.elevation.gradient, direction);
    s.temperature = static_cast<f32>(g.temperature.value);
    s.moisture = static_cast<f32>(g.moisture.value);
    strongestFour(classifyGround(g, s.slope), s.biomes, s.weights);
    return s;
}

BiomeWeights EarthlikeSurface::biomes(const dvec3& direction, f64 minWavelength) const {
    const Ground g = evaluate(direction, minWavelength);
    return classifyGround(g, tangential(g.elevation.gradient, direction));
}

} // namespace exo::planet
