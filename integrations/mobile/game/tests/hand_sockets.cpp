#include "../avatar_rig.hpp"
#include "../pose_playback.hpp"
#include <cassert>
#include <cmath>
using namespace station;

int main(){
    rig::Frame frame;
    frame.shoulder[1]={.2f,1.45f,0}; frame.elbow[1]={.2f,1.15f,.02f};
    frame.hand[1].position={.2f,.91f,.08f};
    rig::UpperBody pose(.4f,-.3f,0,1,0,true);
    rig::Weights rightHand{0,0,255,0,255};
    auto meshPalm=pose.deform(frame.hand[1].position,rightHand,frame,false);
    auto propGrip=pose.arms[1].socket(frame,1);
    assert(distanceSquared(meshPalm,propGrip.position)<1e-8f);
    assert(propGrip.position.z>frame.hand[1].position.z+.25f);
    assert(distanceSquared(pose.deform({0,0,0},{},frame,false),{})==0);
    rig::UpperBody resting(.5f,.5f,0,0,0,false);
    assert(distanceSquared(resting.deform({1,1,1},{255,0,0,0,0},frame,false),{1,1,1})<1e-8f);
    PosePlayback playback;VisualPose a,b;
    a.gear.torchHeld=a.gear.torchOn=a.gear.hasBeamAim=true;
    a.bodyYaw=3.08f;a.gear.torchIntensity=2;
    b=a;b.bodyYaw=-3.08f;b.gear.torchIntensity=4;b.gear.beamRotation=rig::aroundY(.8f);
    playback.push(a,1,5);playback.push(b,1.2,5.2);
    auto between=playback.sample(5.25);
    assert(std::abs(between.gear.torchIntensity-3)<.02f);
    assert(std::abs(rig::yaw(between.gear.beamRotation)-.4f)<.02f);
    assert(std::abs(std::abs(between.bodyYaw)-3.14159f)<.02f);
    b.gear.torchOn=false;playback.push(b,1.4,5.4);
    assert(!playback.sample(5.6).gear.torchOn);
}
