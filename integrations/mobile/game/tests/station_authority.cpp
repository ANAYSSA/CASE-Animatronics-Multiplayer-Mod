#include "../station_policy.hpp"
#include <cassert>
#include <cmath>
#include <utility>
#include <vector>

using namespace station;
int main() {
    // The same story card and note spawn in different drawers on real Android/iPhone captures.
    assert(pickupIdentity("PickupKeyCard", "KeyRed", "RedKeyCard", -1) ==
           pickupIdentity("PickupKeyCard", "KeyRed(Clone)", "RedKeyCard", -1));
    assert(pickupIdentity("PickupBook", "note12", "", 12) != pickupIdentity("PickupBook", "note11", "", 11));
    assert(pickupIdentity("PickupLockpicks", "Lockpicks", "", -1) !=
           pickupIdentity("PickupBattery", "Lockpicks", "", -1));
    // Original bounds: radius .5, height 2.4, centre +.16. Checkpoints may represent feet or a root pivot.
    CapsuleShape shape{.5f, 1.2f, .16f};
    assert(std::abs(shape.standingPivot(-2.42f) + 1.36f) < .0001f);
    assert(!CapsuleShape{}.valid());
    assert(shape.valid() && !shape.support(.1f) && shape.support(.9f));
    assert(shape.lowerCenter(-2.42f) > -2.42f && shape.upperCenter(-2.42f) > shape.lowerCenter(-2.42f));
    CapsuleShape stored = authoredStandingCapsule();
    stored.rememberStanding({.5f, .7f, -.34f}); // death after crouching under a desk
    assert(std::abs(stored.halfHeight - 1.2f) < .0001f);
    assert(std::abs(stored.centerOffset - .16f) < .0001f);
    stored.rememberStanding({.55f, 1.3f, .2f});
    stored.rememberStanding({}); // inactive collider at death
    assert(stored.halfHeight == 1.3f && stored.radius == .55f);
    std::vector<std::pair<float, float>> probes;
    assert(shape.checkClearance(0, [&](float centre, float radius) {
        probes.emplace_back(centre, radius);
        return true;
    }));
    const float lower = shape.lowerCenter(0), upper = shape.upperCenter(0);
    for (int i = 0; i <= 300; ++i) {
        float y = lower + (upper - lower) * i / 300;
        bool covered = false;
        for (const auto &p : probes)
            covered |=
                shape.radius * shape.radius + (p.first - y) * (p.first - y) <= p.second * p.second + 1e-6f;
        assert(covered); // a thin obstruction at the side of the capsule between sphere centres
    }
    assert(!shape.checkClearance(0, [&](float, float) { return false; }));
    BreakerRequest breaker;
    assert(!breaker.pending(5));
    breaker.activate(5);
    breaker.acknowledge(false); // Old snapshots arrive during physical interaction.
    assert(breaker.pending(5.6) && !breaker.pending(8));
    breaker.activate(10);
    breaker.acknowledge(true);
    assert(!breaker.pending(10.6));
    breaker.acknowledge(false); // A later story reset never recreates the request.
    assert(!breaker.pending(11));
    PickupClaim claim;
    assert(claim.available() && claim.reserve(1));
    assert(!claim.reserve(1));
    claim.failed();
    assert(claim.available() && claim.reserve(2));
    assert(!claim.observe(false, 2.1));
    assert(!claim.observe(false, 3.1) && claim.available());
    assert(claim.reserve(4) && claim.observe(true, 4.1) && claim.committed());
    assert(!claim.reserve(5) && !claim.observe(true, 6));
    // Only physical numeric input from a real door panel can be submitted to the host validator.
    assert(keypadEntry("0142", "0142") && keypadEntry("90142", "0142"));
    assert(!keypadEntry("0", "0142") && !keypadEntry("xx0142", "0142") && !keypadEntry("0142", "") &&
           !keypadEntry(std::string(33, '1'), "1111"));
    auto attempt = [&](std::string input, bool closed, bool matching) {
        std::string writtenOnClue = "0142";
        return acceptsKeypad(input, writtenOnClue, closed, true, matching,
                             [&] { return input.find(writtenOnClue) != std::string::npos; });
    };
    // Physical control-room fixture has get_IsOn()==false before a successful unlock. CanInteract
    // selects an authored opening animation from this flag and still returns true for that door.
    assert(attempt("0142", true, true));
    assert(attempt("90142", true, true)); // target builds both call String.Contains
    assert(!attempt("0124", true, true) && !attempt("0142", false, true) && !attempt("0142", true, false));
    assert(acceptsPhone("PhoneInCorridor", true, true, 5, -1));
    assert(!acceptsPhone("PhoneInCorridor", true, true, 5, 5) &&
           !acceptsPhone("PhoneInDirector", false, true, 14, -1));
    assert(!acceptsPhone("WakeUp", true, true, 1, -1) &&
           !acceptsPhone("PhoneInDirector", true, false, 14, -1));
    assert(phoneObjective("PhoneInCorridor") && phoneObjective("PhoneInDirector"));
    assert(!phoneObjective("WakeUp") && !phoneObjective("OpenLockedDoor"));
    assert(hasMissionClock("FreeRoamTime") && !hasMissionClock("Offer") && !hasMissionClock("TimeSystem"));
    assert(isOpeningObjective("WakeUp") && isOpeningObjective("WakeUpTutorial") &&
           !isOpeningObjective("OpenLockedDoor"));
}
