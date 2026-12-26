#include "planet/earthlike.h"

#include "core/assert.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace exo::planet {
namespace {
constexpr f64 kLapseRate = 0.0065; // kelvin per metre of altitude, as in the kernel
}

EarthlikeSurface::EarthlikeSurface(const EarthlikeRecipe& recipe) {
    EXO_ASSERT(recipe.radius > 1e5);
    EXO_ASSERT(recipe.oceanFraction > 0.0 && recipe.oceanFraction < 1.0);
    const f64 r = recipe.radius;
    const Seed seed = recipe.seed;
    EarthlikeFields& f = m_fields;
    f.radius = r;
    f.mountainHeight = recipe.mountainHeight;
    f.equatorTemperature = recipe.equatorTemperature;
    f.poleTemperature = recipe.poleTemperature;
    selectKernel(Kernel::Best);

    m_desc.seed = seed;
    m_desc.radius = r;
    m_desc.maxElevation = kEarthlikeMaxElevation;
    m_desc.minElevation = kEarthlikeMinElevation;
    m_desc.seaLevel = 0.0;
    m_desc.hasOcean = true;
    m_desc.atmosphereHeight = 60e3;

    // Planet scale: wavelengths follow the radius. Octave counts carry each field down to where the next one starts.
    f.continentWarp = {{0.8 * r, 1}, 0.055 * r, seed.child("continent warp")};
    f.continent = {{1.7 * r, 9, 2.0, 0.54}, seed.child("continents")};
    f.belt = {{1.1 * r, 4, 2.2, 0.42}, seed.child("mountain belts")};
    f.beltGate = {{1.3 * r, 1}, seed.child("mountain gate")};
    f.roughness = {{0.35 * r, 2}, seed.child("roughness")};
    f.mesaProvince = {{0.4 * r, 3}, seed.child("mesa provinces")};
    f.volcanicProvince = {{0.45 * r, 3}, seed.child("volcanic provinces")};
    f.temperature = {{0.6 * r, 3}, seed.child("temperature")};
    f.moisture = {{0.5 * r, 4}, seed.child("moisture")};
    f.meander = {{9e3, 3, 2.3, 0.45}, WaterNetwork::kMeanderSize, seed.child("meanders")};

    // Landforms: real sizes in metres.
    f.range = {{30e3, 10, 2.0, 0.45}, seed.child("mountain ridges")};
    f.crest = {{52e3, 2}, seed.child("mountain crests")};
    f.gully = {{2600, 6, 2.2, 0.5}, seed.child("mountain gullies")};
    f.hills = {{9e3, 7, 2.0, 0.46}, seed.child("hills")};
    f.mesa = {{16e3, 8, 2.1, 0.45}, seed.child("mesas")};
    f.canyon = {{70e3, 7, 2.1, 0.45}, seed.child("canyons")};
    f.volcanic = {{11e3, 8, 2.0, 0.47}, seed.child("volcanic ridges")};
    f.duneWarp = {{2200, 2}, 95, seed.child("dune warp")};
    f.duneLarge = {{950, 1}, seed.child("large dunes")};
    f.duneSmall = {{260, 1}, seed.child("small dunes")};
    f.patches = {{250, 2}, seed.child("ground patches")};
    f.bumps = {{55, 5, 2.3, 0.42}, seed.child("ground bumps")};

    int slots = f.continentWarp.assignSlots(0);
    slots = f.duneWarp.assignSlots(slots);
    slots = f.meander.assignSlots(slots);
    for (noise::Fractal* field : {&f.continent, &f.belt, &f.beltGate, &f.range, &f.crest, &f.gully, &f.roughness, &f.hills,
                                  &f.mesaProvince, &f.mesa, &f.canyon, &f.duneLarge, &f.duneSmall, &f.volcanicProvince,
                                  &f.volcanic, &f.patches, &f.bumps, &f.temperature, &f.moisture})
        slots = field->assignSlots(slots);
    EXO_ASSERT(slots <= noise::CornerCache::kSlots);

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
        const auto warped = f.continentWarp.apply(d * (r / std::sqrt(lengthSquared)));
        values.push_back(f.continent.fbm(warped.position).value);
    }
    std::sort(values.begin(), values.end());
    f64 mean = 0.0, square = 0.0;
    for (const f64 v : values) mean += v / kSamples;
    for (const f64 v : values) square += (v - mean) * (v - mean) / kSamples;
    f.shore = values[static_cast<std::size_t>(recipe.oceanFraction * (kSamples - 1))];
    f.continentScale = 1.0 / std::sqrt(square);
    buildWater(seed);
}

void EarthlikeSurface::buildWater(Seed seed) {
    const std::vector<dvec3> nodes = WaterNetwork::nodeDirections(seed);
    std::vector<f64> heights(nodes.size()), moisture(nodes.size());
    noise::CornerCache cache;
    for (size_t i = 0; i < nodes.size(); i += 4) {
        static_assert(WaterNetwork::kNodes % 4 == 0);
        Ground4 g;
        m_evaluate(m_fields, {nodes[i], nodes[i + 1], nodes[i + 2], nodes[i + 3]}, WaterNetwork::kSampleWavelength,
                   cache, g);
        for (size_t n = 0; n < 4; ++n) {
            heights[i + n] = g.elevation[n];
            moisture[i + n] = g.moisture[n];
        }
    }
    const auto heightAt = [&](const dvec3& d) {
        Ground4 g;
        m_evaluate(m_fields, {d, d, d, d}, WaterNetwork::kSampleWavelength, cache, g);
        return g.elevation[0];
    };
    m_water.build(m_fields.radius, seed, nodes, heights, moisture, heightAt);
}

void EarthlikeSurface::addWater(const dvec3 (&directions)[4], int count, f64 minWavelength, Ground4& g) const {
    for (int n = 0; n < count; ++n) {
        WaterNetwork::Ground ground;
        ground.elevation = g.elevation[n];
        ground.slope = {g.slopeX[n], g.slopeY[n], g.slopeZ[n]};
        ground.water = m_desc.seaLevel;
        ground.moisture = g.moisture[n];
        if (minWavelength < kNoWaterWavelength) {
            const auto axis = [&g, n](int i) {
                return noise::Jet(g.shift[i][n],
                                  {g.shiftSlope[i][0][n], g.shiftSlope[i][1][n], g.shiftSlope[i][2][n]});
            };
            m_water.apply(directions[n], {axis(0), axis(1), axis(2)}, minWavelength, ground);
        }
        // Air cools with height, so ground moved down is warmer.
        g.temperature[n] +=
            kLapseRate * (std::max(g.elevation[n], 0.0) - std::max(ground.elevation, 0.0));
        g.elevation[n] = ground.elevation;
        g.slopeX[n] = ground.slope.x;
        g.slopeY[n] = ground.slope.y;
        g.slopeZ[n] = ground.slope.z;
        g.moisture[n] = ground.moisture;
        g.water[n] = ground.water;
        g.bed[n] = ground.bed;
    }
}

void EarthlikeSurface::selectKernel(Kernel kernel) {
    EXO_ASSERT(kernel != Kernel::Avx2 || cpuHasAvx2());
    const bool avx2 = kernel == Kernel::Avx2 || (kernel == Kernel::Best && cpuHasAvx2());
    m_evaluate = avx2 ? evaluateAvx2 : evaluatePortable;
}

Ground4 EarthlikeSurface::evaluateOne(const dvec3& direction, f64 minWavelength) const {
    noise::CornerCache cache;
    Ground4 g;
    const dvec3 four[4] = {direction, direction, direction, direction};
    m_evaluate(m_fields, four, minWavelength, cache, g);
    addWater(four, 1, minWavelength, g);
    return g;
}

BiomeWeights EarthlikeSurface::classifyLane(const Ground4& g, int n, f64 minWavelength) {
    BiomeInputs in;
    in.elevation = g.elevation[n];
    in.temperature = g.temperature[n];
    in.moisture = g.moisture[n];
    in.steepness = std::sqrt((g.slopeX[n] * g.slopeX[n] + g.slopeY[n] * g.slopeY[n]) + g.slopeZ[n] * g.slopeZ[n]);
    in.mountain = g.mountain[n];
    in.volcanic = g.volcanic[n];
    in.saltBasin = g.saltBasin[n];
    in.freshBed = g.bed[n];
    in.footprint = 0.5 * minWavelength; // the vertex spacing this cutoff is meant for
    return classify(in);
}

SurfaceSample EarthlikeSurface::toSample(const Ground4& g, int n, f64 minWavelength) {
    SurfaceSample s;
    s.elevation = g.elevation[n];
    s.slope = {g.slopeX[n], g.slopeY[n], g.slopeZ[n]};
    s.temperature = static_cast<f32>(g.temperature[n]);
    s.moisture = static_cast<f32>(g.moisture[n]);
    s.waterElevation = g.water[n];
    strongestFour(classifyLane(g, n, minWavelength), s.biomes, s.weights);
    return s;
}

f64 EarthlikeSurface::elevation(const dvec3& direction, f64 minWavelength) const {
    return evaluateOne(direction, minWavelength).elevation[0];
}

SurfaceSample EarthlikeSurface::sample(const dvec3& direction, f64 minWavelength) const {
    return toSample(evaluateOne(direction, minWavelength), 0, minWavelength);
}

BiomeWeights EarthlikeSurface::biomes(const dvec3& direction, f64 minWavelength) const {
    return classifyLane(evaluateOne(direction, minWavelength), 0, minWavelength);
}

// Calls store(index, ground, lane) for every direction.
template <typename Store>
void EarthlikeSurface::evaluateAll(std::span<const dvec3> directions, f64 minWavelength, const Store& store) const {
    noise::CornerCache cache;
    for (size_t i = 0; i < directions.size(); i += 4) {
        const size_t count = std::min<size_t>(4, directions.size() - i);
        const auto at = [&](size_t n) { return directions[i + std::min(n, count - 1)]; };
        const dvec3 four[4] = {at(0), at(1), at(2), at(3)};
        Ground4 g;
        m_evaluate(m_fields, four, minWavelength, cache, g);
        addWater(four, static_cast<int>(count), minWavelength, g);
        for (size_t n = 0; n < count; ++n) store(i + n, g, static_cast<int>(n));
    }
}

void EarthlikeSurface::elevations(std::span<const dvec3> directions, f64 minWavelength, std::span<f64> out) const {
    EXO_ASSERT(out.size() >= directions.size());
    evaluateAll(directions, minWavelength, [&](size_t i, const Ground4& g, int n) { out[i] = g.elevation[n]; });
}

void EarthlikeSurface::elevationsAndWater(std::span<const dvec3> directions, f64 minWavelength, std::span<f64> ground,
                                          std::span<f64> water) const {
    EXO_ASSERT(ground.size() >= directions.size() && water.size() >= directions.size());
    evaluateAll(directions, minWavelength, [&](size_t i, const Ground4& g, int n) {
        ground[i] = g.elevation[n];
        water[i] = g.water[n];
    });
}

void EarthlikeSurface::sampleBatch(std::span<const dvec3> directions, f64 minWavelength,
                                   std::span<SurfaceSample> out) const {
    EXO_ASSERT(out.size() >= directions.size());
    evaluateAll(directions, minWavelength,
                [&](size_t i, const Ground4& g, int n) { out[i] = toSample(g, n, minWavelength); });
}

} // namespace exo::planet
