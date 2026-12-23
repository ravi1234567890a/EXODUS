// Only + - * / and sqrt on doubles here, like all generation code, so every machine builds the same rivers.
#include "planet/water.h"

#include "core/assert.h"
#include "noise/fractal.h"
#include "planet/earthlike_fields.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <queue>
#include <tuple>

namespace exo::planet {
namespace {

using noise::Jet;

constexpr f64 kValleyFlow = 2.5; // rain-weighted drainage cells that cut a valley
constexpr f64 kRiverFlow = 9.0;  // and that keep a river in it
constexpr f64 kLakeDepth = 40;   // hollows shallower than this silt up
constexpr f64 kBank = 4.0;       // floodplain height above the river, metres
constexpr f64 kValleyReach = 4500;                   // walls are cut this far beyond the floodplain
constexpr f64 kRagged = 1.6;                         // how much the meander shift roughens lake shores
constexpr f64 kShore = 800;                          // low ground is raised this far around a lake
constexpr f64 kMargin = 5500;                        // more than the meander warp can move a point

// --- Cube grid -------------------------------------------------------------------------------------------------

dvec3 cubePoint(int face, f64 u, f64 v) {
    const int a = face / 2;
    dvec3 p{0.0};
    p[a] = face % 2 ? -1.0 : 1.0;
    p[(a + 1) % 3] = u;
    p[(a + 2) % 3] = v;
    return p / std::sqrt(glm::dot(p, p));
}

int cubeFace(const dvec3& d, f64& u, f64& v) {
    const f64 x = std::fabs(d.x), y = std::fabs(d.y), z = std::fabs(d.z);
    const int a = x >= y && x >= z ? 0 : y >= z ? 1 : 2;
    const f64 inverse = 1.0 / std::fabs(d[a]);
    u = d[(a + 1) % 3] * inverse;
    v = d[(a + 2) % 3] * inverse;
    return 2 * a + (d[a] < 0.0);
}

// Evens out the cell sizes: close to tan(pi/4 x).
f64 spread(f64 x) { return x * (0.79 + 0.21 * x * x); }
f64 unspread(f64 u) {
    f64 x = u;
    for (int i = 0; i < 4; ++i) x -= (spread(x) - u) / (0.79 + 0.63 * x * x);
    return x;
}

int cellIndex(f64 x, int cells) { return std::clamp(static_cast<int>((x + 1.0) * 0.5 * cells), 0, cells - 1); }

// The node `di`, `dj` cells away, across a face edge if need be.
int neighbour(int node, int di, int dj) {
    constexpr int n = WaterNetwork::kGrid;
    int face = node / (n * n), i = node % n + di, j = node / n % n + dj;
    if (i < 0 || i >= n || j < 0 || j >= n) {
        const auto centre = [](int k) { return spread((k + 0.5) * (2.0 / n) - 1.0); };
        const dvec3 d = cubePoint(face, centre(i), centre(j));
        f64 u, v;
        face = cubeFace(d, u, v);
        i = cellIndex(unspread(u), n);
        j = cellIndex(unspread(v), n);
    }
    return (face * n + j) * n + i;
}

// --- Jets ------------------------------------------------------------------------------------------------------

// min(a, b) with the corner rounded over `k`.
Jet softMin(const Jet& a, const Jet& b, f64 k) {
    const f64 h = 0.5 + 0.5 * (b.value - a.value) / k;
    if (h <= 0.0) return b;
    if (h >= 1.0) return a;
    Jet r = b + (a - b) * h;
    r.value -= k * h * (1.0 - h);
    return r;
}

struct Nearest {
    Jet distance, level, width; // at the closest point of the reach
};
Nearest nearest(const WaterNetwork::Reach& r, const dvec3& q) {
    const dvec3 flat = q - r.up * glm::dot(q, r.up);
    const dvec3 along = r.b - r.a;
    const f64 lengthSquared = glm::dot(along, along);
    Jet t(0.0);
    if (lengthSquared > 0.0) {
        const f64 raw = glm::dot(flat - r.a, along) / lengthSquared;
        t = raw <= 0.0 ? Jet(0.0) : raw >= 1.0 ? Jet(1.0) : Jet(raw, along / lengthSquared);
    }
    const dvec3 delta = flat - (r.a + along * t.value);
    const f64 distance = std::sqrt(glm::dot(delta, delta) + 1.0);
    return {Jet(distance, delta / distance), r.levelA + (r.levelB - r.levelA) * t,
            r.widthA + (r.widthB - r.widthA) * t};
}

} // namespace

std::vector<dvec3> WaterNetwork::nodeDirections(Seed seed) {
    std::vector<dvec3> directions(kNodes);
    Random random(seed.child("drainage points"));
    for (int node = 0; node < kNodes; ++node) {
        const int face = node / (kGrid * kGrid), i = node % kGrid, j = node / kGrid % kGrid;
        const f64 x = (i + 0.5 + random.range(-0.35, 0.35)) * (2.0 / kGrid) - 1.0;
        const f64 y = (j + 0.5 + random.range(-0.35, 0.35)) * (2.0 / kGrid) - 1.0;
        directions[node] = cubePoint(face, spread(x), spread(y));
    }
    return directions;
}

void WaterNetwork::build(f64 radius, Seed seed, std::span<const dvec3> directions, std::span<const f64> heights,
                         std::span<const f64> moisture, const std::function<f64(const dvec3&)>& heightAt) {
    EXO_ASSERT(directions.size() == kNodes && heights.size() == kNodes && moisture.size() == kNodes);
    m_radius = radius;
    m_reaches.clear();

    // Flood inwards from the sea, always from the lowest water first. Each point drains to the one it was reached
    // from, and a hollow fills to the height of its way out.
    std::vector<int> downstream(kNodes, -1), order;
    std::vector<f64> filled(kNodes, 0.0);
    std::vector<char> reached(kNodes, 0);
    using Entry = std::tuple<f64, u32, int>; // water height, order of arrival, node
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> queue;
    u32 arrival = 0;
    for (int n = 0; n < kNodes; ++n)
        if (heights[n] < 0.0) {
            reached[n] = 1;
            queue.push({0.0, arrival++, n});
        }
    order.reserve(kNodes);
    while (!queue.empty()) {
        const int n = std::get<2>(queue.top());
        queue.pop();
        order.push_back(n);
        for (int dj = -1; dj <= 1; ++dj)
            for (int di = -1; di <= 1; ++di) {
                const int m = neighbour(n, di, dj);
                if (reached[m]) continue;
                reached[m] = 1;
                downstream[m] = n;
                filled[m] = std::max(heights[m], filled[n]);
                queue.push({filled[m], arrival++, m});
            }
    }

    std::vector<f64> flow(kNodes, 0.0);
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        const int n = *it;
        if (downstream[n] < 0) continue;
        flow[n] += 0.05 + std::clamp((moisture[n] - 0.15) * 1.6, 0.0, 1.0);
        flow[downstream[n]] += flow[n];
    }

    const auto isLake = [&](int n) {
        return downstream[n] >= 0 && filled[n] - heights[n] > kLakeDepth && moisture[n] > 0.35;
    };
    // Water surface at each point, never rising downstream.
    std::vector<f64> level(kNodes, 0.0);
    for (const int n : order) {
        if (downstream[n] < 0) continue;
        const f64 incision = isLake(n) ? 3.0 : std::min(12.0 + 4.0 * std::sqrt(flow[n]), 70.0);
        level[n] = std::max(level[downstream[n]], filled[n] - incision);
    }

    const auto width = [](f64 f) { return f < kRiverFlow ? 0.0 : 15.0 + 9.0 * std::sqrt(f - kRiverFlow + 1.0); };
    const auto add = [&](int from, int to, f64 widthFrom, f64 widthTo, f64 depth, bool lake) {
        Reach r;
        dvec3 end = directions[to];
        // A river that reaches the sea ends at the shore, at sea level, not at the point far out that drains it.
        if (heights[to] < 0.0 && heights[from] >= 0.0) {
            dvec3 landward = directions[from];
            for (int i = 0; i < 10; ++i) {
                const dvec3 middle = landward + end;
                const dvec3 halfway = middle / std::sqrt(glm::dot(middle, middle));
                (heightAt(halfway) < 0.0 ? end : landward) = halfway;
            }
        }
        const dvec3 a = directions[from] * radius, b = end * radius;
        const dvec3 middle = directions[from] + end;
        r.up = middle / std::sqrt(glm::dot(middle, middle));
        r.a = a - r.up * glm::dot(a, r.up);
        r.b = b - r.up * glm::dot(b, r.up);
        r.levelA = level[from];
        r.levelB = level[to];
        r.widthA = widthFrom;
        r.widthB = widthTo;
        r.depth = depth;
        r.lake = lake;
        r.centre = (a + b) * 0.5;
        const f64 widest = std::max(widthFrom, widthTo);
        const f64 extent = lake ? widest + kValleyReach + 4000.0 : 2.5 * widest + 120.0 + kValleyReach;
        const f64 bound = 0.5 * std::sqrt(glm::dot(b - a, b - a)) + extent + 100.0;
        r.boundSquared = bound * bound;
        m_reaches.push_back(r);
    };

    Random random(seed.child("lake shores"));
    std::vector<f64> lakeRadius(kNodes, 0.0);
    for (int n = 0; n < kNodes; ++n)
        if (isLake(n)) lakeRadius[n] = random.range(4500, 8500);
    for (int n = 0; n < kNodes; ++n) {
        if (lakeRadius[n] > 0.0) {
            const f64 depth = std::min(10.0 + 0.5 * (filled[n] - heights[n]), 120.0);
            add(n, n, lakeRadius[n], lakeRadius[n], depth, true);
            for (int dj = -1; dj <= 1; ++dj)
                for (int di = -1; di <= 1; ++di) {
                    const int m = neighbour(n, di, dj);
                    if (m > n && lakeRadius[m] > 0.0 && filled[m] == filled[n])
                        add(n, m, lakeRadius[n], lakeRadius[m], depth, true);
                }
        }
        const int to = downstream[n];
        if (to < 0 || flow[n] < kValleyFlow || (lakeRadius[n] > 0.0 && lakeRadius[to] > 0.0)) continue;
        const f64 from = width(flow[n]);
        add(n, to, from, std::min(width(flow[to]), 1.3 * from + 10.0), 2.0 + 0.35 * std::sqrt(flow[n]), false);
    }
    index();
}

void WaterNetwork::index() {
    std::vector<std::pair<u32, u32>> entries; // lookup cell, reach
    std::vector<u32> cells;
    constexpr f64 kStep = 5000;
    for (u32 i = 0; i < m_reaches.size(); ++i) {
        const Reach& r = m_reaches[i];
        const dvec3 along = r.b - r.a;
        const f64 length = std::sqrt(glm::dot(along, along));
        const f64 reach = std::sqrt(r.boundSquared) - 0.5 * length + kMargin;
        // Two axes across the reach.
        dvec3 e = length > 1.0 ? along / length : glm::cross(r.up, std::fabs(r.up.y) < 0.9 ? dvec3(0, 1, 0)
                                                                                         : dvec3(1, 0, 0));
        e /= std::sqrt(glm::dot(e, e));
        const dvec3 s = glm::cross(r.up, e);
        const int across = static_cast<int>(reach / kStep) + 1;
        const int beyond = static_cast<int>((0.5 * length + reach) / kStep) + 1;
        cells.clear();
        for (int y = -across; y <= across; ++y)
            for (int x = -beyond; x <= beyond; ++x) {
                const dvec3 p = r.centre + e * (x * kStep) + s * (y * kStep);
                f64 u, v;
                const int face = cubeFace(p, u, v);
                cells.push_back(static_cast<u32>((face * kLookup + cellIndex(v, kLookup)) * kLookup +
                                                 cellIndex(u, kLookup)));
            }
        std::sort(cells.begin(), cells.end());
        cells.erase(std::unique(cells.begin(), cells.end()), cells.end());
        for (const u32 c : cells) entries.push_back({c, i});
    }
    std::sort(entries.begin(), entries.end());
    m_cellStart.assign(6 * kLookup * kLookup + 1, 0);
    m_cellReach.clear();
    m_cellReach.reserve(entries.size());
    for (const auto& [cell, reach] : entries) {
        ++m_cellStart[cell + 1];
        m_cellReach.push_back(reach);
    }
    for (size_t c = 1; c < m_cellStart.size(); ++c) m_cellStart[c] += m_cellStart[c - 1];
}

void WaterNetwork::apply(const dvec3& direction, const Shift& shift, f64 minWavelength, Ground& ground) const {
    // Valleys and lakes are a few kilometres across; coarse levels do without them.
    const f64 valleyDetail = noise::detailWeight(6000, minWavelength);
    const f64 lakeDetail = noise::detailWeight(kNoWaterWavelength, minWavelength);
    if (lakeDetail == 0.0) return;
    f64 u, v;
    const int face = cubeFace(direction, u, v);
    const size_t cell = (face * kLookup + cellIndex(v, kLookup)) * kLookup + cellIndex(u, kLookup);
    const u32 begin = m_cellStart[cell], end = m_cellStart[cell + 1];
    if (begin == end) return;

    const dvec3 p = direction * m_radius;
    const dvec3 q = p + dvec3(shift.x.value, shift.y.value, shift.z.value);
    // Turns a gradient taken at `q` into one with respect to the true position.
    const auto pullBack = [&shift](const Jet& a) {
        return Jet(a.value, a.gradient + a.gradient.x * shift.x.gradient + a.gradient.y * shift.y.gradient +
                                a.gradient.z * shift.z.gradient);
    };

    const Jet terrain(ground.elevation, ground.slope);
    Jet cut(0.0);                                       // deepest valley wall here
    Jet channel(0.0);                                   // deepest river bed below the floodplain
    Jet floorWeight(0.0), waterWeight(0.0);             // of the nearest floodplain and river
    Jet floorSum(0.0), levelSum(0.0);
    Jet shares(0.0);
    Jet shore(1e30), lakeLevel(0.0);                    // signed distance to the nearest lake shore
    f64 lakeDepth = 0.0;

    for (u32 k = begin; k < end; ++k) {
        const Reach& r = m_reaches[m_cellReach[k]];
        const dvec3 offset = q - r.centre;
        if (glm::dot(offset, offset) > r.boundSquared) continue;
        Nearest n = nearest(r, q);
        // Gradients with respect to the true position, not the meandered one.
        n.distance = pullBack(n.distance);
        n.level = pullBack(n.level);
        n.width = pullBack(n.width);
        if (r.lake) {
            const Jet s = n.distance - n.width + kRagged * shift.y;
            if (s.value < shore.value) {
                shore = s;
                lakeLevel = n.level;
                lakeDepth = r.depth;
            }
            continue;
        }
        if (valleyDetail == 0.0) continue;
        const Jet& d = n.distance;
        const Jet plain = 2.5 * n.width + 120.0; // half width of the valley floor
        const Jet x = d - plain;
        if (x.value > kValleyReach) continue;
        const Jet rise = x.value > 0.0 ? 0.06 * x + noise::square(x) * (1.0 / 9000.0) : Jet(0.0);
        const Jet wall = n.level + kBank + rise;
        const Jet fade = noise::smoothstep(kValleyReach, 0.6 * kValleyReach, x);
        const Jet depth = (terrain - softMin(terrain, wall, 30)) * fade;
        if (depth.value > cut.value) cut = depth;

        const Jet inFloor = noise::smoothstep(1.0, 0.0, (d - plain) * (1.0 / (plain.value + 600.0)));
        if (inFloor.value == 0.0) continue;
        // Averaging by the fourth power keeps the nearest river in charge and still changes smoothly.
        const Jet share = noise::square(noise::square(inFloor));
        floorSum += share * (n.level + kBank);
        levelSum += share * n.level;
        shares += share;
        if (inFloor.value > floorWeight.value) floorWeight = inFloor;

        if (n.width.value <= 0.0) continue;
        const f64 channelDetail = noise::detailWeight(6.0 * n.width.value, minWavelength);
        if (channelDetail == 0.0) continue;
        const Jet across = d * (1.0 / n.width.value);
        Jet bed = kBank * noise::smoothstep(n.width.value + 100.0, n.width.value, d);
        if (across.value < 1.0) bed += r.depth * (1.0 - noise::square(across));
        bed = bed * channelDetail;
        if (bed.value > channel.value) channel = bed;
        // Narrow streams have no water until they are wide enough to see.
        // The level is held across the whole floodplain, which lies above it, so that a coarse mesh can interpolate
        // the surface up to the bank. It falls away only outside, faster than the ground can.
        const Jet wet = noise::smoothstep(0.5, 0.0, (d - plain) * (1.0 / (plain.value + 600.0))) * channelDetail *
                        std::clamp(n.width.value / 15.0, 0.0, 1.0);
        if (wet.value > waterWeight.value) waterWeight = wet;
    }

    Jet height = terrain - cut * valleyDetail;
    Jet water(ground.water);
    if (shares.value > 0.0) {
        const Jet inverse = noise::chain(shares, 1.0 / shares.value, -1.0 / (shares.value * shares.value));
        const Jet floorLevel = floorSum * inverse;
        // Rivers near sea level do not build banks out into the sea. Higher up, low ground is always filled.
        Jet gate = noise::smoothstep(-2.0, 6.0, terrain);
        gate += (1.0 - gate) * noise::smoothstep(6.0 + kBank, 14.0 + kBank, floorLevel);
        const Jet weight = floorWeight * valleyDetail * gate;
        height = height + (floorLevel - height) * weight - channel;
        water = water + (levelSum * inverse - water) * waterWeight;
        ground.moisture += (std::max(ground.moisture, 0.8) - ground.moisture) * 0.7 * weight.value;
        ground.bed = std::clamp((channel.value - kBank) * 2.0, 0.0, 1.0) * waterWeight.value;
    }

    if (shore.value < kValleyReach) {
        const Jet rise = shore.value > 0.0 ? 0.08 * shore + noise::square(shore) * (1.0 / 9000.0) : Jet(0.0);
        const Jet inside = noise::smoothstep(0.0, -1500.0, shore);
        const Jet highest = lakeLevel + 2.0 - (2.0 + lakeDepth) * inside + rise;
        const Jet walled = softMin(height, highest, 6.0);
        const Jet lowered = (height - walled) * noise::smoothstep(kValleyReach, 0.6 * kValleyReach, shore) * lakeDetail;
        height = height - lowered;
        // A river whose banks were cut down drops with them, so it enters the lake without standing above it.
        water.value = std::max(ground.water, water.value - lowered.value);
        // Low ground near the shore is raised, so the water has something to lie against. River mouths stay open.
        const Jet rim = lakeLevel + 2.0 - channel;
        if (height.value < rim.value) {
            const Jet raise = shore.value >= 0.0 ? noise::smoothstep(kShore, 0.25 * kShore, shore)
                                                 : noise::smoothstep(-400.0, 0.0, shore);
            height = height + (rim - height) * raise * lakeDetail;
        }
        const Jet held = noise::smoothstep(0.75 * kShore, 0.25 * kShore, shore) * lakeDetail;
        water = water + (lakeLevel - water) * held;
        const f64 under = std::clamp((lakeLevel.value - height.value) * 0.5, 0.0, 1.0) * held.value;
        ground.bed = std::max(ground.bed, under);
    }

    ground.elevation = height.value;
    ground.slope = height.gradient - direction * glm::dot(height.gradient, direction);
    ground.water = water.value;
}

} // namespace exo::planet
