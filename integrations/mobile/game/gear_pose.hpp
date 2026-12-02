#pragma once
#include "avatar_rig.hpp"
#include <optional>

namespace station::gearpose {
inline GearState sample(bool held,bool tabletHeld,bool zoom,bool nativeLight,bool shaderLight,float intensity,bool sourceActive){
    GearState state;
    state.torchHeld=sourceActive&&held;
    state.tabletHeld=sourceActive&&tabletHeld;
    state.tabletUp=state.tabletHeld&&zoom;
    state.torchOn=state.torchHeld&&(nativeLight||shaderLight)&&std::isfinite(intensity)&&intensity>0&&intensity<=128;
    state.torchIntensity=state.torchOn?intensity:0;
    return state;
}
struct Placement {Vec3 position;Quat rotation;Vec3 scale;};
inline float length(Vec3 v){return std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);}
inline std::optional<rig::Grip> grip(Vec3 wrist,Vec3 middle,Vec3 index,Vec3 little,bool right){
    using namespace rig;
    Vec3 z=sub(middle,wrist);float zl=length(z);
    if(!(zl>.00001f))return {};
    z=mul(z,1/zl);
    Vec3 y=cross(z,right?sub(index,little):sub(little,index));float yl=length(y);
    if(!(yl>.00001f))return {};
    y=mul(y,1/yl);
    Vec3 x=cross(y,z);
    // Stable matrix-to-quaternion even when a pair of axes points backwards.
    float trace=x.x+y.y+z.z;Quat q;
    if(trace>0){float s=2*std::sqrt(trace+1);q={(y.z-z.y)/s,(z.x-x.z)/s,(x.y-y.x)/s,s/4};}
    else if(x.x>y.y&&x.x>z.z){float s=2*std::sqrt(1+x.x-y.y-z.z);q={s/4,(y.x+x.y)/s,(z.x+x.z)/s,(y.z-z.y)/s};}
    else if(y.y>z.z){float s=2*std::sqrt(1+y.y-x.x-z.z);q={(y.x+x.y)/s,s/4,(z.y+y.z)/s,(z.x-x.z)/s};}
    else {float s=2*std::sqrt(1+z.z-x.x-y.y);q={(z.x+x.z)/s,(z.y+y.z)/s,s/4,(x.y-y.x)/s};}
    return rig::Grip{mix(wrist,middle,.68f),q};
}
inline Quat inverseRotation(Quat q){return {-q.x,-q.y,-q.z,q.w};}
inline Quat aimedBody(Quat aim,Quat beamInGrip,Quat bodyInGrip){
    // Preserve the retail mesh-to-light offset, independent of the substitute
    // character's wrist pose. The grip continues to own the physical position.
    return rig::multiply(aim,rig::multiply(inverseRotation(beamInGrip),bodyInGrip));
}
inline Placement relative(const rig::Grip& g,Vec3 position,Quat rotation,Vec3 scale){
    Quat inverse=inverseRotation(g.orientation);
    return {rig::Rotation(inverse).apply(rig::sub(position,g.position)),rig::multiply(inverse,rotation),scale};
}
inline std::optional<Placement> underScale(Vec3 s,Placement p){
    if(!(s.x>.00001f&&s.y>.00001f&&s.z>.00001f))return {};
    p.position={p.position.x/s.x,p.position.y/s.y,p.position.z/s.z};
    p.scale={p.scale.x/s.x,p.scale.y/s.y,p.scale.z/s.z};
    return p;
}
}
