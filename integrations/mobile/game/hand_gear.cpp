#include "hand_gear.hpp"
#include <cmath>
#include <chrono>

namespace station {
namespace {
double gearTime(){using namespace std::chrono;return duration<double>(steady_clock::now().time_since_epoch()).count();}
Obj child(Obj parent,const char* name){return unity.call(parent,"Find","System.String",{unity.string_new(name)});}
bool flag(Obj obj,const char* name){return unity.value<bool>(unity.call(obj,name));}
bool rendered(Obj renderer){return renderer&&flag(renderer,"get_enabled")&&flag(unity.go(renderer),"get_activeInHierarchy");}
Vec3 position(Obj t){return unity.value<Vec3>(unity.call(t,"get_position"));}
std::optional<rig::Grip> sourceGrip(Obj hand,bool right){
    Obj middle=child(hand,right?"middle1_r":"middle1_l"), index=child(hand,right?"index1_r":"index1_l"), little=child(hand,right?"pinky1_r":"pinky1_l");
    if(!middle||!index||!little)return {};
    return gearpose::grip(position(hand),position(middle),position(index),position(little),right);
}
std::vector<std::pair<Obj,std::string>> components(Obj obj){
    auto& u=unity;bool no=false,yes=true;
    Obj list=u.call(obj,"GetComponentsInternal","System.Type,System.Boolean,System.Boolean,System.Boolean,System.Boolean,System.Object",
                    {u.type(u.core("Component")),&no,&no,&yes,&no,nullptr});
    std::vector<std::pair<Obj,std::string>> result;
    if(list)for(uintptr_t i=0;i<u.array_length(list);++i){
        Obj part=u.elements<Obj>(list)[i];
        result.emplace_back(part,part?u.class_get_name(u.object_get_class(part)):"MissingScript");
    }
    return result;
}
int children(Obj t){return unity.value<int>(unity.call(t,"get_childCount"),-1);}
bool originalTree(Obj go,bool spot,bool screen){
    // Only the supplied station's mesh leaves, tablet face panels, or single Light leaf
    // may be copied. Reject extra runtime components or a changed game hierarchy.
    auto parts=components(go);std::set<std::string> names;
    for(const auto& part:parts)names.insert(part.second);
    std::set<std::string> expected={"Transform","MeshFilter","MeshRenderer"};
    if(spot)expected={"Transform","Light","PlayerFlashlight","FlashLightParams","AudioSource"};
    if(names!=expected||names.size()!=parts.size())return false;
    Obj t=unity.transform(go);int n=children(t);
    if(!screen)return n==0;
    if(n!=4)return false;
    for(const char* name:{"display","display_disable","display_low_battary","display_no_signal"}){
        Obj display=child(t,name);
        if(!display||!originalTree(unity.go(display),false,false))return false;
    }
    return true;
}
Obj cloneUnder(Obj obj,Obj parent){
    bool world=false;
    return unity.stat(unity.core("Object"),"Instantiate","UnityEngine.Object,UnityEngine.Transform,System.Boolean",{obj,parent,&world});
}
Obj prepareTemplate(Obj go,Obj staging,bool spot,bool screen){
    auto& u=unity;
    if(!go||!originalTree(go,spot,screen))return nullptr;
    // No fallback to Instantiate(Object): awake/enable callbacks must never run.
    Obj copy=cloneUnder(go,staging);if(!copy)return nullptr;
    if(flag(copy,"get_activeInHierarchy")){u.active(copy,false);u.destroy(copy);return nullptr;}
    u.active(copy,false);
    int layer=0;
    u.call(copy,"set_layer","System.Int32",{&layer});
    if(spot){
        for(auto [component,name]:components(copy))
            if(name!="Transform"&&name!="Light")
                u.stat(u.core("Object"),"DestroyImmediate","UnityEngine.Object",{component});
        auto remaining=components(copy);
        if(remaining.size()!=2||!u.component(copy,u.core("Light"))){
            u.destroy(copy);return nullptr;
        }
    }
    if(screen){
        auto t=u.transform(copy);
        // The live display references the operator's CCTV RenderTexture. Retain
        // only the stock off face and the static, textured NO SIGNAL face.
        for(const char* name:{"display","display_low_battary"}){
            auto face=child(t,name);
            u.stat(u.core("Object"),"DestroyImmediate","UnityEngine.Object",{u.go(face)});
        }
        auto off=u.go(child(t,"display_disable")),raised=u.go(child(t,"display_no_signal"));
        if(children(t)!=2||!off||!raised){u.destroy(copy);return nullptr;}
        bool enabled=true;
        for(auto face:{off,raised}){
            u.call(face,"set_layer","System.Int32",{&layer});
            u.call(u.component(face,u.core("MeshRenderer")),"set_enabled","System.Boolean",{&enabled});
        }
        u.active(off,true);u.active(raised,false);
    }
    return copy;
}
nlohmann::json coordinates(Vec3 p){
    // Quantize diagnostic coordinates to millimetres to keep device logs compact.
    auto mm=[](float x){return std::round(x*1000.f)/1000.f;};
    return {mm(p.x),mm(p.y),mm(p.z)};
}
nlohmann::json measureProp(Obj object,Obj camera,Vec3 center,Vec3 extents){
    auto& u=unity;
    if(!u.alive(object))return nullptr;
    auto t=u.transform(object),r=u.component(object,u.core("MeshRenderer"));
    auto world=[&](Vec3 local){return u.value<Vec3>(u.call(t,"TransformPoint","UnityEngine.Vector3",{&local}));};
    auto at=world(center),palm=position(u.call(t,"get_parent"));
    struct Bounds {Vec3 center,extents;};
    auto bounds=u.value<Bounds>(u.call(r,"get_bounds"));
    Vec3 size{},lo{INFINITY,INFINITY,INFINITY},hi{-INFINITY,-INFINITY,-INFINITY};
    const Vec3 axes[]={{extents.x,0,0},{0,extents.y,0},{0,0,extents.z}};
    size={2*gearpose::length(rig::sub(world(rig::add(center,axes[0])),at)),
          2*gearpose::length(rig::sub(world(rig::add(center,axes[1])),at)),
          2*gearpose::length(rig::sub(world(rig::add(center,axes[2])),at))};
    bool allInFront=bool(camera);
    if(camera)for(int i=0;i<8;++i){
        auto corner=world(rig::add(center,{i&1?extents.x:-extents.x,i&2?extents.y:-extents.y,i&4?extents.z:-extents.z}));
        auto screen=u.value<Vec3>(u.call(camera,"WorldToScreenPoint","UnityEngine.Vector3",{&corner}));
        if(!(screen.z>0&&std::abs(screen.x)<1e7f&&std::abs(screen.y)<1e7f)){allInFront=false;break;}
        lo.x=std::min(lo.x,screen.x);lo.y=std::min(lo.y,screen.y);
        hi.x=std::max(hi.x,screen.x);hi.y=std::max(hi.y,screen.y);
    }
    auto mat=u.call(r,"get_sharedMaterial");
    nlohmann::json info={{"renderer",rendered(r)},{"at",coordinates(at)},{"palmDelta",coordinates(rig::sub(at,palm))},
                         {"size",coordinates(size)},{"boundsCenter",coordinates(bounds.center)},
                         {"boundsExtents",coordinates(bounds.extents)},{"mat",u.text(u.call(mat,"get_name"))},
                         {"tex",u.text(u.call(u.call(mat,"get_mainTexture"),"get_name"))}};
    if(allInFront)info["screen"]={int(std::floor(lo.x)),int(std::floor(lo.y)),int(std::ceil(hi.x)),int(std::ceil(hi.y))};
    return info;
}
}
void GearSource::clearRig(){
    if(unity.loaded)unity.destroy(templateRoot.get());templateRoot.reset();
    for(auto& part:parts)part.object.reset();
    item.reset();flashlight.reset();spot.reset();shaderLight.reset();torchRenderer.reset();tabletRenderer.reset();
    hasLens=false;beamFromView={};++generation;
}
void GearSource::clear(){clearRig();player.reset();retry={};}
void GearSource::attach(Obj originalPlayerGo){
    clear();player.reset(originalPlayerGo);retry.checked(gearTime(),bind());
}
bool GearSource::bind(){
    auto& u=unity;if(!player.get())return false;
    auto cam=u.call(u.component(player.get(),u.game("PlayerHandler")),"get_PlayerCamera");
    auto computer=child(u.transform(cam),"FirstPersonItemCamera/ItemsRoot/Computer");
    auto tabletItem=u.component(u.go(computer),u.game("PlayerItemTablet"));
    auto controller=u.field(tabletItem,"FlashLight"),light=u.field(controller,"Spot");
    if(item.id && (!u.alive(item.get()) || !u.alive(spot.get()) ||
       (tabletItem && item.get()!=tabletItem) || (light && spot.get()!=light)))clearRig();
    if(!tabletItem||!light)return false;
    auto glow=u.field(controller,"GlowMesh");
    // Both supported mobile rigs omit the optional lens. Missing authored geometry
    // must not keep an otherwise complete station or every remote body in repair mode.
    hasLens=u.alive(glow);
    auto complete=[&]{
        return u.alive(parts[tablet].object.get())&&u.alive(parts[torch].object.get())&&u.alive(parts[beam].object.get())&&
               (!hasLens||u.alive(parts[lens].object.get()))&&u.alive(torchRenderer.get())&&
               u.alive(tabletRenderer.get())&&u.alive(shaderLight.get());
    };
    if(item.get()==tabletItem && complete())return true;
    Obj left=child(computer,"Player_Hands_left/group2/upperarm_l/lowerarm1_l/lowerarm2_l/lowerarm3_l/hand_l");
    Obj right=child(computer,"Player_Hands_right/group2/upperarm_r/lowerarm1_r/lowerarm2_r/lowerarm3_r/hand_r");
    auto leftGrip=sourceGrip(left,false),rightGrip=sourceGrip(right,true);
    if(!leftGrip||!rightGrip)return false;
    Obj tabletT=child(left,"tablet"),stock=child(right,"SurvivalGear_Flashlight_001"),cylinder=child(right,"pCylinder1");
    // The active first-person proxy is untextured and entirely black. The same
    // original hand rig supplies the full Flashlight mesh with Atlas_Props_2 at
    // the same grip. Observe the local proxy and render the textured donor.
    Obj displayedTorch=flag(u.go(stock),"get_activeSelf")?stock:cylinder;
    if(u.go(light)!=u.go(child(right,"mem_Flashlight_Prefab/Spotlight"))||!stock||!displayedTorch||!tabletT)return false;
    auto staging=templateRoot.get();
    if(!u.alive(staging)){
        staging=u.create("CASE dormant station gear");if(!staging)return false;
        u.active(staging,false);templateRoot.reset(staging);
    }
    Obj sources[count]={tabletT,stock,u.transform(glow),u.transform(light)};
    for(int i=0;i<count;i++){
        if(u.alive(parts[i].object.get()))continue;
        Obj t=sources[i];if(!t)continue;
        auto copy=prepareTemplate(u.go(t),u.transform(staging),i==beam,i==tablet);
        if(!copy){u.note(std::string("CASE gear asset rejected: ")+u.text(u.call(t,"get_name")));continue;}
        parts[i].object.reset(copy);
        parts[i].grip=gearpose::relative(i==tablet?*leftGrip:*rightGrip,position(t),
                           u.value<Quat>(u.call(t,"get_rotation")),u.value<Vec3>(u.call(t,"get_lossyScale")));
    }
    auto view=u.value<Quat>(u.call(u.transform(cam),"get_rotation"));
    auto originalAim=u.value<Quat>(u.call(u.transform(light),"get_rotation"));
    beamFromView=rig::multiply(gearpose::inverseRotation(view),originalAim);
    item.reset(tabletItem);flashlight.reset(controller);spot.reset(light);
    auto params=u.component(u.go(light),u.cls("Assembly-CSharp.dll","Shaders","FlashLightParams"));
    // SetFlashLight resolves its own SourceLight on its first activation.
    shaderLight.reset(params);
    torchRenderer.reset(u.component(u.go(displayedTorch),u.core("MeshRenderer")));
    tabletRenderer.reset(u.component(u.go(tabletT),u.core("MeshRenderer")));
    bool ready=complete();
    if(ready)u.note("CASE original tablet, torch and cookie light prepared");
    return ready;
}
GearState GearSource::sample(){
    auto time=gearTime();
    if(retry.due(time))retry.checked(time,bind());
    auto& u=unity;auto i=item.get(),s=spot.get();
    if(!u.alive(i)||!u.alive(s))return {};
    const bool right=u.value<bool>(u.field(i,"RightItemWielded"))&&rendered(torchRenderer.get());
    const bool left=u.value<bool>(u.field(i,"LeftItemWielded"))&&rendered(tabletRenderer.get());
    // CASE mobile drives the station's baked shaders with the FlashLightParams
    // behaviour even when Unity's realtime Light component is disabled.
    auto result=gearpose::sample(right,left,flag(i,"get_ZoomIn"),flag(s,"get_isActiveAndEnabled"),
                                 flag(shaderLight.get(),"get_isActiveAndEnabled")&&u.field(shaderLight.get(),"SourceLight")==s,
                                 u.value<float>(u.call(s,"get_intensity")),flag(i,"get_isActiveAndEnabled"));
    result.torchSwitch=flag(flashlight.get(),"IsActive");
    if(result.torchOn){
        auto rotation=u.call(u.transform(s),"get_rotation");
        if(rotation){result.hasBeamAim=true;result.beamRotation=u.value<Quat>(rotation);}
    }
    return result;
}
nlohmann::json GearSource::diagnostics()const{
    auto& u=unity;auto i=item.get(),s=spot.get();
    return {{"bound",bool(i)},{"rightWielded",u.value<bool>(u.field(i,"RightItemWielded"))},
            {"leftWielded",u.value<bool>(u.field(i,"LeftItemWielded"))},{"zoomIn",flag(i,"get_ZoomIn")},
            {"switchOn",flag(flashlight.get(),"IsActive")},{"spotGameObject",flag(u.go(s),"get_activeInHierarchy")},
            {"nativeLight",flag(s,"get_isActiveAndEnabled")},{"shaderSourceMatches",s&&u.field(shaderLight.get(),"SourceLight")==s},{"shaderLight",flag(shaderLight.get(),"get_isActiveAndEnabled")},
            {"intensity",u.value<float>(u.call(s,"get_intensity"))}};
}
RemoteGear::~RemoteGear(){clear();}
void RemoteGear::clear(){
    surface.clear();
    for(auto& ref:objects){if(unity.loaded)unity.destroy(ref.get());ref.reset();}
    light.reset();torchTransform.reset();raisedScreen.reset();loweredScreen.reset();raised=-1;shown.fill(-1);brightness=-1;
}
bool RemoteGear::prepare(GearSource& source,Obj left,Obj right){
    auto& u=unity;bool complete=true;
    for(int i=0;i<GearSource::count;i++){
        if(u.alive(objects[i].get()) && (i!=GearSource::beam || u.alive(light.get())))continue;
        if(objects[i].id){u.destroy(objects[i].get());objects[i].reset();}
        if(i==GearSource::beam){light.reset();brightness=-1;surface.clear();}
        auto obj=source.parts[i].object.get();if(!u.alive(obj)){if(i!=GearSource::lens||source.hasLens)complete=false;continue;}
        Obj socket=i==GearSource::tablet?left:right;
        auto copy=cloneUnder(obj,socket);if(!copy){complete=false;continue;}
        Obj component=u.component(copy,u.core(i==GearSource::beam?"Light":"MeshRenderer"));
        if(!component){u.destroy(copy);complete=false;continue;}
        objects[i].reset(copy);shown[i]=-1;avatarScale=0;
        if(i==GearSource::tablet){
            raised=-1;auto t=u.transform(copy);
            raisedScreen.reset(u.go(child(t,"display_no_signal")));
            loweredScreen.reset(u.go(child(t,"display_disable")));
        }
        if(i==GearSource::beam)light.reset(component);
        if(i==GearSource::torch)torchTransform.reset(u.transform(copy));
        // The donated template can come from an inactive item.
        bool enabled=true;u.call(component,"set_enabled","System.Boolean",{&enabled});
    }
    return complete;
}
void RemoteGear::place(GearSource& source,Obj left,Obj right){
    auto& u=unity;
    Vec3 scales[]={u.value<Vec3>(u.call(left,"get_lossyScale")),u.value<Vec3>(u.call(right,"get_lossyScale"))};
    for(int i=0;i<GearSource::count;++i){
        if(!objects[i].id)continue;
        auto placement=gearpose::underScale(scales[i==GearSource::tablet?0:1],source.parts[i].grip);
        if(!placement)continue;
        auto t=u.transform(objects[i].get());
        u.call(t,"set_localPosition","UnityEngine.Vector3",{&placement->position});
        u.call(t,"set_localRotation","UnityEngine.Quaternion",{&placement->rotation});
        u.call(t,"set_localScale","UnityEngine.Vector3",{&placement->scale});
    }
}
void RemoteGear::update(GearSource& source,Obj left,Obj right,Quat look,const GearState& gear,bool visible,float scale){
    if(source.generation!=generation){
        clear();retry={};generation=source.generation;avatarScale=0;
    }
    const auto time=gearTime();
    if(left&&right&&retry.due(time))retry.checked(time,prepare(source,left,right));
    if(std::abs(scale-avatarScale)>.005f){
        place(source,left,right);avatarScale=scale;
    }
    auto& u=unity;const bool lightOn=visible&&gear.torchHeld&&gear.torchOn&&gear.torchIntensity>0;
    const bool desired[]={visible&&gear.tabletHeld,visible&&gear.torchHeld,lightOn,lightOn};
    for(int i=0;i<GearSource::count;i++)if(shown[i]!=int(desired[i])){
        if(objects[i].id)u.active(objects[i].get(),desired[i]);shown[i]=int(desired[i]);
    }
    const bool raise=visible&&gear.tabletHeld&&gear.tabletUp;
    if(raised!=int(raise)){
        u.active(raisedScreen.get(),raise);u.active(loweredScreen.get(),!raise);
        raised=int(raise);
    }
    auto aim=gear.hasBeamAim?gear.beamRotation:look;
    if(visible&&gear.torchHeld&&torchTransform.id&&source.parts[GearSource::beam].object.id){
        auto bodyAim=gear.torchOn?aim:rig::multiply(look,source.beamFromView);
        auto body=gearpose::aimedBody(bodyAim,source.parts[GearSource::beam].grip.rotation,
                                     source.parts[GearSource::torch].grip.rotation);
        u.call(torchTransform.get(),"set_rotation","UnityEngine.Quaternion",{&body});
    }
    if(lightOn&&light.id){
        u.call(u.transform(light.get()),"set_rotation","UnityEngine.Quaternion",{&aim});
        if(surfacePass)surface.update(light.get(),aim,gear.torchIntensity);
        if(brightness!=gear.torchIntensity){
            brightness=gear.torchIntensity;u.call(light.get(),"set_intensity","System.Single",{&brightness});
        }
    }else surface.hide();
}
nlohmann::json RemoteGear::diagnostics()const{
    auto& u=unity;auto l=light.get(),cam=u.stat(u.core("Camera"),"get_main");
    // Original local vertex bounds from both station bundles. The stock
    // PlayerItemBase.ChangeMeshSize replaces culling bounds at runtime.
    auto physicalTorch=measureProp(objects[GearSource::torch].get(),cam,{0,0,0},{.024537f,.088355f,.024383f});
    auto physicalTablet=measureProp(objects[GearSource::tablet].get(),cam,{0,0,0},{.00250908f,.001566407f,.000143457f});
    if(l&&torchTransform.id&&!physicalTorch.is_null()){
        Vec3 rim{0,-.088355f,0},end{0,.088355f,0};
        auto tip=u.value<Vec3>(u.call(torchTransform.get(),"TransformPoint","UnityEngine.Vector3",{&rim}));
        auto tail=u.value<Vec3>(u.call(torchTransform.get(),"TransformPoint","UnityEngine.Vector3",{&end}));
        auto axis=rig::sub(tip,tail);
        auto optical=u.value<Vec3>(u.call(u.transform(l),"get_forward"));
        float span=gearpose::length(axis);
        if(span>.0001f)
            physicalTorch["beamCosine"]=(axis.x*optical.x+axis.y*optical.y+axis.z*optical.z)/span;
        if(cam){
            auto a=u.value<Vec3>(u.call(cam,"WorldToScreenPoint","UnityEngine.Vector3",{&tip}));
            auto b=u.value<Vec3>(u.call(cam,"WorldToScreenPoint","UnityEngine.Vector3",{&tail}));
            if(a.z>0&&b.z>0)physicalTorch["axisScreen"]={a.x,a.y,b.x,b.y};
        }
    }
    struct Rect {float x,y,w,h;};
    const auto frame=u.value<Rect>(u.call(cam,"get_pixelRect"));
    const auto screen=u.core("Screen");
    return {{"screenSize",{u.value<int>(u.stat(screen,"get_width")),u.value<int>(u.stat(screen,"get_height"))}},
            {"cameraPixelRect",{frame.x,frame.y,frame.w,frame.h}},{"torch",physicalTorch},{"tablet",physicalTablet},{"raisedScreen",flag(raisedScreen.get(),"get_activeInHierarchy")},
            {"torchHeld",flag(objects[GearSource::torch].get(),"get_activeInHierarchy")},
            {"tabletHeld",flag(objects[GearSource::tablet].get(),"get_activeInHierarchy")},
            {"surface",surface.diagnostics()},{"beamReady",l!=nullptr},{"beamOn",flag(l,"get_isActiveAndEnabled")},{"intensity",u.value<float>(u.call(l,"get_intensity"))},
            {"range",u.value<float>(u.call(l,"get_range"))},{"angle",u.value<float>(u.call(l,"get_spotAngle"))},
            {"cookie",u.text(u.call(u.call(l,"get_cookie"),"get_name"))}};
}
}
