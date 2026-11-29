#include "../life_ticket.hpp"
#include <cassert>
using namespace station;

int main(){
    SeatPresence guest;
    assert(!guest.ready(1) && !guest.ready(0));
    guest.confirm(1);
    assert(guest.ready(1) && !guest.ready(2) && !guest.ready(0));
    LifeTicket life;
    LifeTicket returning;
    returning.dead = true;
    returning.generation = 7;
    assert(!returning.needsPlacement(0));
    assert(returning.request(7));
    assert(returning.needsPlacement(7));
    assert(!returning.needsPlacement(8));
    assert(returning.acknowledge(8));
    assert(returning.needsPlacement(0));
    for(int i=0;i<100;i++){
        assert(!life.request(i)); // a living participant cannot issue a life
        life.dead=true;
        assert(life.request(i) && life.pending && life.dead);
        assert(!life.acknowledge(i)); // stale packet
        assert(!life.request(i+1)); // retries retain the same destination and generation
        assert(life.pending && life.dead);
        assert(life.acknowledge(i+1) && !life.dead && !life.pending);
        assert(!life.acknowledge(i+1));
    }
}
