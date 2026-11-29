#include "../death_presentation.hpp"
#include <cassert>
#include <limits>
using namespace station;
int main(){
    // The stock coroutine can have reparented the camera before the cooperative
    // tick sees the death. Do not save the killer as the return anchor.
    assert(returnCamera(false,true)==ReturnCamera::lastPlayerRig);
    assert(returnCamera(false,false)==ReturnCamera::authoredPlayerRig);
    assert(returnCamera(true,true)==ReturnCamera::currentPlayerRig);
    DeathPresentationClock clock;
    assert(!clock.menuReady(8));
    clock.causePending(8);
    assert(!clock.menuReady(8.2));
    clock.start(8.2,1);
    clock.causePending(8.8);
    assert(!clock.menuReady(9.19));
    assert(clock.menuReady(9.21));
    clock.reset();
    clock.causePending(20);
    clock.causePending(20.6);
    assert(clock.menuReady(21));
    clock.reset();
    clock.start(30,4.1);
    assert(!clock.menuReady(34));assert(clock.menuReady(34.11));
    assert(screamerOffsets(false,false,true));
    assert(!screamerOffsets(false,true,false));
    assert(screamerOffsets(true,true,false));
    assert(!screamerOffsets(true,false,true));
    assert(safeAttackEye(1.6f,2.4f,1.f));
    assert(!safeAttackEye(-.4f,2.4f,1.f));
    assert(!safeAttackEye(2.f,2.4f,52.f));
    assert(!safeAttackEye(std::numeric_limits<float>::quiet_NaN(),2.4f,1.f));
}
