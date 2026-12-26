#include "scatter/visible.h"

#include "core/random.h"

#include <algorithm>
#include <bit>
#include <functional>

namespace exo::scatter {

void selectVisible(std::span<const ScatterCell* const> cells, const CollectedSet& collected,
                   std::span<const KindShapes> kinds, const dvec3& camera, f64 pixelsPerRadian,
                   const ViewSettings& settings, std::vector<Visible>& out) {
    // Reused from frame to frame.
    static thread_local std::vector<Visible> found;
    static thread_local std::vector<u64> order;
    found.clear();
    order.clear();
    for (const ScatterCell* cell : cells)
        collected.forEachPresent(*cell, [&](const Instance& object) {
            if (object.kind >= kinds.size() || kinds[object.kind].variants.empty()) return;
            const KindShapes& kind = kinds[object.kind];
            const u16 variant = static_cast<u16>(mix64(object.id) % kind.variants.size());
            const Shape& shape = kind.variants[variant];
            const dvec3 position = cell->origin + dvec3(object.position);
            const f64 scale = kind.scale * object.scale;
            const f64 distance = std::max(glm::distance(position, camera), 1.0);
            const f64 pixels = shape.radius * scale * pixelsPerRadian / distance;
            if (pixels < settings.minPixels) return;
            const f64 allowed = settings.pixelError * distance / (pixelsPerRadian * scale);
            u16 lod = 0;
            while (lod + 1u < shape.lodErrors.size() && shape.lodErrors[lod + 1u] <= allowed) ++lod;
            const bool near = distance < settings.nearMetres;
            // Near ones first, then by size on screen. A positive float's bits sort as the float does.
            const u32 rank = std::bit_cast<u32>(static_cast<f32>(pixels)) | (near ? 0x8000'0000u : 0u);
            order.push_back(u64{rank} << 32 | static_cast<u32>(found.size()));
            found.push_back({position, object.rotation, static_cast<f32>(scale), object.kind, variant, lod,
                             static_cast<f32>(pixels), near});
        });

    // Every object takes at least one part, so no more than maxParts can be kept: only those need sorting.
    const size_t most = std::min<size_t>(order.size(), settings.maxParts);
    const auto end = order.begin() + static_cast<std::ptrdiff_t>(most);
    if (most < order.size()) std::nth_element(order.begin(), end, order.end(), std::greater<>());
    std::sort(order.begin(), end, std::greater<>());
    out.clear();
    out.reserve(most);
    for (auto it = order.begin(); it != end; ++it) out.push_back(found[static_cast<u32>(*it)]);
    const auto shape = [&](const Visible& v) -> const Shape& { return kinds[v.kind].variants[v.variant]; };
    // First everything at its coarsest, to see how many fit at all.
    u32 parts = 0;
    u64 triangles = 0;
    size_t kept = 0;
    for (; kept < out.size(); ++kept) {
        const Visible& v = out[kept];
        parts += shape(v).lodParts[v.lod];
        triangles += shape(v).lodTriangles.back();
        if (parts > settings.maxParts || triangles > settings.maxTriangles) break;
    }
    if (kept < out.size()) triangles -= shape(out[kept]).lodTriangles.back();
    out.resize(kept);
    // Then what is left buys finer levels, the most important first.
    for (Visible& v : out) {
        const Shape& s = shape(v);
        const u64 more = s.lodTriangles[v.lod] - s.lodTriangles.back();
        if (triangles + more <= settings.maxTriangles)
            triangles += more;
        else
            v.lod = static_cast<u16>(s.lodTriangles.size() - 1);
    }
}

} // namespace exo::scatter
