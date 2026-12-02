#include "../hand_gear.hpp"
#include <cassert>
using namespace station;

static bool close(float a,float b){return std::abs(a-b)<.0001f;}
int main(){
    GearRetry retry;
    assert(retry.due(0));
    retry.checked(0,false);
    assert(!retry.due(.1) && retry.due(1));
    retry.checked(1,false);
    assert(!retry.due(1.3) && retry.due(3));
    for(int n=0;n<100;++n)retry.checked(10,false);
    assert(!retry.due(11) && retry.due(23));
    retry.checked(23,true);
    assert(!retry.due(24) && retry.due(27));
    using namespace gearpose;
    assert(!sample(false,true,false,true,true,1,true).torchOn);
    assert(!sample(true,true,false,false,false,1,true).torchOn);
    assert(!sample(true,true,true,true,false,0,true).torchOn);
    assert(!sample(true,true,true,true,false,NAN,true).torchOn);
    // Original mobile Light component is disabled while its projector shader lights the station.
    auto gear=sample(true,true,false,false,true,.37f,true);
    assert(gear.torchHeld && gear.torchOn && gear.tabletHeld && !gear.tabletUp && close(gear.torchIntensity,.37f));
    gear=sample(false,true,true,false,false,9,true);
    assert(gear.tabletUp && gear.tabletHeld && !gear.torchHeld && !gear.torchOn && gear.torchIntensity==0);
    gear=sample(true,false,true,true,false,.37f,true);
    assert(gear.torchOn && !gear.tabletHeld && !gear.tabletUp);
    auto right=grip({0,0,0},{0,0,1},{1,0,1},{-1,0,1},true);
    auto left=grip({0,0,0},{0,0,1},{-1,0,1},{1,0,1},false);
    assert(right && left && close(right->orientation.w,1) && close(left->orientation.w,1));
    assert(close(right->position.z,.68f));
    assert(!grip({},{},{1,0,0},{-1,0,0},true));
    auto q=rig::aroundY(1.2f);
    const rig::Rotation rot(q);
    Vec3 offset{.12f,.13f,-.15f}, origin{3,2,1};
    auto turn=[&](Vec3 p){return rig::add(origin,rot.apply(p));};
    auto rotated=grip(turn({}),turn({0,0,1}),turn({1,0,1}),turn({-1,0,1}),true);
    auto rel=relative(*rotated,turn(rig::add(right->position,offset)),q,{1,2,3});
    assert(close(rel.position.x,offset.x) && close(rel.position.y,offset.y) && close(rel.position.z,offset.z));
    assert(close(std::abs(rel.rotation.w),1));
    auto local=underScale({2,2,2},rel);assert(local && close(local->scale.z,1.5f) && close(local->position.x,.06f));
    assert(!underScale({0,1,1},rel));
    // Fingers on the remote cast point forward. The retail hand wraps around
    // a perpendicular barrel. Two independently animated grips must still aim
    // the physical torch down the original beam when their wrist rolls differ.
    auto beamInSourceGrip=rig::aroundX(1.23f);
    auto bodyInSourceGrip=rig::multiply(beamInSourceGrip,rig::aroundX(-1.57f));
    auto beamAim=rig::multiply(rig::aroundY(-2.4f),rig::aroundX(.42f));
    auto bodyAim=aimedBody(beamAim,beamInSourceGrip,bodyInSourceGrip);
    auto barrel=rig::Rotation(bodyAim).apply({0,-1,0});
    auto optical=rig::Rotation(beamAim).apply({0,0,1});
    assert(length(rig::sub(barrel,optical))<.001f);
}
