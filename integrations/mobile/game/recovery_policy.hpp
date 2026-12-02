#pragma once
#include "scene_api.hpp"
#include "station_policy.hpp"

namespace station {
// probeSpawn scans a 3x3 neighbourhood, casts down from the standing capsule, and returns a pivot.
// Authoritative CASE station layouts use the same standing capsule on Android and iOS.
inline bool expectedPlacement(Vec3 landed, Vec3 target, Vec3 entrance) {
    const auto shape = authoredStandingCapsule();
    const float tolerance = .25f;
    const float halfWidth = 2.f * shape.radius + .1f + tolerance;
    const float rayTop = shape.halfHeight + .35f;
    const float rayDepth = shape.halfHeight * 3.f + .7f;
    const float top = shape.standingPivot(rayTop) + tolerance;
    const float bottom = shape.standingPivot(rayTop - rayDepth) - tolerance;
    auto near = [&](Vec3 anchor) {
        float dy = landed.y - anchor.y;
        return std::abs(landed.x - anchor.x) <= halfWidth && std::abs(landed.z - anchor.z) <= halfWidth &&
               dy >= bottom && dy <= top;
    };
    return near(target) || near(entrance);
}

// The original station destroys completed objectives. A reattached scene can have empty
// slots for those entries; both supported station builds share the same authored order.
inline int resolveStory(const std::vector<std::string>& keys, const std::string& key, int ordinal) {
    if (!key.empty()) {
        auto found = std::find(keys.begin(),keys.end(),key);
        if (found != keys.end()) return static_cast<int>(found-keys.begin())+1;
    }
    if (ordinal < 1 || static_cast<size_t>(ordinal)>keys.size()) return -1;
    return key.empty() || keys[ordinal-1].empty() ? ordinal : -1;
}

class StoryRecovery {
    int target{-1};
    double nextAttempt{};
    bool loading{};
public:
    bool due(int actual, int authority, double now) {
        if (authority < 0 || actual <= authority) {
            *this = {};
            return false;
        }
        if (target != authority) {
            target = authority;
            nextAttempt = now + 1;
            loading = false;
        }
        return !loading && now >= nextAttempt;
    }
    void attempt(bool accepted, double now) {
        loading = accepted;
        nextAttempt = now + 1;
    }
};
}
