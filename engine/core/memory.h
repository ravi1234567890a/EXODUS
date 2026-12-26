#pragma once
// Memory budgets by subsystem, and a per-frame linear allocator.
#include "core/types.h"

#include <array>
#include <memory>
#include <span>
#include <string_view>
#include <type_traits>

namespace exo {

enum class MemTag : u8 { General, Jobs, Ecs, Assets, Terrain, Render, GpuBuffers, GpuTextures, Physics, Audio, Count };
std::string_view memTagName(MemTag tag);

namespace memory {
void add(MemTag tag, i64 bytes); // negative to release
[[nodiscard]] i64 current(MemTag tag);
[[nodiscard]] i64 peak(MemTag tag);
[[nodiscard]] u64 processResidentBytes();
} // namespace memory

// Bump allocator reset once per frame. Holds trivially destructible data only.
class LinearArena : NonCopyable {
public:
    LinearArena(size_t capacity, MemTag tag);
    ~LinearArena();

    void* allocate(size_t bytes, size_t align);
    template <typename T> std::span<T> allocateArray(size_t count) {
        static_assert(std::is_trivially_destructible_v<T>);
        T* p = static_cast<T*>(allocate(count * sizeof(T), alignof(T)));
        std::uninitialized_value_construct_n(p, count);
        return {p, count};
    }
    void reset() { m_used = 0; }
    [[nodiscard]] size_t used() const { return m_used; }
    [[nodiscard]] size_t highWater() const { return m_highWater; }

private:
    std::unique_ptr<std::byte[]> m_data;
    size_t m_capacity, m_used = 0, m_highWater = 0;
    MemTag m_tag;
};

} // namespace exo
