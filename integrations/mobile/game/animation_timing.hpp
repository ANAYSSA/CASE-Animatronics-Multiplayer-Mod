#pragma once
#include <limits>

namespace station {
struct ActionClock {
    double start{-std::numeric_limits<double>::infinity()};
    int generation{-1},sequence{-1};
    bool observe(int nextGeneration,int nextSequence,double now){
        bool edge=generation==nextGeneration && sequence>=0 && sequence!=nextSequence;
        if(generation!=nextGeneration)start=-std::numeric_limits<double>::infinity();
        if(edge)start=now;
        sequence=nextSequence;generation=nextGeneration;
        return edge;
    }
    bool active(double now,double duration) const{return now-start<duration;}
};
inline float nicknameHeight(float crown,float modelScale){return crown+.16f/modelScale;}
}
