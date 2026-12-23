#include "scatter/visible.h"

#include "core/random.h"

#include <algorithm>

namespace exo::scatter {

void selectVisible(std::span<const ScatterCell* const> cells, const CollectedSet& collected,
                   std::span<const KindShapes> kinds, const dvec3& camera, f64 pixelsPerRadian,
                   const ViewSettings& settings, std::vector<Visible>& out) {
    out.clear();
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
            out.push_back({position, object.rotation, static_cast<f32>(scale), object.kind, variant, lod,
                           static_cast<f32>(pixels)});
        });

    std::sort(out.begin(), out.end(), [](const Visible& a, const Visible& b) { return a.pixels > b.pixels; });
    u32 parts = 0;
    size_t kept = 0;
    for (; kept < out.size(); ++kept) {
        const Visible& v = out[kept];
        parts += kinds[v.kind].variants[v.variant].lodParts[v.lod];
        if (parts > settings.maxParts) break;
    }
    out.resize(kept);
}

} // namespace exo::scatter
