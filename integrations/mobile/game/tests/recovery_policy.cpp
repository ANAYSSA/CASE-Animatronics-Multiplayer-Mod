#include "../recovery_policy.hpp"
#include <cassert>
using namespace station;
int main(){
    Vec3 office{0,8,3},entrance{20,-1,-4};
    assert(expectedPlacement({1.1f,9,4.1f},office,entrance));
    assert(expectedPlacement({21.1f,1.5f,-4},office,entrance));
    assert(!expectedPlacement({0,1,3},office,entrance));
    assert(!expectedPlacement({5000,8,3},office,entrance));
    assert(!expectedPlacement({20,-1,0},office,entrance));
    std::vector<std::string> consumed{"", "", "Electrical"};
    assert(resolveStory(consumed,"OpenDoor",2)==2);
    assert(resolveStory(consumed,"Electrical",2)==3);
    assert(resolveStory(consumed,"Other",3)==-1);
    assert(resolveStory(consumed,"Other",99)==-1);
    StoryRecovery recover;
    assert(!recover.due(5,3,10));
    assert(recover.due(5,3,11));
    recover.attempt(false,11);
    assert(!recover.due(5,3,11.1));
    assert(recover.due(5,3,12));
    recover.attempt(true,12);
    assert(!recover.due(5,3,14));
    assert(!recover.due(3,3,15));
    assert(!recover.due(5,3,16));
    assert(recover.due(5,3,17));
    recover.attempt(true,17);
    assert(!recover.due(5,2,18));
    assert(recover.due(5,2,19));
}
