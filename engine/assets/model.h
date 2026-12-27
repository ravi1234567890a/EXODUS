#pragma once
// Reads the *.emodel files that tools/assets/build_models.py writes (format: tools/assets/emodel.py).
//
// A model holds one or more variants (four different ferns, six rocks). Each variant has its own origin in the
// middle of its footprint, in metres with +Y up, and levels of detail from the source mesh down to a few hundred
// triangles.
#include "core/result.h"
#include "core/types.h"

#include <span>
#include <string>
#include <vector>

namespace exo {

// The same 32 bytes as shader::Vertex, so the renderer can copy vertices into a MeshData as they are.
struct ModelVertex {
    vec3 position;
    u32 normal;  // octahedral, 2x snorm16
    vec2 uv;
    u32 tangent; // octahedral, 2x snorm16; the lowest bit is the bitangent sign
    u32 color;   // rgba8
};

struct ModelSubmesh {
    u32 material = 0; // index into Model::materials
    u32 firstIndex = 0, indexCount = 0;
};

struct ModelLod {
    f32 error = 0.0f; // metres: how far this level may be from the source surface; 0 for the source itself
    std::vector<ModelVertex> vertices;
    std::vector<u32> indices; // triangle list
    std::vector<ModelSubmesh> submeshes;
};

struct ModelVariant {
    std::string name;
    vec3 boundsMin{0.0f}, boundsMax{0.0f}; // over all levels
    std::vector<ModelLod> lods;            // finest first, never empty
};

struct Model {
    std::vector<std::string> materials; // file stems in assets/materials
    std::vector<ModelVariant> variants;
};

// The whole file, already in memory. Every count and index is checked.
Result<Model> parseModel(std::span<const u8> file);

// Safe to call from any thread, so it can be the loader of an AssetCache<Model>.
Result<Model> loadModel(const std::string& path);

// The coarsest level whose error is at most maxError metres. Level 0 when none is.
[[nodiscard]] u32 selectLod(const ModelVariant& variant, f32 maxError);

} // namespace exo
