// The kernel for CPUs with AVX2, chosen at run time. With GCC and Clang only the code between the pragmas may use AVX2
// instructions; the file must not be compiled with -mavx2, or the linker could keep its copies of ordinary inline
// functions for the whole program, which would no longer start on an older CPU.
//
// Visual Studio compiles the whole file with /arch:AVX2 (engine/CMakeLists.txt), because without it the kernel is
// several times slower. That takes the risk above: a Windows build is only sure to run on a CPU with AVX2.
#include "noise/simplex.h"
#include "planet/earthlike_fields.h"

#include <algorithm>
#include <cmath>

// GCC on Windows (MinGW) does not align the stack for AVX (GCC bug 54412), so that build uses the portable kernel.
#if (defined(__x86_64__) || defined(_M_X64)) && !(defined(__MINGW32__) && !defined(__clang__))
#include <immintrin.h>
#if defined(_MSC_VER)
#include <intrin.h>
#endif

#define EXO_LANES_AVX2 1

#if defined(__clang__)
#pragma clang attribute push(__attribute__((target("avx2"))), apply_to = function)
#elif defined(__GNUC__)
#pragma GCC push_options
#pragma GCC target("avx2")
#endif

namespace exo::planet {
namespace {
#include "noise/lanes.inl"

#include "planet/earthlike_kernel.inl"
} // namespace

void evaluateAvx2(const EarthlikeFields& f, const dvec3 (&directions)[4], f64 minWavelength, noise::CornerCache& cache,
                  Ground4& out) {
    evaluate(f, directions, minWavelength, cache, out);
}

} // namespace exo::planet

#if defined(__clang__)
#pragma clang attribute pop
#elif defined(__GNUC__)
#pragma GCC pop_options
#endif

namespace exo::planet {

bool cpuHasAvx2() {
#if defined(_MSC_VER) && !defined(__clang__)
    static const bool has = [] {
        int info[4];
        __cpuid(info, 0);
        if (info[0] < 7) return false;
        __cpuid(info, 1);
        const bool osSavesYmm = (info[2] & (1 << 27)) != 0 && (_xgetbv(0) & 6) == 6;
        __cpuidex(info, 7, 0);
        return osSavesYmm && (info[1] & (1 << 5)) != 0;
    }();
    return has;
#else
    return __builtin_cpu_supports("avx2") != 0;
#endif
}

} // namespace exo::planet

#else

namespace exo::planet {
bool cpuHasAvx2() { return false; }
void evaluateAvx2(const EarthlikeFields& f, const dvec3 (&directions)[4], f64 minWavelength, noise::CornerCache& cache,
                  Ground4& out) {
    evaluatePortable(f, directions, minWavelength, cache, out);
}
} // namespace exo::planet

#endif
