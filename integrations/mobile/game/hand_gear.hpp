#pragma once
#include "gear_pose.hpp"
#include "baked_beam.hpp"
#include "vendor/json.hpp"
#include <array>

namespace station {
struct GearRetry {
    double next{},delay{.5};
    bool due(double now)const{return now>=next;}
    void checked(double now,bool complete){
        next=now+(complete?4.:delay);
        delay=complete?.5:std::min(12.,delay*2.);
    }
};
class RemoteGear;
class GearSource {
    friend class RemoteGear;
    enum Part { tablet, torch, lens, beam, count };
    struct Template { Ref object; gearpose::Placement grip{}; };
    std::array<Template,count> parts;
    Ref templateRoot,player,item,flashlight,spot,shaderLight,torchRenderer,tabletRenderer;
    unsigned generation{};
    GearRetry retry;
    bool hasLens{};
    Quat beamFromView{};
    void clearRig();
    bool bind();
public:
    void attach(Obj originalPlayerGo);
    void clear();
    GearState sample();
    Obj originalShaderLight() const {return shaderLight.get();}
    nlohmann::json diagnostics() const;
};
class RemoteGear {
    std::array<Ref,GearSource::count> objects;
    Ref light,torchTransform,raisedScreen,loweredScreen;
    int raised{-1};
    std::array<int,GearSource::count> shown{{-1,-1,-1,-1}};
    unsigned generation{};
    float brightness{-1}, avatarScale{};
    BakedBeam surface;
    bool surfacePass{true};
    GearRetry retry;
    void clear();
    bool prepare(GearSource&,Obj leftHand,Obj rightHand);
    void place(GearSource&,Obj leftHand,Obj rightHand);
public:
    ~RemoteGear();
    Obj activeBeam() const {return shown[GearSource::beam]==1 && unity.value<bool>(unity.call(light.get(),"get_isActiveAndEnabled"))?light.get():nullptr;}
    void setSurfacePass(bool enable){surfacePass=enable;if(!enable)surface.hide();}
    void hideSurface(){surface.hide();}
    void update(GearSource&,Obj leftHand,Obj rightHand,Quat look,const GearState&,bool visible,float scale);
    nlohmann::json diagnostics() const;
};
}
