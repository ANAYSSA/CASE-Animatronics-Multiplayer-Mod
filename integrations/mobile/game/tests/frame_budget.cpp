#include "../frame_budget.hpp"
#include <cassert>
using namespace station;
int main(){
    FrameBudget b;
    assert(!b.begin(50,-1));
    assert(b.reason() == FrameBudget::Reason::unsupportedRefresh);
    assert(!b.begin(60,120));
    assert(b.reason() == FrameBudget::Reason::explicitGameTarget);
    assert(!b.begin(60,0));
    assert(b.begin(120,-1)==60);
    assert(b.reason() == FrameBudget::Reason::active);
    assert(!b.sample(59,18,60));
    assert(!b.sample(30,40,60));
    assert(!b.sample(55,17,60));
    assert(!b.sample(29,34,60));
    assert(b.sample(28,40,60)==-1);
    assert(b.reason() == FrameBudget::Reason::slowFrames);
    assert(!b.release(30));
    assert(!b.begin(90,30)); // respect explicit game / player caps
    assert(b.begin(90,-1)==90);
    assert(b.release(90)==-1);
    assert(b.begin(144,-1)==72);
    assert(!b.release(40)); // the game's own setting changed while playing
    assert(b.begin(60,-1)==60);
    assert(!b.sample(30,34,40));
    assert(b.reason() == FrameBudget::Reason::externalTarget);
    assert(!b.release(60)); // external owner retained its new setting
}
