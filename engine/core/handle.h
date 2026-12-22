#pragma once
// Generational handles: a stale handle is detected instead of aliasing a new object.
#include "core/types.h"

#include <utility>
#include <vector>

namespace exo {

template <typename Tag> struct Handle {
    u32 index = 0;
    u32 generation = 0; // 0 is never issued, so a default handle is always invalid

    [[nodiscard]] bool valid() const { return generation != 0; }
    explicit operator bool() const { return valid(); }
    friend bool operator==(Handle, Handle) = default;
};

template <typename T, typename Tag> class HandlePool {
public:
    using H = Handle<Tag>;

    H insert(T value) {
        u32 index;
        if (!m_free.empty()) {
            index = m_free.back();
            m_free.pop_back();
        } else {
            index = static_cast<u32>(m_slots.size());
            m_slots.emplace_back();
        }
        Slot& s = m_slots[index];
        s.value = std::move(value);
        s.live = true;
        ++m_count;
        return {index, s.generation};
    }

    [[nodiscard]] T* get(H h) {
        if (h.index >= m_slots.size()) return nullptr;
        Slot& s = m_slots[h.index];
        return s.live && s.generation == h.generation ? &s.value : nullptr;
    }
    [[nodiscard]] const T* get(H h) const { return const_cast<HandlePool*>(this)->get(h); }

    // Removes the object and returns it; `found` reports whether the handle was live.
    T remove(H h, bool* found = nullptr) {
        T* p = get(h);
        if (found) *found = p != nullptr;
        if (!p) return T{};
        T out = std::move(*p);
        Slot& s = m_slots[h.index];
        s.value = T{};
        s.live = false;
        if (++s.generation == 0) s.generation = 1;
        m_free.push_back(h.index);
        --m_count;
        return out;
    }

    template <typename F> void forEach(F&& f) {
        for (u32 i = 0; i < m_slots.size(); ++i)
            if (m_slots[i].live) f(H{i, m_slots[i].generation}, m_slots[i].value);
    }

    [[nodiscard]] size_t size() const { return m_count; }

private:
    struct Slot {
        T value{};
        u32 generation = 1;
        bool live = false;
    };
    std::vector<Slot> m_slots;
    std::vector<u32> m_free;
    size_t m_count = 0;
};

} // namespace exo
