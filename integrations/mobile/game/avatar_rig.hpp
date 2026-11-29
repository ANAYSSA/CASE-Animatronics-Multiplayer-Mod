#pragma once
#include "gear_state.hpp"
#include <algorithm>
#include <cmath>

namespace station::rig {

inline Vec3 add(Vec3 a, Vec3 b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
inline Vec3 sub(Vec3 a, Vec3 b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
inline Vec3 mul(Vec3 a, float k) { return {a.x*k,a.y*k,a.z*k}; }
inline Vec3 mix(Vec3 a, Vec3 b, float t) { return add(a,mul(sub(b,a),t)); }
inline Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
inline Quat multiply(Quat a, Quat b) {
    return {a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y, a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,
            a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w, a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};
}
inline Quat blend(Quat a, Quat b, float t) {
    float sign=a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w<0 ? -1.f : 1.f;
    float u=1-t; t*=sign;
    Quat q{u*a.x+t*b.x,u*a.y+t*b.y,u*a.z+t*b.z,u*a.w+t*b.w};
    const float len=std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);
    return len>.0001f ? Quat{q.x/len,q.y/len,q.z/len,q.w/len} : a;
}
inline float yaw(Quat q) {
    return std::atan2(2*(q.w*q.y+q.x*q.z),1-2*(q.x*q.x+q.y*q.y));
}
inline float pitch(Quat q) { return std::asin(std::clamp(2*(q.w*q.x-q.y*q.z),-1.f,1.f)); }
inline Quat aroundX(float a) { return {std::sin(a*.5f),0,0,std::cos(a*.5f)}; }
inline Quat aroundY(float a) { return {0,std::sin(a*.5f),0,std::cos(a*.5f)}; }

// Precompute rotation coefficients once per pose. The mesh loop only needs Rv-v.
struct Rotation {
    Vec3 col[3];
    explicit Rotation(Quat q = {}) {
        col[0]={-2*(q.y*q.y+q.z*q.z),2*(q.x*q.y+q.w*q.z),2*(q.x*q.z-q.w*q.y)};
        col[1]={2*(q.x*q.y-q.w*q.z),-2*(q.x*q.x+q.z*q.z),2*(q.y*q.z+q.w*q.x)};
        col[2]={2*(q.x*q.z+q.w*q.y),2*(q.y*q.z-q.w*q.x),-2*(q.x*q.x+q.y*q.y)};
    }
    Vec3 delta(Vec3 v) const { return add(add(mul(col[0],v.x),mul(col[1],v.y)),mul(col[2],v.z)); }
    Vec3 apply(Vec3 v) const { return add(v,delta(v)); }
};

struct Grip { Vec3 position; Quat orientation; };
struct Frame { Vec3 neck, shoulder[2], elbow[2]; Grip hand[2]; };
struct Weights { uint8_t head,left,right,leftElbow,rightElbow; };
static_assert(sizeof(Weights)==5 && sizeof(Frame)==29*sizeof(float));

inline Frame between(const Frame& a,const Frame& b,float t) {
    Frame out;
    out.neck=mix(a.neck,b.neck,t);
    for(int i=0;i<2;++i){
        out.shoulder[i]=mix(a.shoulder[i],b.shoulder[i],t);
        out.elbow[i]=mix(a.elbow[i],b.elbow[i],t);
        out.hand[i]={mix(a.hand[i].position,b.hand[i].position,t),
                     blend(a.hand[i].orientation,b.hand[i].orientation,t)};
    }
    return out;
}

struct Arm {
    Quat shoulderQ, elbowQ;
    Rotation shoulder, elbow;
    Arm(float raise=0,float bend=0,float turn=0):
        shoulderQ(multiply(aroundY(turn),aroundX(raise))),elbowQ(aroundX(bend)),
        shoulder(shoulderQ),elbow(elbowQ) {}
    Vec3 delta(Vec3 v, Vec3 s, Vec3 e, float upperWeight,float elbowWeight) const {
        Vec3 d=mul(shoulder.delta(sub(v,s)),upperWeight);
        if(elbowWeight>0) d=add(d,mul(shoulder.apply(elbow.delta(sub(v,e))),elbowWeight));
        return d;
    }
    Grip socket(const Frame& f,int i) const {
        const auto &grip=f.hand[i];
        return {add(grip.position,delta(grip.position,f.shoulder[i],f.elbow[i],1,1)),
                multiply(multiply(shoulderQ,elbowQ),grip.orientation)};
    }
};

struct UpperBody {
    Rotation head;
    Arm arms[2];
    UpperBody(float yawOffset,float cameraPitch,float tablet,float torch,float use,bool alive):
        head(alive ? multiply(aroundY(std::clamp(yawOffset,-1.f,1.f)),
                             aroundX(std::clamp(cameraPitch,-.85f,.85f))) : Quat{}),
        arms{Arm(-.72f*tablet,-.85f*tablet,.21f*tablet),
             Arm(-.65f*torch-.46f*use+.24f*cameraPitch*torch,-.78f*torch-.52f*use,-.12f*use)} {}
    Vec3 deform(Vec3 v,const Weights& w,const Frame& f,bool normal) const {
        Vec3 out=v;
        if(w.head)out=add(out,mul(head.delta(normal?v:sub(v,f.neck)),w.head/255.f));
        if(w.left)out=add(out,arms[0].delta(v,normal?Vec3{}:f.shoulder[0],normal?Vec3{}:f.elbow[0],w.left/255.f,w.leftElbow/255.f));
        if(w.right)out=add(out,arms[1].delta(v,normal?Vec3{}:f.shoulder[1],normal?Vec3{}:f.elbow[1],w.right/255.f,w.rightElbow/255.f));
        return out;
    }
};
}
