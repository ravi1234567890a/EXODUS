#pragma once
// Addresses and data of terrain patches on a cube-sphere. Shared by Planet Generation (fills them), Terrain LOD
// (chooses them), Streaming (schedules them) and Rendering (draws them).
#include "core/random.h"
#include "core/types.h"

#include <atomic>
#include <memory>
#include <vector>

namespace exo {

// A square on one cube face. Level 0 is a whole face; each level halves the side.
//
//   face   normal   s grows along   t grows along
//   0 / 1  +X / -X  -Z / +Z         +Y
//   2 / 3  +Y / -Y  +X              -Z / +Z
//   4 / 5  +Z / -Z  +X / -X         +Y
// Seen from outside, s points right and t points up on every face, so all faces share one triangle winding.
struct PatchId {
    u8 face = 0;
    u8 level = 0;
    u32 x = 0, y = 0; // 0 .. 2^level - 1

    static constexpr u8 kMaxLevel = 24; // about 0.6 m per patch on an Earth-sized planet
    [[nodiscard]] PatchId parent() const { return {face, static_cast<u8>(level - 1), x / 2, y / 2}; }
    [[nodiscard]] PatchId child(u32 quadrant) const { // bit 0: +s half, bit 1: +t half
        return {face, static_cast<u8>(level + 1), x * 2 + (quadrant & 1), y * 2 + (quadrant >> 1)};
    }
    [[nodiscard]] u64 key() const { // unique across faces and levels
        return (u64{face} << 61) | (u64{level} << 56) | (u64{y} << 28) | x;
    }
    [[nodiscard]] static PatchId fromKey(u64 k) {
        return {static_cast<u8>(k >> 61), static_cast<u8>((k >> 56) & 31), static_cast<u32>(k & 0xFFFFFFF),
                static_cast<u32>((k >> 28) & 0xFFFFFFF)};
    }
    friend bool operator==(const PatchId&, const PatchId&) = default;
};

struct PatchIdHash {
    size_t operator()(const PatchId& id) const { return static_cast<size_t>(mix64(id.key())); }
};

// Position on a face, both in [0, 1].
struct FacePoint {
    u8 face = 0;
    f64 s = 0.0, t = 0.0;
};

// Unit direction from the planet centre. Uses only + - * / sqrt, and points on an edge shared by two faces give
// bit-identical results from either face, so patches meet without cracks.
[[nodiscard]] dvec3 faceToDirection(const FacePoint& p);
[[nodiscard]] FacePoint directionToFace(const dvec3& direction);

// Point (i, j) of an n x n-cell grid laid over a patch. Neighbouring patches of any level agree on shared points.
[[nodiscard]] dvec3 patchDirection(const PatchId& id, u32 i, u32 j, u32 n);

struct TerrainVertex {
    vec3 position;    // metres, relative to TerrainPatch::origin
    vec3 normal;      // planet surface frame
    vec3 morphOffset; // metres: position + morphOffset lies on the parent patch's surface
    vec3 morphNormal; // the parent surface's normal there; shaders blend towards both with distance
    f32 elevation;    // metres
    u8 biomes[4];     // the four strongest biomes ...
    u8 weights[4];    // ... and their weights, adding up to 255
};

// Every patch has the same triangle list, published once by engine/terrain.
struct TerrainPatch {
    PatchId id;
    u32 version = 0; // of the request that produced it
    dvec3 origin{0}; // planet surface frame; vertices are floats around this
    std::vector<TerrainVertex> vertices;
    f64 boundingRadius = 0.0;                      // metres, around origin
    f64 geometricError = 0.0;                      // metres: bound on the distance to the true surface at this level
    f32 minElevation = 0.0f, maxElevation = 0.0f; // metres, over this patch's vertices
};

// Lets a job notice that its result is no longer wanted. Copies share one flag.
class CancelToken {
public:
    void cancel() const { m_flag->store(true, std::memory_order_relaxed); }
    [[nodiscard]] bool cancelled() const { return m_flag->load(std::memory_order_relaxed); }

private:
    std::shared_ptr<std::atomic<bool>> m_flag = std::make_shared<std::atomic<bool>>(false);
};

// Implemented by Planet Generation and Terrain LOD, called by Streaming on worker threads. Must be thread-safe, and
// must depend only on its arguments. Returns null when cancelled.
class TerrainPatchBuilder {
public:
    virtual ~TerrainPatchBuilder() = default;
    [[nodiscard]] virtual std::unique_ptr<TerrainPatch> build(const PatchId& id, u32 version,
                                                              const CancelToken& cancel) const = 0;
};

} // namespace exo
