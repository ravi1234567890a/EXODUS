#include "assets/model.h"

#include "core/file.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>

namespace exo {
namespace {

constexpr u32 kVersion = 1;

static_assert(std::endian::native == std::endian::little, ".emodel files are little endian");
static_assert(sizeof(ModelVertex) == 32 && sizeof(ModelSubmesh) == 12 && sizeof(vec3) == 12);

// Reads in order. After the first read past the end, `ok` stays false and nothing more is copied.
struct Reader {
    std::span<const u8> file;
    size_t at = 0;
    bool ok = true;

    bool read(void* to, size_t bytes) {
        ok = ok && bytes <= file.size() - at;
        if (ok && bytes > 0) {
            std::memcpy(to, file.data() + at, bytes);
            at += bytes;
        }
        return ok;
    }
    template <typename T> T get() {
        T value{};
        read(&value, sizeof(T));
        return value;
    }
    // A count of items that each take at least `itemBytes`, so a damaged file cannot ask for huge allocations.
    u32 count(size_t itemBytes) {
        const u32 n = get<u32>();
        ok = ok && n <= (file.size() - at) / itemBytes;
        return ok ? n : 0;
    }
    template <typename T> void array(std::vector<T>& to, u32 n) {
        ok = ok && n <= (file.size() - at) / sizeof(T);
        if (!ok) return;
        to.resize(n);
        read(to.data(), n * sizeof(T));
    }
    std::string string() {
        std::string text(count(1), '\0');
        read(text.data(), text.size());
        return text;
    }
};

bool finite(vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

Status readLod(Reader& in, ModelLod& lod, size_t materials) {
    lod.error = in.get<f32>();
    const u32 vertexCount = in.get<u32>(), indexCount = in.get<u32>(), submeshCount = in.get<u32>();
    in.array(lod.submeshes, submeshCount);
    in.array(lod.vertices, vertexCount);
    in.array(lod.indices, indexCount);
    if (!in.ok) return Error{"truncated file"};
    if (!std::isfinite(lod.error) || lod.error < 0.0f) return Error{"bad level error"};
    if (lod.vertices.empty() || lod.indices.empty() || lod.indices.size() % 3 != 0) return Error{"bad mesh size"};
    for (const u32 i : lod.indices)
        if (i >= vertexCount) return Error{"index out of range"};
    // Submeshes follow each other and cover every index.
    u64 next = 0;
    for (const ModelSubmesh& s : lod.submeshes) {
        if (s.material >= materials) return Error{"material out of range"};
        if (s.firstIndex != next || s.indexCount == 0 || s.indexCount % 3 != 0) return Error{"bad submesh range"};
        next += s.indexCount;
    }
    if (next != indexCount) return Error{"submeshes do not cover the mesh"};
    return Ok{};
}

} // namespace

Result<Model> parseModel(std::span<const u8> file) {
    Reader in{file};
    char magic[4] = {};
    if (!in.read(magic, 4) || std::memcmp(magic, "EXOM", 4) != 0) return Error{"not an .emodel file"};
    if (const u32 version = in.get<u32>(); version != kVersion)
        return Error{std::format("unsupported .emodel version {}", version)};
    const u32 variantCount = in.count(32); // name length, bounds, level count
    const u32 materialCount = in.count(4);

    Model model;
    for (u32 i = 0; i < materialCount && in.ok; ++i) model.materials.push_back(in.string());
    for (u32 v = 0; v < variantCount && in.ok; ++v) {
        ModelVariant& variant = model.variants.emplace_back();
        variant.name = in.string();
        variant.boundsMin = in.get<vec3>();
        variant.boundsMax = in.get<vec3>();
        const u32 lodCount = in.count(16);
        if (!in.ok) break;
        if (!finite(variant.boundsMin) || !finite(variant.boundsMax)) return Error{"bad bounds"};
        if (lodCount == 0) return Error{"a variant has no mesh"};
        for (u32 l = 0; l < lodCount; ++l)
            if (const Status s = readLod(in, variant.lods.emplace_back(), model.materials.size()); !s)
                return Error{std::format("{} level {}: {}", variant.name, l, s.error())};
    }
    if (!in.ok) return Error{"truncated file"};
    if (model.variants.empty()) return Error{"no variants"};
    if (in.at != file.size()) return Error{"unexpected data after the model"};
    return model;
}

Result<Model> loadModel(const std::string& path) {
    auto bytes = readFile(path);
    if (!bytes) return Error{bytes.error()};
    auto model = parseModel(*bytes);
    if (!model) return Error{path + ": " + model.error()};
    return model;
}

u32 selectLod(const ModelVariant& variant, f32 maxError) {
    u32 chosen = 0;
    for (u32 i = 1; i < variant.lods.size(); ++i)
        if (variant.lods[i].error <= maxError) chosen = i;
    return chosen;
}

} // namespace exo
