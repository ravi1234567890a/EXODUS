#pragma once
// Which objects of the resident cells to draw, and at what level of detail. No GPU code.
#include "scatter/collected.h"

#include <vector>

namespace exo::scatter {

// What selection needs to know about one model variant.
struct Shape {
    f64 radius = 1.0;           // metres, of a sphere around the model's origin
    std::vector<f64> lodErrors; // metres, finest first
    std::vector<u32> lodParts;  // draw instances each level costs, one per material
};

// The models one kind is drawn with. A kind without shapes is not drawn.
struct KindShapes {
    f64 scale = 1.0; // applied to the models on top of each object's own scale
    std::vector<Shape> variants;
};

struct ViewSettings {
    f64 pixelError = 2.0; // largest geometric error on screen when choosing a level
    f64 minPixels = 3.0;  // objects smaller than this on screen are left out
    u32 maxParts = 20000; // draw instances per frame
};

struct Visible {
    dvec3 position{0.0}; // planet surface frame
    quat rotation{1, 0, 0, 0};
    f32 scale = 1.0f;
    u16 kind = 0, variant = 0, lod = 0;
    f32 pixels = 0.0f; // radius on screen
};

// Replaces `out` with the objects of `cells` worth drawing, largest on screen first, within maxParts. The variant of an
// object depends on its id alone.
void selectVisible(std::span<const ScatterCell* const> cells, const CollectedSet& collected,
                   std::span<const KindShapes> kinds, const dvec3& camera, f64 pixelsPerRadian,
                   const ViewSettings& settings, std::vector<Visible>& out);

} // namespace exo::scatter
