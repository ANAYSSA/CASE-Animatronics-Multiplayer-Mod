#pragma once
#include "scene_api.hpp"
#include "avatar_rig.hpp"
#include <cmath>
#include <deque>

namespace station {

struct VisualPose {
    Vec3 feet{};
    Quat rotation{};
    float height{2.4f};
    int generation{},gesture{};
    bool moving{}, running{}, hidden{}, dead{}, underTable{};
    float bodyYaw{};
    GearState gear;
};

inline float distanceSquared(Vec3 a, Vec3 b) {
    float x=a.x-b.x, y=a.y-b.y, z=a.z-b.z;
    return x*x+y*y+z*z;
}

// Samples use the authority's monotonic clock. A short presentation delay supplies
// two real observations for render frames between packets. Never extrapolate into walls.
class PosePlayback {
    struct Sample { double stamp; VisualPose pose; };
    std::deque<Sample> samples;
    double clockOffset{};
public:
    void push(const VisualPose& pose,double stamp,double received) {
        if(!samples.empty() && stamp<=samples.back().stamp) return;
        if(!samples.empty()){
            const auto& last=samples.back();
            if(last.pose.generation!=pose.generation || last.pose.hidden!=pose.hidden ||
               last.pose.dead!=pose.dead || stamp-last.stamp>1 || distanceSquared(last.pose.feet,pose.feet)>16)
                samples.clear();
        }
        const double offset=received-stamp;
        // A less delayed arrival gives a better clock-offset estimate immediately.
        clockOffset=samples.empty() ? offset : std::min(offset,clockOffset+.001);
        samples.push_back({stamp,pose});
        if(samples.size()>12)samples.pop_front();
    }
    VisualPose sample(double now) const {
        if(samples.empty())return {};
        const double at=now-clockOffset-.15;
        if(at<=samples.front().stamp)return samples.front().pose;
        for(size_t i=1;i<samples.size();++i){
            const auto& a=samples[i-1]; const auto& b=samples[i];
            if(at>b.stamp)continue;
            float t=static_cast<float>((at-a.stamp)/(b.stamp-a.stamp));
            auto blend=[t](float x,float y){return x+(y-x)*t;};
            VisualPose v=t<.5f?a.pose:b.pose;
            v.feet={blend(a.pose.feet.x,b.pose.feet.x),blend(a.pose.feet.y,b.pose.feet.y),blend(a.pose.feet.z,b.pose.feet.z)};
            v.height=blend(a.pose.height,b.pose.height);
            v.bodyYaw=a.pose.bodyYaw+t*std::remainder(b.pose.bodyYaw-a.pose.bodyYaw,6.2831853f);
            if(a.pose.gear.torchOn && b.pose.gear.torchOn){
                v.gear.torchIntensity=blend(a.pose.gear.torchIntensity,b.pose.gear.torchIntensity);
                if(a.pose.gear.hasBeamAim && b.pose.gear.hasBeamAim)
                    v.gear.beamRotation=rig::blend(a.pose.gear.beamRotation,b.pose.gear.beamRotation,t);
            }
            auto p=a.pose.rotation,q=b.pose.rotation;
            float sign=(p.x*q.x+p.y*q.y+p.z*q.z+p.w*q.w<0) ? -1.f : 1.f;
            Quat mixed{blend(p.x,sign*q.x),blend(p.y,sign*q.y),blend(p.z,sign*q.z),blend(p.w,sign*q.w)};
            float length=std::sqrt(mixed.x*mixed.x+mixed.y*mixed.y+mixed.z*mixed.z+mixed.w*mixed.w);
            if(length>.0001f)v.rotation={mixed.x/length,mixed.y/length,mixed.z/length,mixed.w/length};
            return v;
        }
        return samples.back().pose;
    }
};
}
