#pragma once
#include "scene_api.hpp"
#include <algorithm>
#include <cmath>

namespace station {
struct CoverPose {
    std::string key;
    Vec3 feet{};
    bool inside{};
    float clipTime{},bodyYaw{};
};

// The host serializes accepted entries. One detective can occupy one authored fixture.
class CoverReservations {
    std::map<std::string,std::string> occupants;
public:
    void release(const std::string& actor) {
        for(auto i=occupants.begin();i!=occupants.end();){
            if(i->second==actor)i=occupants.erase(i);else ++i;
        }
    }
    bool admit(const std::string& actor,const std::string& key,bool valid) {
        auto owner=occupants.find(key);
        if(valid && owner!=occupants.end() && owner->second==actor)return true;
        release(actor);
        if(key.empty())return true;
        return valid && occupants.emplace(key,actor).second;
    }
};
struct EnemyClearance { Vec3 position; float reach; };
inline bool safeFromEnemies(Vec3 point,const std::vector<EnemyClearance>& enemies){
    for(const auto& enemy:enemies){
        const float margin=std::max(8.f,enemy.reach+2.4f);
        float dx=point.x-enemy.position.x,dz=point.z-enemy.position.z;
        if(std::abs(point.y-enemy.position.y)<3.5f && dx*dx+dz*dz<margin*margin)return false;
    }
    return true;
}
struct RespawnGrace {
    double until{};
    void start(double now){until=now+5.;}
    bool active(double now)const{return now<until;}
};
inline bool clearLostChase(int state,bool previousTargetEligible,bool hasNewTarget){
    return state==4 && !previousTargetEligible && !hasNewTarget;
}
}
