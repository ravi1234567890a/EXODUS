#include "scatter/placement.h"

#include "core/assert.h"
#include "noise/simplex.h"

#include <algorithm>
#include <cmath>

// Only + - * / sqrt here: placement must be identical on every compiler and CPU (core/random.h).

namespace exo::scatter {
namespace {

constexpr u32 kBatch = 256;

// Area of the sphere per unit of face area at (s, t), in square metres.
f64 areaElement(u8 face, f64 s, f64 t, f64 radius) {
    constexpr f64 h = 1e-6;
    const dvec3 ds = faceToDirection({face, s + h, t}) - faceToDirection({face, s - h, t});
    const dvec3 dt = faceToDirection({face, s, t + h}) - faceToDirection({face, s, t - h});
    return glm::length(glm::cross(ds, dt)) * (radius / (2 * h)) * (radius / (2 * h));
}

bool suits(const Kind& kind, const SurfaceSample& s, f64 seaLevel, f64 chance) {
    const f64 height = s.elevation - seaLevel;
    const f64 slope2 = glm::dot(s.slope, s.slope);
    // Sea, lake or river. Only a kind that reaches below sea level may also stand under water.
    if (s.waterElevation > s.elevation && kind.minHeight >= 0) return false;
    if (height < kind.minHeight || height > kind.maxHeight || slope2 > kind.maxSlope * kind.maxSlope) return false;
    if (s.moisture < kind.minMoisture || s.moisture > kind.maxMoisture) return false;
    f64 share = 0.0;
    for (int i = 0; i < 4; ++i)
        if (s.biomes[i] < planet::kBiomeCount) share += f64{s.weights[i]} * kind.biomes[s.biomes[i]];
    return chance < share;
}

// Shortest turn from +Y to `up`, after a turn about +Y given as a random unit vector.
quat orientation(const dvec3& up, f64 yawCos, f64 yawSin) {
    dquat tilt(1.0 + up.y, up.z, 0.0, -up.x); // (w, x, y, z)
    const f64 length = std::sqrt(tilt.w * tilt.w + tilt.x * tilt.x + tilt.z * tilt.z);
    tilt = length > 1e-9 ? dquat(tilt.w / length, tilt.x / length, 0.0, tilt.z / length) : dquat(0, 1, 0, 0);
    const dquat q = tilt * dquat(yawCos, 0.0, yawSin, 0.0);
    return {static_cast<f32>(q.w), static_cast<f32>(q.x), static_cast<f32>(q.y), static_cast<f32>(q.z)};
}

} // namespace

struct Placer::CellShape {
    f64 s = 0, t = 0, side = 0; // on the face
    f64 densest = 0;            // largest area element in the cell
};

Placer::Placer(const PlanetSurface& surface, Rules rules) : m_surface(surface), m_rules(std::move(rules)) {
    EXO_ASSERT(!m_rules.kinds.empty());
}

Placer::CellShape Placer::shape(const PatchId& cell) const {
    CellShape shape;
    shape.side = 1.0 / static_cast<f64>(u32{1} << cell.level);
    shape.s = cell.x * shape.side;
    shape.t = cell.y * shape.side;
    // The area element is smooth and largest at a face's centre, so these points bound it closely.
    for (int i = 0; i <= 2; ++i)
        for (int j = 0; j <= 2; ++j)
            shape.densest = std::max(shape.densest, areaElement(cell.face, shape.s + shape.side * i / 2,
                                                                shape.t + shape.side * j / 2, planet().radius));
    return shape;
}

Seed Placer::cellSeed(const Kind& kind, const PatchId& cell) const {
    return planet().seed.child("scatter").child(kind.name.c_str()).child("cell", cell.key());
}

u32 Placer::candidates(const CellShape& shape, const Kind& kind, Seed seed) {
    const f64 expected = kind.density * 1e-6 * shape.densest * shape.side * shape.side;
    // The fraction becomes one more object in that share of cells.
    const f64 whole = std::floor(expected);
    return static_cast<u32>(whole) + (Random(seed.child("count")).next01() < expected - whole ? 1u : 0u);
}

size_t Placer::mostInstances(const PatchId& cell, Range range, bool gameplay) const {
    const CellShape cellShape = shape(cell);
    size_t total = 0;
    for (const Kind& kind : m_rules.kinds)
        if (kind.range == range && kind.gameplay == gameplay)
            total += candidates(cellShape, kind, cellSeed(kind, cell));
    return total;
}

std::unique_ptr<ScatterCell> Placer::build(const PatchId& cell, Range range, bool gameplay, f32 density,
                                           const CancelToken& cancel) const {
    const PlanetDesc& desc = planet();
    const CellShape cellShape = shape(cell);
    auto out = std::make_unique<ScatterCell>();
    out->id = cell;
    const dvec3 centre =
        faceToDirection({cell.face, cellShape.s + cellShape.side / 2, cellShape.t + cellShape.side / 2});
    out->origin = centre * (desc.radius + m_surface.elevation(centre, 0));
    out->instances.reserve(mostInstances(cell, range, gameplay));

    struct Candidate {
        u64 id;
        f64 chance, scale, yawCos, yawSin;
    };
    std::vector<Candidate> batch;
    std::vector<dvec3> directions;
    std::vector<SurfaceSample> samples;

    for (size_t k = 0; k < m_rules.kinds.size(); ++k) {
        const Kind& kind = m_rules.kinds[k];
        if (kind.range != range || kind.gameplay != gameplay) continue;
        const Seed seed = cellSeed(kind, cell);
        const Seed clumpSeed = desc.seed.child("scatter clumps").child(kind.name.c_str());
        const u32 count = candidates(cellShape, kind, seed);

        const auto flush = [&] {
            samples.resize(directions.size());
            m_surface.sampleBatch(directions, 0.0, samples);
            for (size_t i = 0; i < batch.size(); ++i) {
                const Candidate& c = batch[i];
                const SurfaceSample& s = samples[i];
                if (!suits(kind, s, desc.seaLevel, c.chance)) continue;
                const dvec3& d = directions[i];
                const dvec3 up = glm::normalize(d * (1.0 - kind.align) + surfaceNormal(desc, d, s) * kind.align);
                const dvec3 position = d * (desc.radius + s.elevation - kind.sink * c.scale);
                out->instances.push_back({c.id, vec3(position - out->origin), orientation(up, c.yawCos, c.yawSin),
                                          static_cast<f32>(c.scale), static_cast<u16>(k)});
            }
            batch.clear();
            directions.clear();
        };

        for (u32 i = 0; i < count; ++i) {
            if (i % kBatch == 0 && cancel.cancelled()) return nullptr;
            // Each candidate has its own stream, so rejecting one never moves another.
            const Seed own = seed.child("object", i);
            Random random(own);
            const f64 s = cellShape.s + cellShape.side * random.next01();
            const f64 t = cellShape.t + cellShape.side * random.next01();
            // Thinned by the area element, so that density is per square metre and not per face coordinate.
            const f64 evenness = random.next01() * cellShape.densest;
            const f64 quality = random.next01();
            const f64 chance = random.next01();
            // Squared, so that small specimens are the common ones.
            const f64 size = random.next01();
            const f64 scale = kind.minScale + (kind.maxScale - kind.minScale) * size * size;
            f64 x = 0, y = 0, r2 = 0;
            do {
                x = random.range(-1, 1);
                y = random.range(-1, 1);
                r2 = x * x + y * y;
            } while (r2 > 1.0 || r2 < 1e-6);
            if (!gameplay && quality >= density) continue;
            if (evenness >= areaElement(cell.face, s, t, desc.radius)) continue;
            const dvec3 direction = faceToDirection({cell.face, s, t});
            f64 patchiness = 1.0;
            if (kind.clumpSize > 0) {
                const f64 n = noise::simplex3(direction * (desc.radius / kind.clumpSize), clumpSeed).value;
                patchiness = 1.0 - kind.clump * std::clamp(0.5 - 1.5 * n, 0.0, 1.0);
            }
            if (chance >= patchiness) continue;
            const f64 r = std::sqrt(r2);
            // chance is uniform below patchiness here; rescaled, it serves the biome test as well.
            batch.push_back({own.child("id").value, chance / patchiness, scale, x / r, y / r});
            directions.push_back(direction);
            if (batch.size() == kBatch) flush();
        }
        flush();
    }
    // Most candidates are rejected, so give back the rest of the upper bound.
    out->instances.shrink_to_fit();
    return out;
}

} // namespace exo::scatter
