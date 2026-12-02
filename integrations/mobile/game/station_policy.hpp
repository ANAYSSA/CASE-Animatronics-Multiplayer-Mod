#pragma once
#include <algorithm>
#include <cmath>
#include <string>

namespace station {
// The original scene picks a different spawn parent on each new playthrough.
inline std::string pickupIdentity(const std::string &type, std::string name, const std::string &card,
                                  int paper) {
    if (type == "PickupBook" && paper >= 0)
        return type + "/" + std::to_string(paper);
    if (type == "PickupKeyCard" && !card.empty())
        return type + "/" + card;
    const std::string clone = "(Clone)";
    if (name.size() >= clone.size() && name.compare(name.size() - clone.size(), clone.size(), clone) == 0)
        name.resize(name.size() - clone.size());
    return type + "/" + name;
}
class BreakerRequest {
  public:
    void activate(double now) { until = now + 3.; }
    void acknowledge(bool powered) { if (powered) until = 0; }
    bool pending(double now) const { return now < until; }
  private:
    double until{};
};
class PickupClaim {
  public:
    bool available() const { return !done && deadline == 0; }
    bool committed() const { return done; }
    bool reserve(double now) {
        if (!available()) return false;
        deadline = now + 1;
        return true;
    }
    void failed() { deadline = 0; }
    bool observe(bool consumed, double now) {
        if (!deadline) return false;
        if (consumed) { done = true; deadline = 0; return true; }
        if (now >= deadline) failed();
        return false;
    }
  private:
    bool done{};
    double deadline{};
};
struct CapsuleShape {
    float radius{}, halfHeight{}, centerOffset{};
    bool valid() const {
        return std::isfinite(radius) && std::isfinite(halfHeight) && std::isfinite(centerOffset) &&
               radius > .02f && radius <= halfHeight && halfHeight < 5.f;
    }
    void rememberStanding(const CapsuleShape &measured) {
        if (measured.valid() && measured.halfHeight + .001f >= halfHeight &&
            measured.radius + .001f >= radius)
            *this = measured;
    }
    bool support(float normalY) const { return normalY >= .70f; }
    float standingPivot(float floor) const { return floor + halfHeight - centerOffset + .02f; }
    float lowerCenter(float floor) const { return floor + radius + .02f; }
    float upperCenter(float floor) const { return floor + 2.f * halfHeight - radius + .02f; }
    template <class Probe> bool checkClearance(float floor, Probe clear) const {
        if (!valid())
            return false;
        float bottom = lowerCenter(floor), top = upperCenter(floor);
        if (!clear(bottom, radius))
            return false;
        if (top <= bottom)
            return true;
        if (!clear(top, radius))
            return false;
        // Cover the entire cylinder between the endcaps, including its side between sphere centres.
        int count = int(std::ceil((top - bottom) / (.5f * radius)));
        float step = (top - bottom) / count;
        float cover = std::hypot(radius, .5f * step);
        for (int i = 0; i < count; ++i)
            if (!clear(bottom + (i + .5f) * step, cover))
                return false;
        return true;
    }
};
inline CapsuleShape authoredStandingCapsule() {
    return {.5f, 1.2f, .16f}; // Player collider serialized in the station on both target builds.
}
inline bool keypadEntry(const std::string &input, const std::string &clue) {
    auto digits = [](const std::string &value) {
        return !value.empty() &&
               std::all_of(value.begin(), value.end(), [](char c) { return c >= '0' && c <= '9'; });
    };
    return clue.size() <= 16 && input.size() >= clue.size() && input.size() <= 32 && digits(clue) &&
           digits(input);
}
template <class Contains>
bool acceptsKeypad(const std::string &input, const std::string &clue, bool closed, bool canInteract,
                   bool matchingDoor, Contains originalContains) {
    return closed && canInteract && matchingDoor && keypadEntry(input, clue) && originalContains();
}
inline bool phoneObjective(const std::string &name) {
    return name == "PhoneInCorridor" || name == "PhoneInDirector";
}
inline bool acceptsPhone(const std::string &objective, bool designated, bool canInteract, int current,
                         int handled) {
    return phoneObjective(objective) && designated && canInteract && current > 0 && current != handled;
}
inline bool hasMissionClock(const std::string &name) {
    return name == "FreeRoamTime" || name == "OpenLockedDoorTutorial";
}
inline bool isOpeningObjective(const std::string &name) {
    return name == "WakeUp" || name == "WakeUpTutorial";
}
} // namespace station
