#pragma once
// EXO_ASSERT is checked in every build type: a wrong frame is harder to debug than a clean stop.
#include "core/log.h"

namespace exo {
[[noreturn]] void fail(const char* expression, const char* file, int line, const std::string& message);
void installCrashHandler(const std::string& dumpDirectory); // logs, and writes a minidump on Windows
} // namespace exo

#define EXO_ASSERT(cond, ...)                                                                                          \
    do {                                                                                                               \
        if (!(cond)) [[unlikely]]                                                                                      \
            ::exo::fail(#cond, __FILE__, __LINE__, std::format("" __VA_ARGS__));                                      \
    } while (0)
