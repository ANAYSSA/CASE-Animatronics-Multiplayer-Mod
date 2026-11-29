#include "baked_beam.hpp"
#include <chrono>

namespace station {
namespace {
double seconds(){return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();}
Obj addMesh(Obj go,const char* type,Obj value,const char* setter,const char* signature){
    auto c=unity.call(go,"AddComponent","System.Type",{unity.type(unity.core(type))});
    unity.call(c,setter,signature,{value});
    return c;
}
}
BakedBeam::~BakedBeam(){clear();}
void BakedBeam::clear(){
    auto& u=unity;
    if(u.loaded){u.destroy(object.get());u.destroy(mesh.get());u.destroy(material.get());}
    object.reset();mesh.reset();material.reset();renderer.reset();vertices.reset();colors.reset();triangles.reset();
    receivers.clear();targetReceiver=0;targetWeight=0;active=scanning=false;cursor=drawn=scans=0;nextPreparation=nextScan=lastMs=maxMs=0;
}
void BakedBeam::hide(){
    if(active){unity.active(object.get(),false);active=false;}
    if(scanning||drawn){nextScan=0;drawn=0;cursor=0;scanning=false;}
}
bool BakedBeam::prepare(Obj l){
    auto& u=unity;
    auto shader=u.stat(u.core("Shader"),"Find","System.String",{u.string_new("Mobile/Particles/Additive")});
    auto cookie=u.call(l,"get_cookie");
    auto physics=u.cls("UnityEngine.PhysicsModule.dll","UnityEngine","Physics");
    raycast=u.method(physics,"Raycast","UnityEngine.Vector3,UnityEngine.Vector3,UnityEngine.RaycastHit&,System.Single,System.Int32,UnityEngine.QueryTriggerInteraction");
    getCollider=u.method(u.cls("UnityEngine.PhysicsModule.dll","UnityEngine","RaycastHit"),"get_collider","");
    if(!shader||!cookie||!raycast||!getCollider)return false;
    auto go=u.create("CASE partner flashlight on baked surfaces");
    if(!go)return false;
    object.reset(go);u.active(go,false);
    auto mat=u.object_new(u.core("Material"));u.call(mat,".ctor","UnityEngine.Shader",{shader});
    material.reset(mat);u.call(mat,"set_mainTexture","UnityEngine.Texture",{cookie});
    auto m=u.object_new(u.core("Mesh"));u.call(m,".ctor");u.call(m,"MarkDynamic");mesh.reset(m);
    vertices.reset(u.array_new(u.core("Vector3"),beam::points));
    colors.reset(u.array_new(u.core("Color32"),beam::points));
    triangles.reset(u.array_new(u.system("Int32"),beam::indices));
    u.call(m,"set_vertices","UnityEngine.Vector3[]",{vertices.get()});
    std::array<Vec2,beam::points> uv{};
    for(int i=0;i<beam::points;++i)uv[i]={float(i%beam::side)/(beam::side-1),float(i/beam::side)/(beam::side-1)};
    u.call(m,"set_uv","UnityEngine.Vector2[]",{u.array(u.core("Vector2"),std::vector<Vec2>(uv.begin(),uv.end()))});
    addMesh(go,"MeshFilter",m,"set_sharedMesh","UnityEngine.Mesh");
    renderer.reset(addMesh(go,"MeshRenderer",mat,"set_material","UnityEngine.Material"));
    range=u.value<float>(u.call(l,"get_range"));angle=u.value<float>(u.call(l,"get_spotAngle"));
    color=u.value<Color>(u.call(l,"get_color"),{1,1,1,1});
    if(renderer.id && range>0 && angle>0 && u.call(renderer.get(),"get_sharedMaterial")==mat)return true;
    clear();
    return false;
}
bool BakedBeam::receiver(RayHit& hit){
    auto cached=receivers.find(hit.collider);if(cached!=receivers.end())return !cached->second.empty();
    auto& u=unity;Obj collider=u.invoke(getCollider,&hit);
    if(!collider)return false;
    // A chair's broad collision box includes mostly air. Only a mesh surface
    // or a thin authored slab (including the station doors) can receive this pass.
    auto kind=u.class_get_name(u.object_get_class(collider));
    if(strcmp(kind,"MeshCollider")!=0){
        bool slab=strcmp(kind,"BoxCollider")==0 && beam::thinSlab(u.value<Vec3>(u.call(collider,"get_size")));
        if(!slab){receivers.emplace(hit.collider,"");return false;}
    }
    auto r=u.component(u.go(collider),u.core("MeshRenderer")); auto mats=u.call(r,"get_sharedMaterials");
    bool baked=mats&&u.array_length(mats)>0;
    if(baked)for(uintptr_t i=0;i<u.array_length(mats);i++){
        Obj shader=u.call(u.elements<Obj>(mats)[i],"get_shader");
        if(u.text(u.call(shader,"get_name"))!=".DRL/Diffuse-Baked"){baked=false;break;}
    }
    auto name=baked?u.text(u.call(u.go(collider),"get_name")):"";
    receivers.emplace(hit.collider,baked&&name.empty()?"<baked>":name);return baked;
}
void BakedBeam::sample(int i){
    auto& u=unity;auto& dst=hits[i];dst={};
    Vec3 dir=beam::ray(i%beam::side,i/beam::side,std::tan(angle*.00872664626f),rotation);
    // Mask from the original Spot on both supplied station builds: skip UI,
    // first-person hands and actors. Triggers do not cast a physical shadow.
    int mask=static_cast<int>(0xfffffccfU),ignore=1;RayHit hit{};
    bool ok=u.value<bool>(u.invoke(raycast,nullptr,{&origin,&dir,&hit,&range,&mask,&ignore}));
    if(!ok||!hit.collider||!receiver(hit))return;
    dst={hit.point,hit.normal,hit.collider};
    auto* v=u.elements<Vec3>(vertices.get());auto* rgba=u.elements<Color32>(colors.get());
    // Raise only completed surface vertices slightly to avoid coincident depth.
    v[i]=rig::add(hit.point,rig::mul(hit.normal,.006f));
    float factor=beam::falloff(hit.distance,range,-beam::dot(hit.normal,dir))*intensity;
    auto byte=[](float c){return static_cast<uint8_t>(std::clamp(c,0.f,1.f)*255.f+.5f);};
    rgba[i]={byte(color.r*factor),byte(color.g*factor),byte(color.b*factor),byte(color.a)};
}
void BakedBeam::upload(){
    auto& u=unity;auto ids=u.elements<int32_t>(triangles.get());int at=0;drawn=0;
    auto rgba=u.elements<Color32>(colors.get());
    Vec3 low{INFINITY,INFINITY,INFINITY},high{-INFINITY,-INFINITY,-INFINITY};
    auto points=u.elements<Vec3>(vertices.get());
    targetWeight=-1;targetReceiver=0;
    auto triangle=[&](int a,int b,int c){
        if(beam::surface(hits[a],hits[b],hits[c])){
            ids[at]=a;ids[at+1]=b;ids[at+2]=c;++drawn;
            for(int i:{a,b,c}){
                const auto& p=points[i];
                low={std::min(low.x,p.x),std::min(low.y,p.y),std::min(low.z,p.z)};
                high={std::max(high.x,p.x),std::max(high.y,p.y),std::max(high.z,p.z)};
            }
            // Keep an actual submitted triangle near the cookie centre. The
            // local observer can aim at this exact receiver in paired captures.
            const float x=(a%beam::side+b%beam::side+c%beam::side)/3.f-(beam::side-1)*.5f;
            const float y=(a/beam::side+b/beam::side+c/beam::side)/3.f-(beam::side-1)*.5f;
            const float weight=(rgba[a].g+rgba[b].g+rgba[c].g)/(765.f*(1+x*x+y*y));
            if(weight>targetWeight){
                targetWeight=weight;targetReceiver=hits[a].id;
                targetWorld=rig::mul(rig::add(rig::add(hits[a].point,hits[b].point),hits[c].point),1.f/3.f);
            }
        }
        else{ids[at]=ids[at+1]=ids[at+2]=0;}
        at+=3;
    };
    for(int y=0;y<beam::side-1;y++)for(int x=0;x<beam::side-1;x++){
        int a=y*beam::side+x,b=a+1,c=a+beam::side,d=c+1;
        // At a doorway choose the diagonal that preserves the largest valid surface.
        int first=int(beam::surface(hits[a],hits[c],hits[b]))+int(beam::surface(hits[c],hits[d],hits[b]));
        int second=int(beam::surface(hits[a],hits[c],hits[d]))+int(beam::surface(hits[a],hits[d],hits[b]));
        if(first>=second){triangle(a,c,b);triangle(c,d,b);}
        else{triangle(a,c,d);triangle(a,d,b);}
    }
    if(drawn){
        u.call(mesh.get(),"set_vertices","UnityEngine.Vector3[]",{vertices.get()});
        u.call(mesh.get(),"set_colors32","UnityEngine.Color32[]",{colors.get()});
        u.call(mesh.get(),"set_triangles","System.Int32[]",{triangles.get()});
        auto bounds=beam::surfaceBounds(low,high);
        u.call(mesh.get(),"set_bounds","UnityEngine.Bounds",{&bounds});
    }
    if(active!=(drawn>0)){active=drawn>0;u.active(object.get(),active);}
    scans++;
}
void BakedBeam::update(Obj l,Quat aim,float power){
    if(!l||!(power>0)){hide();return;}
    const double start=seconds();
    if(!object.id){
        if(start<nextPreparation)return;
        if(!prepare(l)){nextPreparation=start+2;return;}
    }
    auto pos=unity.value<Vec3>(unity.call(unity.transform(l),"get_position"));
    auto d=rig::sub(pos,lastOrigin);
    float alignment=std::abs(aim.x*lastRotation.x+aim.y*lastRotation.y+aim.z*lastRotation.z+aim.w*lastRotation.w);
    if(!scanning){
        bool changed=beam::dot(d,d)>.0025f||alignment<.9995f||std::abs(power-appliedIntensity)>.02f;
        if(start<nextScan&&(!changed||start+.18<nextScan))return;
        origin=pos;rotation=aim;intensity=power;cursor=0;scanning=true;
    }
    // Split physics probes over display frames. Each partner owns its own mesh,
    // source, clock and cookie; no local-player material or shader global is changed.
    int count=0;
    do{sample(cursor++);++count;}while(cursor<beam::points&&count<36&&seconds()-start<.00065);
    if(cursor==beam::points){
        upload();scanning=false;nextScan=start+.25;
        lastOrigin=origin;lastRotation=rotation;appliedIntensity=intensity;
    }
    lastMs=(seconds()-start)*1000;maxMs=std::max(maxMs,lastMs);
}
nlohmann::json BakedBeam::diagnostics()const{
    nlohmann::json result={{"ready",bool(object.id)},{"on",active},{"triangles",drawn},{"scans",scans},
                           {"lastMs",lastMs},{"maxMs",maxMs},{"receivers",receivers.size()}};
    if(active&&targetReceiver){
        auto& u=unity;auto camera=u.stat(u.core("Camera"),"get_main");auto p=targetWorld;
        auto rr=renderer.get(),mat=u.call(rr,"get_sharedMaterial"),shader=u.call(mat,"get_shader");
        result["rendererOn"]=u.value<bool>(u.call(rr,"get_enabled")) && u.value<bool>(u.call(object.get(),"get_activeInHierarchy"));
        result["shader"]=u.text(u.call(shader,"get_name"));
        result["supported"]=u.value<bool>(u.call(shader,"get_isSupported"));
        result["queue"]=u.value<int>(u.call(mat,"get_renderQueue"));
        result["texture"]=u.text(u.call(u.call(mat,"get_mainTexture"),"get_name"));
        const auto bounds=u.value<beam::SurfaceBounds>(u.call(rr,"get_bounds"));
        result["bounds"]={bounds.centre.x,bounds.centre.y,bounds.centre.z,bounds.extents.x,bounds.extents.y,bounds.extents.z};
        auto uploaded=u.call(mesh.get(),"get_colors32");
        int peak=0;
        if(uploaded)for(uintptr_t i=0;i<u.array_length(uploaded);++i)peak=std::max(peak,int(u.elements<Color32>(uploaded)[i].g));
        result["meshGreenPeak"]=peak;
        result["vertices"]=u.value<int>(u.call(mesh.get(),"get_vertexCount"));
        result["target"]=receivers.at(targetReceiver);
        result["world"]={p.x,p.y,p.z};
        if(camera){
            auto screen=u.value<Vec3>(u.call(camera,"WorldToScreenPoint","UnityEngine.Vector3",{&p}));
            if(screen.z>0&&std::abs(screen.x)<1e7f&&std::abs(screen.y)<1e7f)
                result["screen"]={int(std::round(screen.x)),int(std::round(screen.y)),screen.z};
        }
    }
    return result;
}
}
