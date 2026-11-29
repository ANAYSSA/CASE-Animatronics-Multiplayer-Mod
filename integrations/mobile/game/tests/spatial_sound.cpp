#include "../spatial_audio.hpp"
#include <cassert>
#include <cmath>
using namespace station;
int main() {
    SoundJournal journal;
    SoundCursor client;
    int played=0;
    auto read=[&](double t){client.receive(journal.events,journal.last,t,[&](const StationSound&){++played;});};
    StationSound event{0,1,SoundKind::step,"host","",0,{1,2,3}};
    journal.publish(event); read(1); assert(!played); // Join an existing investigation.
    event.time=1.4; journal.publish(event); event.time=1.8; journal.publish(event);
    read(1.9); read(2.0); assert(played==2); // Intermediate world snapshot was coalesced.
    event.time=2.2; journal.publish(event); read(9); assert(played==2); // Do not replay old footsteps.
    for(int i=0;i<200;i++){event.time=10+i*.01;journal.publish(event);}
    assert(journal.events.size()<=64 && journal.events.back().id==journal.last);
    SoundCursor fresh; fresh.receive(journal.events,journal.last,12,[&](auto&){assert(false);});
    // Only the returning client discards the small pre-reconnect tail.
    SoundCursor listener,other;
    auto initial=journal.last;
    listener.receive(journal.events,initial,12,[](auto&){assert(false);});
    other.receive(journal.events,initial,12,[](auto&){assert(false);});
    event.time=12.05;journal.publish(event);
    listener.reconnect();
    int activePlayed=0,resumedPlayed=0;
    listener.receive(journal.events,journal.last,12.1,[&](auto&){++resumedPlayed;});
    other.receive(journal.events,journal.last,12.1,[&](auto&){++activePlayed;});
    assert(resumedPlayed==0 && activePlayed==1 && journal.last==initial+1);
    event.time=12.3;journal.publish(event);
    listener.receive(journal.events,journal.last,12.3,[&](auto&){++resumedPlayed;});
    other.receive(journal.events,journal.last,12.3,[&](auto&){++activePlayed;});
    assert(resumedPlayed==1 && activePlayed==2);
    std::map<std::string,PlayerSoundInput> operators;
    auto& first=operators["guest"];assert(!first.gearChanges(false,false,false));assert(first.gearChanges(true,false,false)==1);
    assert(!first.step.consume(40,0,1,false));
    assert(!operators["partner"].gearChanges(true,true,false));
    operators.erase("guest");
    auto& resumed=operators["guest"];
    assert(!resumed.gearChanges(false,true,false));assert(!resumed.step.consume(48,0,4,false));
    assert(resumed.gearChanges(true,true,false)==1);assert(resumed.step.consume(49,0,5,false));
    assert(operators["partner"].gearChanges(false,true,false)==1);
    AcousticRoom room{{{{0,1,0},{5,2,4}}}};
    assert(room.contains({4.9f,2,0}) && !room.contains({6,1,0}));
    auto clear=acousticPath({1,1,0},{-2,1,0},24,true,&room,&room);
    auto wall=acousticPath({1,1,0},{-2,1,0},24,false,&room,&room);
    assert(clear.gain>wall.gain && wall.gain>0 && clear.reflection>0 && clear.delay>0);
    assert(acousticPath({100,0,0},{0,0,0},24,true,nullptr,nullptr).gain==0);
    // B9 has two adjoining authored volumes with a 0.2 m seam in the corridor.
    AcousticRoom b9{{{{30.95f,0,12.f},{9.35f,2.2f,5.9f}},{{23.1f,0,21.4f},{1.5f,2.2f,3.3f}}}};
    Vec3 foot{23.1f,-2.18f,18.4f},ear{23.1f,0,16.f};
    assert(b9.contains(foot) && b9.contains(ear));
    auto walls=b9.walls(foot,false);
    assert(walls.first<6.2f && walls.second>24.6f);
    auto multi=acousticPath(foot,ear,24,true,&b9,&b9);
    assert(multi.reflection>0 && multi.delay>=.006f);
    StepInput step; assert(!step.consume(100,0,1,false)); assert(step.consume(101,0,1.2,false));
    assert(!step.consume(101,0,1.4,false)); assert(!step.consume(102,0,1.45,true));
    assert(!step.consume(102,0,1.5,false)); assert(!step.consume(103,1590,1.7,false));
    assert(!step.consume(0,0,2,false)); assert(step.consume(1,0,2.2,false));
}
