#pragma once
#include "scene_api.hpp"

namespace station {
struct GearState {
    bool torchHeld{}, torchOn{}, tabletUp{}, usingLock{}, tabletHeld{}, torchSwitch{};
    float torchIntensity{};
    bool hasBeamAim{};
    Quat beamRotation{};
};
}
