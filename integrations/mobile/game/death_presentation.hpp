#pragma once
#include <algorithm>
#include <cmath>
#include <string>

namespace station {
struct DeathPresentationClock {
    double end{-1};
    void reset(){end=-1;}
    void causePending(double now){if(end<0)end=now+.75;}
    void start(double now,float duration){
        end=now+(std::isfinite(duration)&&duration>0?std::clamp(duration,.1f,10.f):.75f);
    }
    bool menuReady(double now)const{return end>=0&&now>=end;}
};
enum class ReturnCamera { currentPlayerRig, lastPlayerRig, authoredPlayerRig };
inline ReturnCamera returnCamera(bool currentIsPlayer,bool previousIsPlayer){
    if(currentIsPlayer)return ReturnCamera::currentPlayerRig;
    return previousIsPlayer?ReturnCamera::lastPlayerRig:ReturnCamera::authoredPlayerRig;
}
// In the original Animatronic coroutine offset and parenting are independent.
// The Owl writes both offsets inside its camera-parenting branch.
inline bool screamerOffsets(bool owl,bool parenting,bool authoredOffset){
    return owl?parenting:authoredOffset;
}
inline bool safeAttackEye(float heightFromEnemyFeet,float standingHeight,float toEnemy){
    return std::isfinite(heightFromEnemyFeet)&&heightFromEnemyFeet>=.18f&&
           heightFromEnemyFeet<=standingHeight*2&&toEnemy<=standingHeight*2;
}
inline const char* screamerState(const std::string& parameter){
    if(parameter=="Scream")return "Base Layer.Locomotion.Scream";
    if(parameter=="Scream2")return "Base Layer.Locomotion.Scream2";
    if(parameter=="ScreamWardrobe2")return "Base Layer.Locomotion.fnaf_panda_to_screamer_wardrobe";
    if(parameter=="ScreamWardrobe3")return "Base Layer.Locomotion.fnaf_panda_to_screamer_wardrobe2";
    return nullptr;
}
}
