#include "../cover_spawn.hpp"
#include <cassert>
using namespace station;

int main(){
    CoverReservations seats;
    assert(seats.admit("guest","table",true));
    for(auto other:{"host","peer2","peer3"})assert(!seats.admit(other,"table",true));
    assert(seats.admit("guest","table",true));
    seats.release("peer2");
    assert(!seats.admit("host","table",true));
    seats.release("guest");
    assert(seats.admit("host","table",true));
    assert(!seats.admit("guest","farCloset",false));
    assert(seats.admit("host","closet",true));
    assert(seats.admit("guest","table",true));
    assert(!safeFromEnemies({0,0,0},{{{1,0,0},1.8f}}));
    assert(safeFromEnemies({14,0,0},{{{1,0,0},1.8f}}));
    assert(!safeFromEnemies({8,0,0},{{{0,0,0},7.f}}));
    RespawnGrace grace;
    assert(!grace.active(0));
    grace.start(111.);
    assert(grace.active(111.) && grace.active(115.99) && !grace.active(116.));
    assert(!clearLostChase(4,false,true));
    assert(clearLostChase(4,false,false));
    assert(!clearLostChase(2,false,false));
}
