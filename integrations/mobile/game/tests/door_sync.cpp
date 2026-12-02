#include "../door_sync.hpp"
#include <cassert>

int main() {
    using namespace station;
    assert(lockpickMatches(355.f,-5.f,3.f));
    assert(!lockpickMatches(3.f,-5.f,3.f));
    assert(!lockpickMatches(360.f,0.f,-1.f));
    for(int i=0;i<=2;++i) assert(readDoorPose(nlohmann::json(i))==i);
    for(const auto &value:{nlohmann::json(2.9),nlohmann::json(2.),nlohmann::json(-1),nlohmann::json(3),
                           nlohmann::json(true),nlohmann::json("2"),nlohmann::json(nullptr),nlohmann::json(UINT64_MAX)})
        assert(readDoorPose(value)==-1);
    assert(readDoorPose(nlohmann::json::parse("2"))==2);
    DoorTapHistory taps;
    assert(taps.remember("guest",17));
    assert(!taps.remember("guest",17));
    assert(taps.remember("other",17));
    assert(taps.remember("guest",18));
    assert(!taps.remember("guest",17));
    DoorAuthority host;
    host.observe(2, false);
    auto closed = host.revision;
    // Three guests tap the closed door from opposite sides before the same host tick.
    assert(host.canMove(closed, 2, 0));
    host.observe(0, false);
    assert(!host.canMove(closed, 2, 1));
    assert(!host.canMove(closed, 2, 0));
    assert(!host.canMove(host.revision, 0, 1)); // an open door can only close
    assert(host.canMove(host.revision, 0, 2));
    host.observe(2, false);
    assert(!host.canMove(closed, 2, 0)); // late retry after a full open/close cycle
    assert(!host.canMove(host.revision, 2, -1));
    auto same = host.revision;
    host.observe(2, false);
    assert(host.revision == same);
    host.observe(2, true);
    assert(host.revision != same && !host.canMove(same, 2, 0));
}
