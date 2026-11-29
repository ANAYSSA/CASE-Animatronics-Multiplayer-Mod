#include "../pose_playback.hpp"
#include <cassert>
#include <cmath>

using namespace station;

int main() {
    PosePlayback history;
    VisualPose pose{};
    pose.rotation.w=1;
    for(int i=0;i<=6;i++) {
        pose.feet.x=i*.10f;
        pose.rotation.w=i%2 ? -1 : 1;
        history.push(pose,i*.10, 500+i*.10);
        if(i==4){
            auto a=history.sample(500.400);
            auto b=history.sample(500.416);
            auto c=history.sample(500.432);
            assert(b.feet.x>a.feet.x+.01f && c.feet.x>b.feet.x+.01f);
            assert(std::abs(std::abs(b.rotation.w)-1)<.001);
        }
    }
    assert(history.sample(510).feet.x==pose.feet.x);
    pose.generation=1; pose.feet.x=48;
    history.push(pose,.7,500.7);
    assert(history.sample(500.7).feet.x==48);
    pose.feet.x=120; history.push(pose,.8,500.8);
    assert(history.sample(500.8).feet.x==120);
    // A repeated host revision must not shift playback or replay an older generation.
    pose.feet.x=1; history.push(pose,.7,500.81);
    assert(history.sample(500.81).feet.x==120);
}
