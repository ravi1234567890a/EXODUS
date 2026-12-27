#include "terrain/lod.h"

#include "core/assert.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace exo::terrain {
namespace {
constexpr f64 kInfinity = std::numeric_limits<f64>::infinity();
constexpr u64 kRootGroup = ~u64{0};  // no patch has this key
constexpr f64 kHiddenPriority = 0.1; // patches behind the horizon can wait
} // namespace

f32 morphFactor(const MorphFrame& frame, const DrawnPatch& patch, u32 i, u32 j, u32 cells, f32 cameraDistance,
                f32 elevation) {
    // Distance along the LOD sphere, from the true distance d and the height difference dh:
    //   d^2 = dh^2 + 4 r1 r2 sin^2(angle / 2)
    const f32 dh = static_cast<f32>(frame.cameraRadius - frame.planetRadius) - elevation;
    const f32 scale = static_cast<f32>(frame.lodRadius / frame.cameraRadius * frame.lodRadius) /
                      (static_cast<f32>(frame.planetRadius) + elevation);
    const f32 squared = std::max((cameraDistance - dh) * (cameraDistance + dh) * scale, 0.0f);
    const f32 lodDistance = std::max(std::sqrt(squared), static_cast<f32>(frame.clearance));

    const bool minS = i == 0, maxS = i == cells, minT = j == 0, maxT = j == cells;
    MorphClamp limits = patch.interior;
    if ((minS || maxS) && (minT || maxT))
        limits = patch.corners[(maxS ? 1u : 0u) + (maxT ? 2u : 0u)];
    else if (minS || maxS)
        limits = patch.edges[maxS ? 1 : 0];
    else if (minT || maxT)
        limits = patch.edges[maxT ? 3 : 2];
    if (patch.id.level == 0) return 0.0f; // nothing to turn into
    return std::clamp((lodDistance - patch.morphStart) / (patch.morphEnd - patch.morphStart), limits.lo, limits.hi);
}

LodSelector::LodSelector(const PlanetDesc& planet, std::span<const f64> levelErrors, const LodSettings& settings)
    : m_planet(planet), m_settings(settings), m_errors(levelErrors.begin(), levelErrors.end()) {
    EXO_ASSERT(settings.maxLevel <= PatchId::kMaxLevel && m_errors.size() > settings.maxLevel,
               "need an error for each of {} levels, got {}", settings.maxLevel + 1, m_errors.size());
    EXO_ASSERT(settings.pixelError > 0 && settings.morphFraction > 0 && settings.morphFraction < 0.5);
    m_frame.morph.planetRadius = planet.radius;
    m_frame.morph.lodRadius = planet.radius + std::min(planet.minElevation, 0.0);
    EXO_ASSERT(m_frame.morph.lodRadius > 0);
}

LodSelector::Node* LodSelector::node(const PatchId& id) {
    const auto it = m_nodes.find(id.key());
    return it == m_nodes.end() ? nullptr : &it->second;
}

LodSelector::Node& LodSelector::add(const PatchId& id, const ResidentPatches::Elevations& elevations, f32 fade) {
    Node n;
    n.id = id;
    n.outline = PatchOutline(id);
    n.fade = fade;
    n.horizontal = n.outline.distance(m_cameraDirection) * m_frame.morph.lodRadius;
    n.elevations = elevations;
    return m_nodes.insert_or_assign(id.key(), n).first->second;
}

void LodSelector::computeRanges(f64 pixelsPerRadian) {
    // Two demands. A level's parent may only appear where its error is small enough on screen. And where two levels
    // meet, the finer must be fully blended while the coarser has not begun: a patch that was split reaches at most
    // one diameter past its range, so the next blend must start beyond that. The second also keeps touching patches
    // within one level of each other.
    m_ranges.assign(m_settings.maxLevel + 2, 0.0);
    for (u32 level = m_settings.maxLevel; level > 0; --level) {
        const f64 forError = m_errors[level - 1] * pixelsPerRadian / m_settings.pixelError;
        const f64 diameter = maxPatchDiameter(level) * m_frame.morph.lodRadius;
        m_ranges[level] = std::max(forError, (m_ranges[level + 1] + diameter) / (1.0 - m_settings.morphFraction));
    }
    m_ranges[0] = kInfinity;
}

void LodSelector::computeClearance(f64 cameraElevation) {
    // The largest c for which all terrain within c metres (horizontally) lies at least c metres below the camera.
    f64 clearance = kInfinity;
    for (const auto& [key, n] : m_nodes) {
        if (n.split) continue;
        const f64 top = std::min(n.elevations.max + m_errors[n.id.level], m_planet.maxElevation);
        clearance = std::min(clearance, std::max(n.horizontal, cameraElevation - top));
    }
    m_frame.morph.clearance = std::max(clearance, 0.0);
}

f64 LodSelector::distance(const Node& n) const { return std::max(n.horizontal, m_frame.morph.clearance); }

bool LodSelector::wantsSplit(const Node& n) const { return distance(n) < m_ranges[n.id.level + 1]; }

f64 LodSelector::pixelsWithout(const Node& parent, const LodView& view) const {
    const f64 pixels = m_errors[parent.id.level] * view.pixelsPerRadian / std::max(distance(parent), 1.0);
    return aboveHorizon(parent) ? pixels : pixels * kHiddenPriority;
}

void LodSelector::fade(f64 dt) {
    for (auto& [key, n] : m_nodes) {
        if (n.fade <= 0) continue;
        // Far behind the wanted detail, for example after a fast descent: hurry.
        u32 behind = 0;
        while (n.id.level + behind < m_settings.maxLevel && distance(n) < m_ranges[n.id.level + behind + 1]) ++behind;
        const f64 step = m_settings.fadeSeconds > 0 ? dt * (1 + behind) / m_settings.fadeSeconds : 1.0;
        n.fade = static_cast<f32>(std::max(n.fade - step, 0.0));
    }
}

bool LodSelector::canMerge(const Node& n) {
    for (u32 q = 0; q < 4; ++q)
        if (node(n.id.child(q))->split) return false;
    // Afterwards nothing two levels finer may touch this patch.
    for (u32 q = 0; q < 4; ++q)
        for (const auto& steps : {kEdgeSteps, kCornerSteps})
            for (const Step step : steps)
                if (const auto other = neighbour(n.id.child(q), step))
                    if (const Node* o = node(*other); o && o->split) return false;
    return true;
}

bool LodSelector::canSplit(const Node& n) {
    // Blends must be over first, or this patch's edge would jump when it starts to border finer patches.
    if (n.fade > 0) return false;
    for (const auto& steps : {kEdgeSteps, kCornerSteps})
        for (const Step step : steps)
            if (const auto other = neighbour(n.id, step)) {
                const Node* o = node(*other);
                if (!o || (!o->split && o->fade > 0)) return false; // not there: a coarser patch covers it
            }
    return true;
}

void LodSelector::mergeFar(const ResidentPatches& resident) {
    for (auto& ids : m_byLevel) ids.clear();
    for (const auto& [key, n] : m_nodes)
        if (n.split && !wantsSplit(n)) m_byLevel[n.id.level].push_back(n.id);
    for (u32 level = m_settings.maxLevel; level-- > 0;) // finest first, so that several levels can go at once
        for (const PatchId& id : m_byLevel[level]) {
            Node& n = *node(id);
            if (!canMerge(n) || !resident.find(id)) continue;
            for (u32 q = 0; q < 4; ++q) m_nodes.erase(id.child(q).key());
            n.split = false;
            n.fade = 0;
        }
}

void LodSelector::splitNear(const ResidentPatches& resident) {
    for (auto& ids : m_byLevel) ids.clear();
    for (const auto& [key, n] : m_nodes)
        if (!n.split && wantsSplit(n)) m_byLevel[n.id.level].push_back(n.id);
    for (u32 level = 0; level < m_settings.maxLevel; ++level)
        for (const PatchId& id : m_byLevel[level]) {
            std::array<std::optional<ResidentPatches::Elevations>, 4> found;
            bool ready = true;
            for (u32 q = 0; q < 4 && ready; ++q) ready = (found[q] = resident.find(id.child(q))).has_value();
            if (!ready || !canSplit(*node(id))) continue;
            node(id)->split = true;
            for (u32 q = 0; q < 4; ++q) {
                const Node& child = add(id.child(q), *found[q], m_settings.fadeSeconds > 0 ? 1.0f : 0.0f);
                if (wantsSplit(child)) m_byLevel[level + 1].push_back(child.id);
            }
        }
}

bool LodSelector::aboveHorizon(const Node& n) const {
    // Rays that graze the lowest possible ground bound what can be seen over the curve of the planet.
    const f64 ground = m_frame.morph.lodRadius;
    if (m_frame.morph.cameraRadius <= ground) return true;
    const f64 top = m_planet.radius + std::min(n.elevations.max + m_errors[n.id.level], m_planet.maxElevation);
    const f64 reach = std::acos(ground / m_frame.morph.cameraRadius) + std::acos(std::min(ground / top, 1.0));
    return 2.0 * std::asin(std::min(n.horizontal / ground / 2.0, 1.0)) <= reach;
}

DrawnPatch LodSelector::describe(const Node& n) {
    DrawnPatch d;
    d.id = n.id;
    d.aboveHorizon = aboveHorizon(n);
    if (n.id.level > 0) {
        d.morphEnd = static_cast<f32>(m_ranges[n.id.level]);
        d.morphStart = static_cast<f32>(m_ranges[n.id.level] * (1.0 - m_settings.morphFraction));
    }
    d.interior.lo = n.fade;

    // Every patch that touches an edge or corner must place its vertices alike. In a settled scene the distances
    // already see to that; these limits make it hold while patches are missing or fading in.
    const auto limit = [&](std::initializer_list<Step> touching) {
        f32 lo = n.fade;
        bool finer = false;
        for (const Step step : touching)
            if (const auto other = neighbour(n.id, step)) {
                const Node* o = node(*other);
                if (!o) return MorphClamp{1, 1}; // coarser: lie on its surface
                if (o->split)
                    finer = true;
                else
                    lo = std::max(lo, o->fade);
            }
        return finer ? MorphClamp{0, 0} : MorphClamp{lo, 1};
    };
    for (size_t e = 0; e < 4; ++e) d.edges[e] = limit({kEdgeSteps[e]});
    for (size_t c = 0; c < 4; ++c) {
        const Step s = kCornerSteps[c];
        d.corners[c] = limit({s, {s.s, 0}, {0, s.t}});
    }
    return d;
}

void LodSelector::output(const LodView& view) {
    m_frame.drawn.clear();
    m_frame.requests.clear();
    for (u8 face = 0; face < 6; ++face) m_frame.requests.push_back({{face, 0, 0, 0}, kRootGroup, kInfinity, true});
    if (m_nodes.empty()) return;

    for (const auto& [key, n] : m_nodes) {
        if (!n.split) m_frame.drawn.push_back(describe(n));
        const bool wanted = n.id.level < m_settings.maxLevel && wantsSplit(n);
        if (!n.split && !wanted) continue;
        const f64 priority = pixelsWithout(n, view);
        for (u32 q = 0; q < 4; ++q) m_frame.requests.push_back({n.id.child(q), n.id.key(), priority, n.split});
    }
    // Hash order differs between standard libraries; callers get a fixed one.
    std::sort(m_frame.drawn.begin(), m_frame.drawn.end(),
              [](const DrawnPatch& a, const DrawnPatch& b) { return a.id.key() < b.id.key(); });
    std::sort(m_frame.requests.begin(), m_frame.requests.end(), [](const PatchRequest& a, const PatchRequest& b) {
        return a.priority != b.priority ? a.priority > b.priority : a.id.key() < b.id.key();
    });
}

const LodFrame& LodSelector::update(const LodView& view, const ResidentPatches& resident, f64 dt) {
    m_frame.morph.cameraRadius = glm::length(view.position);
    EXO_ASSERT(m_frame.morph.cameraRadius > 0 && view.pixelsPerRadian > 0);
    m_cameraDirection = view.position / m_frame.morph.cameraRadius;
    computeRanges(view.pixelsPerRadian);

    if (m_nodes.empty()) {
        std::array<std::optional<ResidentPatches::Elevations>, 6> roots;
        bool ready = true;
        for (u8 face = 0; face < 6; ++face) ready = (roots[face] = resident.find({face, 0, 0, 0})).has_value() && ready;
        if (ready)
            for (u8 face = 0; face < 6; ++face) add({face, 0, 0, 0}, *roots[face], 0);
    }
    for (auto& [key, n] : m_nodes) n.horizontal = n.outline.distance(m_cameraDirection) * m_frame.morph.lodRadius;

    if (!m_nodes.empty()) {
        const f64 cameraElevation = m_frame.morph.cameraRadius - m_planet.radius;
        computeClearance(cameraElevation);
        fade(dt);
        mergeFar(resident);
        splitNear(resident);
    }
    output(view);
    return m_frame;
}

} // namespace exo::terrain
