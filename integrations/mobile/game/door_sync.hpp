#pragma once
#include <cstdint>
#include <cmath>
#include <algorithm>
#include <deque>
#include <string>
#include "vendor/json.hpp"

namespace station {
inline int readDoorPose(const nlohmann::json &value) {
    if (!value.is_number_integer() || value < 0 || value > 2) return -1;
    return value.get<int>();
}
class DoorTapHistory {
    std::deque<std::pair<std::string,std::uint64_t>> handled;
public:
    bool remember(const std::string &actor,std::uint64_t tap) {
        auto entry=std::make_pair(actor,tap);
        if (std::find(handled.begin(),handled.end(),entry)!=handled.end()) return false;
        if (handled.size()==64) handled.pop_front();
        handled.push_back(std::move(entry));
        return true;
    }
};
inline bool lockpickMatches(float localZ, float sweetspot, float tolerance) {
    return std::isfinite(localZ) && localZ>=0 && localZ<=360 && std::isfinite(sweetspot) && std::isfinite(tolerance) &&
           tolerance>=0 && tolerance<=180 && std::abs(std::remainder(localZ-sweetspot,360.f))<=tolerance+.01f;
}
struct DoorAuthority {
    int pose{-1};
    bool locked{};
    std::uint64_t revision{};
    void observe(int current, bool latch) {
        if (current >= 0 && current <= 2 && (current != pose || latch != locked)) {
            pose = current;
            locked = latch;
            ++revision;
        }
    }
    bool canMove(std::uint64_t seen, int from, int to) const {
        // DoorState 0/1 open on opposite sides; 2 is closed.
        return revision && seen == revision && from == pose && to >= 0 && to <= 2 &&
               ((from == 2) != (to == 2));
    }
};
}
