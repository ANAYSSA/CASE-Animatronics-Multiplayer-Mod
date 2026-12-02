#include "detective.hpp"
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace station {
namespace {
void read(std::ifstream& in,void* data,size_t n){if(!in.read(static_cast<char*>(data),n))throw std::runtime_error("short character file");}
template<class T>T scalar(std::ifstream& in){T t{};read(in,&t,sizeof(t));return t;}
Obj add(Obj go,Class klass){return klass?unity.call(go,"AddComponent","System.Type",{unity.type(klass)}):nullptr;}
void parent(Obj go,Obj parentTransform){bool world=false;unity.call(unity.transform(go),"SetParent","UnityEngine.Transform,System.Boolean",{parentTransform,&world});}
const char* roles[]={"Patrol","Security","Officer","Investigator"};
}
struct Detective::Model {
    struct Clip{uint32_t count{};float duration{};size_t offset{},rigStart{};};
    std::vector<Clip> clips;
    float standingHeight{},heel{},crouchMiddleY{},crouchMaxX{};
    std::vector<Vec2> uv;
    std::vector<int32_t> indices;
    std::vector<uint8_t> frames;
    std::vector<rig::Weights> weights;
    std::vector<rig::Frame> sockets;
    Ref material,texture;
    ~Model(){if(unity.loaded){unity.destroy(material.get());unity.destroy(texture.get());}}
    void load(const std::string& path){
        auto& u=unity;std::ifstream in(path+".ccm",std::ios::binary);
        char magic[4];read(in,magic,4);if(memcmp(magic,"CCM1",4)==0)clips.resize(3);
        else if(memcmp(magic,"CCM2",4)==0 || memcmp(magic,"CCM3",4)==0)clips.resize(7);
        else throw std::runtime_error("character format");
        auto n=scalar<uint32_t>(in),ni=scalar<uint32_t>(in);
        if(!n||n>16000||!ni||ni>120000||ni%3)throw std::runtime_error("character mesh dimensions");
        uv.resize(n);indices.resize(ni);read(in,uv.data(),n*sizeof(Vec2));read(in,indices.data(),ni*4);
        for(auto i:indices)if(i<0||unsigned(i)>=n)throw std::runtime_error("character mesh index");
        for(auto& clip:clips){
            clip.count=scalar<uint32_t>(in);clip.duration=scalar<float>(in);
            if(clip.count<2||clip.count>120||!std::isfinite(clip.duration)||clip.duration<=0||clip.duration>30)
                throw std::runtime_error("character clip timing");
            clip.offset=frames.size();size_t count=size_t(n)*9*clip.count;
            frames.resize(clip.offset+count);read(in,frames.data()+clip.offset,count);
        }
        int16_t bottom=32767,top=-32768;
        for(size_t i=0;i<n;i++){
            int16_t y;memcpy(&y,frames.data()+i*6+2,2);
            bottom=std::min(y,bottom);top=std::max(y,top);
        }
        standingHeight=(top-bottom)*.001f;heel=bottom*.001f;
        if(standingHeight<1 || standingHeight>2.5f)throw std::runtime_error("invalid character standing height");
        if(clips.size()>3){
            int16_t ymin=32767,ymax=-32768,xmax=-32768;
            const auto& crouch=clips[3];
            for(size_t frame=0;frame<crouch.count;++frame){
                const auto* vertices=frames.data()+crouch.offset+frame*n*9;
                for(size_t i=0;i<n;i++){
                    int16_t xy[2];memcpy(xy,vertices+i*6,sizeof(xy));
                    ymin=std::min(ymin,xy[1]);ymax=std::max(ymax,xy[1]);xmax=std::max(xmax,xy[0]);
                }
            }
            crouchMiddleY=(ymin+ymax)*.0005f;crouchMaxX=xmax*.001f;
        }
        auto shader=u.stat(u.core("Shader"),"Find","System.String",{u.string_new("Standard")});
        if(!shader)shader=u.stat(u.core("Shader"),"Find","System.String",{u.string_new("Mobile/Diffuse")});
        if(!shader)throw std::runtime_error("CASE diffuse shader missing");
        auto mat=u.object_new(u.core("Material"));
        u.call(mat,".ctor","UnityEngine.Shader",{shader});material.reset(mat);
        auto texClass=u.core("Texture2D");
        auto tex=u.object_new(texClass);texture.reset(tex);
        char atlas[4];read(in,atlas,4);int side=scalar<uint32_t>(in);
        if(memcmp(atlas,"RGBA",4)||side!=512)throw std::runtime_error("character pixel atlas");
        u.call(tex,".ctor","System.Int32,System.Int32",{&side,&side});
        if(auto packed=u.method(texClass,"SetPixels32","UnityEngine.Color32[]")){
            // The atlas already stores Unity's Color32 layout in bottom-up row order.
            // Android retains this API. Copy straight into the managed upload array.
            Ref colors(u.array_new(u.core("Color32"),size_t(side)*side));
            read(in,u.elements<uint8_t>(colors.get()),size_t(side)*side*4);
            u.invoke(packed,tex,{colors.get()});
        }else{
            auto pixels=u.method(texClass,"SetPixels","System.Int32,System.Int32,System.Int32,System.Int32,UnityEngine.Color[],System.Int32");
            if(!pixels)throw std::runtime_error("texture upload unavailable");
            int x=0,mip=0,rows=32;Ref colors(u.array_new(u.core("Color"),side*rows));
            std::vector<uint8_t> bytes(size_t(side)*rows*4);
            for(int y=0;y<side;y+=rows){
                read(in,bytes.data(),bytes.size());auto* c=u.elements<Color>(colors.get());
                for(size_t i=0;i<bytes.size()/4;i++)c[i]={bytes[4*i]/255.f,bytes[4*i+1]/255.f,bytes[4*i+2]/255.f,bytes[4*i+3]/255.f};
                u.invoke(pixels,tex,{&x,&y,&side,&rows,colors.get(),&mip});
            }
        }
        bool mipmaps=true,discard=true;u.call(tex,"Apply","System.Boolean,System.Boolean",{&mipmaps,&discard});
        if(memcmp(magic,"CCM3",4)==0){
            char tag[4];read(in,tag,4);
            if(memcmp(tag,"RIG1",4)!=0)throw std::runtime_error("missing detective socket frames");
            weights.resize(n);read(in,weights.data(),sizeof(rig::Weights)*n);
            for(auto& clip:clips){
                clip.rigStart=sockets.size();
                sockets.resize(sockets.size()+clip.count);
                read(in,sockets.data()+clip.rigStart,clip.count*sizeof(rig::Frame));
            }
        }
        u.call(mat,"set_mainTexture","UnityEngine.Texture",{tex});
        if(u.value<bool>(u.call(mat,"HasProperty","System.String",{u.string_new("_Cutoff")}))){
            float cutoff=.45f;
            u.call(mat,"SetFloat","System.String,System.Single",{u.string_new("_Cutoff"),&cutoff});
            u.call(mat,"EnableKeyword","System.String",{u.string_new("_ALPHATEST_ON")});
        }
    }
};
Detective::~Detective(){if(unity.loaded){unity.destroy(root.get());unity.destroy(mesh.get());unity.destroy(labelMaterial.get());}}
void Detective::update(const std::string& directory,int style,const std::string& name,const VisualPose& pose,Quat cameraLook,double time,GearSource& source){
    auto& u=unity;style=style>=0&&style<4?style:0;
    if(style!=appearance){
        const auto started=std::chrono::steady_clock::now();
        static std::map<int,std::weak_ptr<Model>> cache;
        auto next=cache[style].lock();
        if(!next){
            next=std::make_shared<Model>();
            try{next->load(directory+"/"+roles[style]);}
            catch(const std::exception& e){u.note(std::string(roles[style])+": "+e.what());return;}
            cache[style]=next;
        }
        if(!root.id){
            auto go=u.create("CASE co-op detective");if(!go)return;
            root.reset(go);transform.reset(u.transform(go));filter.reset(add(go,u.core("MeshFilter")));renderer.reset(add(go,u.core("MeshRenderer")));
            for(int i=0;i<2;++i){
                auto hand=u.create(i==0?"Partner left grip":"Partner right grip");
                parent(hand,transform.get());hands[i].reset(u.transform(hand));
            }
            // This station TextMesh already has a font and renderer material on both players.
            // Its GameObject contains only Transform, MeshRenderer and TextMesh.
            auto tm=u.cls("UnityEngine.TextRenderingModule.dll","UnityEngine","TextMesh");
            Obj source=nullptr;
            for(auto t:u.all(tm))if(u.text(u.call(t,"get_name"))=="CodeText"){source=u.go(t);break;}
            if(source){
                auto tag=u.stat(u.core("Object"),"Instantiate","UnityEngine.Object",{source});
                if(tag){
                    plate.reset(tag);parent(tag,u.transform(go));label.reset(u.component(tag,tm));
                    u.call(tag,"set_name","System.String",{u.string_new("Partner nickname")});
                    Vec3 at{0,2.02f,0},scale{1,1,1};auto t=u.transform(tag);plateTransform.reset(t);
                    u.call(t,"set_localPosition","UnityEngine.Vector3",{&at});
                    u.call(t,"set_localScale","UnityEngine.Vector3",{&scale});
                    u.call(label.get(),"set_text","System.String",{u.string_new("Detective")});u.active(tag,true);
                    struct Bounds{Vec3 center,extents;};
                    auto textRenderer=u.component(tag,u.core("MeshRenderer"));
                    // The station's CodeText material is translucent black. get_material
                    // gives this renderer its own copy, leaving the puzzle lettering intact.
                    auto ink=u.call(textRenderer,"get_material");labelMaterial.reset(ink);
                    Color white{1,1,1,1};u.call(ink,"set_color","UnityEngine.Color",{&white});
                    auto bounds=u.value<Bounds>(u.call(textRenderer,"get_bounds"));
                    if(bounds.extents.y>.0001f){float factor=.075f/bounds.extents.y;scale={factor,factor,factor};
                        u.call(t,"set_localScale","UnityEngine.Vector3",{&scale});}
                }
            }else u.note("CASE station nickname font unavailable");
        }
        model=std::move(next);appearance=style;activeClip=-1;currentScale=0;blendVertices.clear();blendNormals.clear();
        if(mesh.id)u.destroy(mesh.get());
        auto m=u.object_new(u.core("Mesh"));u.call(m,".ctor");mesh.reset(m);
        size_t n=model->uv.size();
        vertices.reset(u.array_new(u.core("Vector3"),n));normals.reset(u.array_new(u.core("Vector3"),n));
        u.call(m,"MarkDynamic");u.call(m,"set_vertices","UnityEngine.Vector3[]",{vertices.get()});
        u.call(m,"set_uv","UnityEngine.Vector2[]",{u.array(u.core("Vector2"),model->uv)});
        u.call(m,"set_triangles","System.Int32[]",{u.array(u.system("Int32"),model->indices)});
        u.call(filter.get(),"set_sharedMesh","UnityEngine.Mesh",{m});
        u.call(renderer.get(),"set_material","UnityEngine.Material",{model->material.get()});
        if(u.call(renderer.get(),"get_sharedMaterial")==model->material.get())
            u.note(std::string("CASE station detective mesh and material attached: ")+roles[style]);
        if(u.log){
            auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
            u.log((std::string("CASE avatar preparation ms ")+roles[style]+" "+std::to_string(elapsed)).c_str());
        }
    }
    if(!root.id||!model)return;
    // Let the furniture occlude the body. A floating name would show above the tabletop.
    bool labelVisible=!pose.hidden||pose.dead;
    if(shown!=int(labelVisible)){u.active(u.go(plateTransform.get()),labelVisible);shown=int(labelVisible);}
    if(nickname!=name){
        auto display=name;std::replace(display.begin(),display.end(),'<','(');std::replace(display.begin(),display.end(),'>',')');
        u.call(label.get(),"set_text","System.String",{u.string_new(display.c_str())});nickname=name;
    }
    auto rt=transform.get();
    // Use the sender's actual capsule dimensions. The station pivot is above its feet
    // and its authored standing capsule is 2.4 units tall in both game versions.
    bool crouched=pose.underTable||pose.height<2.f;
    float scale=(crouched?2.4f:pose.height)/model->standingHeight;
    if(std::abs(currentScale-scale)>.005f){
        currentScale=scale;Vec3 uniform{scale,scale,scale};
        u.call(rt,"set_localScale","UnityEngine.Vector3",{&uniform});

    }
    const bool curled=pose.underTable&&!pose.dead&&model->clips.size()>3;
    if(coverSampleAt<0||generation!=pose.generation)coverRoll=curled?1.f:0.f;
    const float step=std::clamp(float(time-coverSampleAt)*3.f,0.f,1.f);
    coverRoll+=std::clamp(float(curled)-coverRoll,-step,step);coverSampleAt=time;
    Vec3 feet=pose.feet;
    const auto& rotation=pose.rotation;
    float yaw=pose.bodyYaw;
    Quat body=rig::aroundY(yaw);
    // A crouching detective is still ~1.9 station units tall. In a low desk bay,
    // tuck the same bent limbs on their side along the desktop, keeping them grounded.
    const float angle=1.5707963268f*coverRoll,roll=std::sin(angle);
    const float sideways=-model->crouchMiddleY*scale*roll;
    feet.x+=std::cos(yaw)*sideways;feet.z-=std::sin(yaw)*sideways;
    feet.y+=scale*(roll*model->crouchMaxX-std::cos(angle)*model->heel);
    body=rig::multiply(body,Quat{0,0,-std::sin(angle*.5f),std::cos(angle*.5f)});
    u.call(rt,"set_position","UnityEngine.Vector3",{&feet});
    u.call(rt,"set_rotation","UnityEngine.Quaternion",{&body});
    u.call(plateTransform.get(),"set_rotation","UnityEngine.Quaternion",{&cameraLook});
    const bool actionEdge=interaction.observe(pose.generation,pose.gesture,time);
    if(!wasDead && pose.dead)fallAt=time;
    if(generation>=0 && (generation!=pose.generation || wasDead) && !pose.dead)riseAt=time;
    generation=pose.generation;wasDead=pose.dead;
    int clip=pose.moving?(pose.running?2:1):0;
    bool once=false;
    if(model->clips.size()==7){
        if(pose.dead){clip=5;once=true;}
        else if(time-riseAt<model->clips[6].duration){clip=6;once=true;}
        else if(!pose.hidden&&interaction.active(time,model->clips[4].duration)){clip=4;once=true;}
        else if(crouched){clip=3;}
    }
    const auto& c=model->clips[clip];
    size_t n=model->uv.size();
    auto* v=u.elements<Vec3>(vertices.get());
    auto* normalsOut=u.elements<Vec3>(normals.get());
    if(activeClip!=clip || (clip==4 && actionEdge)){
        if(activeClip>=0){
            blendVertices.assign(v,v+n);blendNormals.assign(normalsOut,normalsOut+n);transition=time;
            previousRig=lastRig;
        }
        activeClip=clip;
        clipStart=clip==5?fallAt:clip==6?riseAt:clip==4?interaction.start:time;
    }
    // Freeze a completed one-shot. Continue interpolating body and nameplate at display rate.
    if(once && lastMeshTime>=clipStart+c.duration && time-transition>.15)return;
    const double elapsed=std::max(0.,time-clipStart);
    double phase=once ? std::min(1.,elapsed/c.duration)*(c.count-1)
                      : std::fmod(elapsed,c.duration)/c.duration*c.count;
    int k=std::min(int(c.count)-1,int(phase));
    int next=once?std::min(int(c.count)-1,k+1):(k+1)%int(c.count);
    float fraction=float(phase-k);
    const auto* a=model->frames.data()+c.offset+size_t(k)*9*n;
    const auto* b=model->frames.data()+c.offset+size_t(next)*9*n;
    const auto* na=reinterpret_cast<const int8_t*>(a+6*n);
    const auto* nb=reinterpret_cast<const int8_t*>(b+6*n);
    float cross=float(std::clamp((time-transition)/.14,0.,1.));
    if(cross>=1){blendVertices.clear();blendNormals.clear();}
    const bool rigged=!model->sockets.empty();
    const float smooth=std::clamp(static_cast<float>(time-lastMeshTime)/.18f,0.f,1.f);
    const bool equipped=rigged && !pose.dead && !pose.hidden;
    auto approach=[smooth](float& value,bool target){value+=(float(target)-value)*smooth;};
    approach(tabletBlend,equipped && pose.gear.tabletUp);
    approach(torchBlend,equipped && pose.gear.torchHeld);
    approach(useBlend,equipped && pose.gear.usingLock);
    rig::UpperBody upper(std::remainder(rig::yaw(rotation)-yaw,6.2831853f),rig::pitch(rotation),
                         tabletBlend,torchBlend,useBlend,!pose.dead);
    if(rigged){
        lastRig=rig::between(model->sockets[c.rigStart+k],model->sockets[c.rigStart+next],fraction);
        if(cross<1)lastRig=rig::between(previousRig,lastRig,cross);
        for(int i=0;i<2;++i){
            auto grip=upper.arms[i].socket(lastRig,i);
            u.call(hands[i].get(),"set_localPosition","UnityEngine.Vector3",{&grip.position});
            u.call(hands[i].get(),"set_localRotation","UnityEngine.Quaternion",{&grip.orientation});
        }
        gear.update(source,hands[0].get(),hands[1].get(),rotation,pose.gear,equipped,currentScale);
    }
    auto mix=[](Vec3 x,Vec3 y,float t){return Vec3{x.x+(y.x-x.x)*t,x.y+(y.y-x.y)*t,x.z+(y.z-x.z)*t};};
    float crown=-std::numeric_limits<float>::infinity();
    for(size_t i=0;i<n;i++){
        int16_t pa[3],pb[3];memcpy(pa,a+i*6,6);memcpy(pb,b+i*6,6);
        auto pos=mix({pa[0]*.001f,pa[1]*.001f,pa[2]*.001f},{pb[0]*.001f,pb[1]*.001f,pb[2]*.001f},fraction);
        auto normal=mix({na[i*3]/127.f,na[i*3+1]/127.f,na[i*3+2]/127.f},
                        {nb[i*3]/127.f,nb[i*3+1]/127.f,nb[i*3+2]/127.f},fraction);
        if(rigged){
            const auto& mask=model->weights[i];
            pos=upper.deform(pos,mask,lastRig,false);
            normal=upper.deform(normal,mask,lastRig,true);
        }
        v[i]=blendVertices.empty()?pos:mix(blendVertices[i],pos,cross);
        normalsOut[i]=blendNormals.empty()?normal:mix(blendNormals[i],normal,cross);
        crown=std::max(crown,v[i].y);
    }
    float labelHeight=nicknameHeight(crown,scale);
    if(std::abs(labelHeight-nameplateY)>.005f){
        nameplateY=labelHeight;Vec3 labelOffset{0,labelHeight,0};
        u.call(plateTransform.get(),"set_localPosition","UnityEngine.Vector3",{&labelOffset});
    }
    u.call(mesh.get(),"set_vertices","UnityEngine.Vector3[]",{vertices.get()});
    u.call(mesh.get(),"set_normals","UnityEngine.Vector3[]",{normals.get()});
    if(lastMeshTime<clipStart)u.call(mesh.get(),"RecalculateBounds");
    lastMeshTime=time;
}
}
