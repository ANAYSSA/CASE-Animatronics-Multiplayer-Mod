#include "../animation_timing.hpp"
#include <cassert>
#include <cmath>

int main(){
    station::ActionClock clock;
    // A previously completed interaction in the incoming baseline must not replay.
    assert(!clock.observe(9,4,0.0));
    assert(clock.observe(9,5,.2));
    assert(clock.observe(9,6,.4));
    assert(std::abs(clock.start-.4)<.00001);
    assert(!clock.observe(9,6,.5));
    // A respawn/new baseline with an old gesture id must not start an interaction.
    assert(!clock.observe(10,6,.7));
    assert(!clock.active(.8,1));
    assert(station::nicknameHeight(1.7f,1.f)>station::nicknameHeight(.6f,1.f));
    assert(std::abs((station::nicknameHeight(.42f,1.5f)-.42f)*1.5f-.16f)<.0001f);
}
