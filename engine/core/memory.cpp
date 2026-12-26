#include "core/memory.h"

#include "core/assert.h"

#include <algorithm>
#include <atomic>
#include <cstdio>

#ifdef _WIN32
#include <windows.h>
// windows.h must come first.
#include <psapi.h>
#else
#include <unistd.h>
#endif

namespace exo {
namespace {
constexpr size_t kTags = static_cast<size_t>(MemTag::Count);
std::array<std::atomic<i64>, kTags> g_current{};
std::array<std::atomic<i64>, kTags> g_peak{};
} // namespace

std::string_view memTagName(MemTag tag) {
    constexpr std::string_view names[] = {"General", "Jobs",       "ECS",         "Assets",  "Terrain",
                                          "Render",  "GPU buffers", "GPU textures", "Physics", "Audio"};
    static_assert(std::size(names) == kTags);
    return names[static_cast<size_t>(tag)];
}

namespace memory {

void add(MemTag tag, i64 bytes) {
    const auto i = static_cast<size_t>(tag);
    const i64 now = g_current[i].fetch_add(bytes, std::memory_order_relaxed) + bytes;
    i64 peak = g_peak[i].load(std::memory_order_relaxed);
    while (now > peak && !g_peak[i].compare_exchange_weak(peak, now, std::memory_order_relaxed)) {
    }
}
i64 current(MemTag tag) { return g_current[static_cast<size_t>(tag)].load(std::memory_order_relaxed); }
i64 peak(MemTag tag) { return g_peak[static_cast<size_t>(tag)].load(std::memory_order_relaxed); }

u64 processResidentBytes() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc{};
    return K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)) ? pmc.WorkingSetSize : 0;
#else
    unsigned long total = 0, resident = 0;
    if (std::FILE* f = std::fopen("/proc/self/statm", "r")) {
        if (std::fscanf(f, "%lu %lu", &total, &resident) != 2) resident = 0;
        std::fclose(f);
    }
    return static_cast<u64>(resident) * static_cast<u64>(sysconf(_SC_PAGESIZE));
#endif
}

} // namespace memory

LinearArena::LinearArena(size_t capacity, MemTag tag)
    : m_data(new std::byte[capacity]), m_capacity(capacity), m_tag(tag) {
    memory::add(tag, static_cast<i64>(capacity));
}
LinearArena::~LinearArena() { memory::add(m_tag, -static_cast<i64>(m_capacity)); }

void* LinearArena::allocate(size_t bytes, size_t align) {
    const auto base = reinterpret_cast<uintptr_t>(m_data.get());
    const size_t offset = ((base + m_used + align - 1) & ~(align - 1)) - base;
    EXO_ASSERT(offset + bytes <= m_capacity, "arena full: {} + {} > {}", offset, bytes, m_capacity);
    m_used = offset + bytes;
    m_highWater = std::max(m_highWater, m_used);
    return m_data.get() + offset;
}

} // namespace exo
