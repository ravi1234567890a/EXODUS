#pragma once
// Objects the player has taken. Placement never changes; whoever draws or queries objects skips these.
#include "scatter/placement.h"

#include <unordered_set>

namespace exo::scatter {

// A placed object that cannot be walked through: an upright cylinder, planet surface frame.
struct Solid {
    dvec3 base{0.0};
    f64 radius = 0.0, height = 0.0;
};

class CollectedSet {
public:
    // False if it was collected already.
    bool collect(u64 id) { return m_ids.insert(id).second; }
    [[nodiscard]] bool contains(u64 id) const { return m_ids.contains(id); }
    [[nodiscard]] size_t size() const { return m_ids.size(); }

    // Calls fn(instance) for every object of the cell that is still there.
    template <typename Fn> void forEachPresent(const ScatterCell& cell, const Fn& fn) const {
        const bool none = m_ids.empty(); // the usual case, and this runs for every object every frame
        for (const Instance& instance : cell.instances)
            if (none || !contains(instance.id)) fn(instance);
    }

private:
    std::unordered_set<u64> m_ids;
};

} // namespace exo::scatter
