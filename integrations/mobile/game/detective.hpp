#pragma once
#include "pose_playback.hpp"
#include "animation_timing.hpp"
#include "hand_gear.hpp"
#include <memory>
namespace station {
class Detective {
    struct Model;
    std::shared_ptr<Model> model;
    Ref root, transform, plateTransform, mesh, filter, renderer, vertices, normals, plate, label, labelMaterial;
    Ref hands[2];
    RemoteGear gear;
    rig::Frame previousRig{},lastRig{};
    float tabletBlend{},torchBlend{},useBlend{};
    int appearance{-1}, activeClip{-1}, shown{-1},generation{-1};
    ActionClock interaction;
    bool wasDead{};
    double clipStart{},transition{},fallAt{},riseAt{-1000},lastMeshTime{-1000};
    float currentScale{},nameplateY{-1000.f},coverRoll{};
    double coverSampleAt{-1.};
    std::vector<Vec3> blendVertices,blendNormals;
    std::string nickname;
public:
    ~Detective();
    Obj activeBeam() const {return shown==1?gear.activeBeam():nullptr;}
    void setSurfacePass(bool enabled){gear.setSurfacePass(enabled);}
    nlohmann::json gearDiagnostics() const { return gear.diagnostics(); }
    void update(const std::string& directory,int style,const std::string& name,const VisualPose& pose,Quat cameraLook,double time,GearSource& source);
};
}
