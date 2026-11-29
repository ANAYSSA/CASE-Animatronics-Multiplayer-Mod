#include "../station_encounter.hpp"
#include <cassert>
#include <limits>

int main() {
    using station::EncounterReach;
    EncounterReach reach;
    assert(!reach.encounter(0.f, 0.));
    assert(!reach.observe(EncounterReach::delegated));
    assert(!reach.observe(std::numeric_limits<float>::quiet_NaN()));
    assert(reach.observe(1.25f));
    assert(reach.shouldRestore(EncounterReach::delegated));
    assert(!reach.shouldRestore(3.f));
    for (int life = 0; life < 100; life++) {
        double time = life * 2.;
        assert(!reach.encounter(1.26f, time));
        assert(reach.encounter(1.25f, time));
        assert(!reach.encounter(.5f, time + .1));
        assert(!reach.observe(EncounterReach::delegated));
        assert(reach.radius == 1.25f);
    }
    station::SearchAttempts attempts;
    assert(!attempts.hold(true, 0));
    assert(!attempts.hold(false, 3));
    assert(attempts.hold(true, 3));
    assert(!attempts.hold(true, 3) && !attempts.finished(true, 0));
    assert(attempts.finished(false, 1) && attempts.release(1) == 4);
    assert(attempts.hold(true, 4) && attempts.finished(false, 0));
    assert(attempts.release(0) == 4);
    // If the engine scheduled a further search before the next network tick, preserve both counts.
    assert(attempts.hold(true, 4) && attempts.finished(true, 1));
    assert(attempts.release(1) == 5 && attempts.hold(true, 5));
    // A subsequently authored reach replaces the stored value and is restored on leave.
    assert(reach.observe(2.5f));
    assert(reach.encounter(2.4f, 201.));
    assert(reach.radius == 2.5f && reach.shouldRestore(EncounterReach::delegated));
}
