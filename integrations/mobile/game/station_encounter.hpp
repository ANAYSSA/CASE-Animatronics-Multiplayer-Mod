#pragma once
#include <cmath>

namespace station {
// The stock single-player attack schedules a scene change. During LAN play the same reach belongs to the host
// ledger.
struct EncounterReach {
    static constexpr float delegated = -1.f;
    float radius = 0;
    bool owned = false;
    double nextAttack = 0;

    bool observe(float configured) {
        if (!std::isfinite(configured) || configured < 0)
            return false;
        radius = configured;
        owned = true;
        return true;
    }
    bool shouldRestore(float current) const { return owned && current == delegated; }
    bool encounter(float distance, double time) {
        if (!owned || !std::isfinite(distance) || distance < 0 || distance > radius || time < nextAttack)
            return false;
        nextAttack = time + 2.;
        return true;
    }
};
// NearestPlaceSearch starts a new path and increments the attempt count when the delayed search runs.
struct SearchAttempts {
    int held = -1;
    bool hold(bool scheduled, int current) {
        if (!scheduled || current <= 0 || held >= 0)
            return false;
        held = current;
        return true;
    }
    bool finished(bool scheduled, int current) const { return held >= 0 && (!scheduled || current > 0); }
    int release(int current) {
        int combined = held + current;
        held = -1;
        return combined;
    }
};
} // namespace station
