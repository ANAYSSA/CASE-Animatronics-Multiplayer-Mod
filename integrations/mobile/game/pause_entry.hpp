#pragma once
#include "scene_api.hpp"

namespace station {
// Temporarily rebind the authored checkpoint button in the multiplayer station.
// Original listeners and localization are restored if the same scene becomes solo.
class PauseEntry {
    Ref load, resume, deathLoad, previousEvent, label, localization, marker, signal;
    bool localized{}, deathEnabled{};
    std::string oldText;
    Method setClick{};
    double retryAt{};
public:
    void tick(double now, void (*open)());
    void clear();
};
}
