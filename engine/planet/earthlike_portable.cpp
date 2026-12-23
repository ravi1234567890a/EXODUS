#include "noise/simplex.h"
#include "planet/earthlike_fields.h"

#include <algorithm>
#include <cmath>

#define EXO_LANES_AVX2 0

namespace exo::planet {
namespace {
#include "noise/lanes.inl"

#include "planet/earthlike_kernel.inl"
} // namespace

void evaluatePortable(const EarthlikeFields& f, const dvec3 (&directions)[4], f64 minWavelength,
                      noise::CornerCache& cache, Ground4& out) {
    evaluate(f, directions, minWavelength, cache, out);
}

} // namespace exo::planet
