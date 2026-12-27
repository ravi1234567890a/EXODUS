#pragma once
// Reference frames: how one world spans a galaxy map and a pebble.
//
// A position is a frame plus a double-precision offset in metres. Frames form a tree, for example
//   star system (inertial) -> planet (inertial) -> planet surface (rotates with the planet) -> spacecraft
// A double resolves about 0.03 mm at 1 AU and about 1 nm on an Earth-sized planet, so nothing ever uses a float
// for a world position. The renderer receives positions relative to the camera, which floats hold well.
#include "core/handle.h"

#include <vector>

namespace exo {

struct FrameTag;
using FrameId = Handle<FrameTag>;

struct WorldPosition {
    FrameId frame;
    dvec3 local{0.0};
};

// Position, orientation and motion of a body, all expressed in one frame.
struct KinematicState {
    FrameId frame;
    dvec3 position{0.0};
    dvec3 velocity{0.0};
    dquat orientation{1.0, 0.0, 0.0, 0.0}; // body -> frame
    dvec3 angularVelocity{0.0};            // rad/s, in frame axes
};

// How a frame moves in its parent.
struct FrameMotion {
    dvec3 position{0.0}; // origin of the frame, in its parent
    dvec3 velocity{0.0};
    dquat orientation{1.0, 0.0, 0.0, 0.0}; // frame -> parent
    dvec3 angularVelocity{0.0};            // rad/s, in parent axes
};

class FrameTree {
public:
    FrameId create(FrameId parent, const FrameMotion& motion = {}); // an invalid parent makes a root
    void destroy(FrameId id);                                  // must have no children
    void setMotion(FrameId id, const FrameMotion& motion);
    [[nodiscard]] const FrameMotion& motion(FrameId id) const;
    [[nodiscard]] FrameId parent(FrameId id) const;
    [[nodiscard]] bool alive(FrameId id) const { return m_frames.get(id) != nullptr; }

    // Conversions need a common ancestor; frames of different trees are a programming error.
    [[nodiscard]] dvec3 convertPosition(const WorldPosition& p, FrameId to) const;
    [[nodiscard]] dvec3 convertDirection(FrameId from, const dvec3& direction, FrameId to) const;
    // Also carries velocity across, including the omega x r term, so that a craft handed from the inertial planet
    // frame to the rotating surface frame keeps its true motion.
    [[nodiscard]] KinematicState convert(const KinematicState& s, FrameId to) const;

private:
    struct Node {
        FrameId parent;
        FrameMotion motion;
        u32 children = 0;
    };
    [[nodiscard]] const Node& node(FrameId id) const;
    [[nodiscard]] FrameId commonAncestor(FrameId a, FrameId b) const;
    [[nodiscard]] KinematicState toParent(const KinematicState& s) const;
    [[nodiscard]] KinematicState toChild(const KinematicState& s, FrameId child) const;

    HandlePool<Node, FrameTag> m_frames;
};

} // namespace exo
