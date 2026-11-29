#pragma once
#include <limits>
#include <cstdint>
namespace station {
// A socket can replace a prior socket while the game is between two ticks.
struct SeatPresence {
    uint64_t confirmed{};
    bool ready(uint64_t current) const { return current != 0 && current == confirmed; }
    void confirm(uint64_t current) { confirmed = current; }
};
struct LifeTicket {
    int generation{};
    bool dead{},pending{};
    bool needsPlacement(int localGeneration) const {
        return generation > localGeneration && (!dead || pending);
    }
    bool request(int observed){
        if(!dead || pending || observed!=generation || generation==std::numeric_limits<int>::max())return false;
        ++generation;pending=true;
        return true;
    }
    bool acknowledge(int placed){
        if(!dead || !pending || placed!=generation)return false;
        pending=dead=false;
        return true;
    }
};
}
