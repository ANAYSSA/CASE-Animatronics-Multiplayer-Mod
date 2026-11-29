#pragma once
#include "avatar_rig.hpp"
#include <cmath>

namespace station::beam {
constexpr int side=9, points=side*side, indices=(side-1)*(side-1)*6;
struct Hit { Vec3 point,normal;int id{}; };
inline float dot(Vec3 a,Vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline Vec3 ray(int x,int y,float tangent,Quat q){
    Vec3 dir{(2.f*x/(side-1)-1)*tangent,(2.f*y/(side-1)-1)*tangent,1};
    return rig::Rotation(q).apply(rig::mul(dir,1/std::sqrt(dot(dir,dir))));
}
inline bool surface(const Hit& a,const Hit& b,const Hit& c){
    if(!a.id||a.id!=b.id||a.id!=c.id)return false;
    // Rooms can share a single collider across both sides of a door. Adjacent
    // probes must describe the same receiver plane before they can share a triangle.
    const auto coplanar=[](const Hit& u,const Hit& v){
        return dot(u.normal,v.normal)>.97f && std::abs(dot(rig::sub(u.point,v.point),u.normal))<.035f;
    };
    return coplanar(a,b)&&coplanar(b,c)&&coplanar(c,a);
}
struct SurfaceBounds { Vec3 centre,extents; };
// Unity's Bounds stores half sizes. Unused grid vertices are outside the lit room.
inline SurfaceBounds surfaceBounds(Vec3 low,Vec3 high){
    auto half=rig::mul(rig::sub(high,low),.5f);
    return {rig::mul(rig::add(high,low),.5f),{half.x+.01f,half.y+.01f,half.z+.01f}};
}
inline bool thinSlab(Vec3 size){
    float dims[]={std::abs(size.x),std::abs(size.y),std::abs(size.z)};
    std::sort(dims,dims+3);
    return dims[0]>0&&dims[0]<=dims[1]*.20f;
}
inline float falloff(float distance,float range,float incidence){
    float radial=std::clamp(1-distance/range,0.f,1.f);
    return radial*radial*std::clamp(incidence,0.f,1.f);
}
}
