#pragma once
#include "beam_surface.hpp"
#include "vendor/json.hpp"
#include <array>

namespace station {
// The station's .DRL/Diffuse-Baked material has no additional-light pass.
// A receiver mesh samples the first solid surface along the original cone on
// Unity's game thread. Ordinary lit materials continue to use the native spot.
class BakedBeam {
    struct Color32 {uint8_t r{},g{},b{},a{};};
    struct RayHit {
        Vec3 point,normal;uint32_t face{};float distance{};Vec2 uv;int32_t collider{};
    };
    static_assert(sizeof(RayHit)==44);
    Ref object,mesh,material,renderer,vertices,colors,triangles;
    Method raycast{},getCollider{};
    std::map<int32_t,std::string> receivers;
    int targetReceiver{};
    Vec3 targetWorld{};
    float targetWeight{};
    std::array<beam::Hit,beam::points> hits{};
    int cursor{},drawn{},scans{};
    bool active{},scanning{};
    float range{},angle{},intensity{},appliedIntensity{};
    Color color{};
    Vec3 origin{},lastOrigin{};
    Quat rotation{},lastRotation{};
    double nextPreparation{},nextScan{},lastMs{},maxMs{};
    bool prepare(Obj light);
    bool receiver(RayHit&);
    void sample(int i);
    void upload();
public:
    ~BakedBeam();
    void clear();
    void hide();
    void update(Obj light,Quat aim,float power);
    nlohmann::json diagnostics()const;
};
}
