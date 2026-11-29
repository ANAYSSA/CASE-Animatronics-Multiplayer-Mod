#include "detective.hpp"
#include <array>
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
    struct Clip{uint32_t count{};float duration{};size_t offset{};};
    std::array<Clip,3> clips{};
    std::vector<Vec2> uv;
    std::vector<int32_t> indices;
    std::vector<uint8_t> frames;
    Ref material,texture;
    ~Model(){if(unity.loaded){unity.destroy(material.get());unity.destroy(texture.get());}}
    void load(const std::string& path){
        auto& u=unity;std::ifstream in(path+".ccm",std::ios::binary);
        char magic[4];read(in,magic,4);if(memcmp(magic,"CCM1",4))throw std::runtime_error("character format");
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
        auto pixels=u.method(texClass,"SetPixels","System.Int32,System.Int32,System.Int32,System.Int32,UnityEngine.Color[],System.Int32");
        if(!pixels)throw std::runtime_error("texture upload unavailable");
        int x=0,mip=0,rows=32;Ref colors(u.array_new(u.core("Color"),side*rows));
        std::vector<uint8_t> bytes(size_t(side)*rows*4);
        for(int y=0;y<side;y+=rows){
            read(in,bytes.data(),bytes.size());auto* c=u.elements<Color>(colors.get());
            for(size_t i=0;i<bytes.size()/4;i++)c[i]={bytes[4*i]/255.f,bytes[4*i+1]/255.f,bytes[4*i+2]/255.f,bytes[4*i+3]/255.f};
            u.invoke(pixels,tex,{&x,&y,&side,&rows,colors.get(),&mip});
        }
        bool mipmaps=true,discard=true;u.call(tex,"Apply","System.Boolean,System.Boolean",{&mipmaps,&discard});
        u.call(mat,"set_mainTexture","UnityEngine.Texture",{tex});
        if(u.value<bool>(u.call(mat,"HasProperty","System.String",{u.string_new("_Cutoff")}))){
            float cutoff=.45f;
            u.call(mat,"SetFloat","System.String,System.Single",{u.string_new("_Cutoff"),&cutoff});
            u.call(mat,"EnableKeyword","System.String",{u.string_new("_ALPHATEST_ON")});
        }
    }
};
Detective::~Detective(){if(unity.loaded){unity.destroy(root.get());unity.destroy(mesh.get());unity.destroy(labelMaterial.get());}}
void Detective::update(const std::string& directory,int style,const std::string& name,Vec3 feet,Quat rotation,
                       bool moving,bool running,bool hidden,double time){
    auto& u=unity;style=style>=0&&style<4?style:0;
    if(style!=appearance){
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
            root.reset(go);filter.reset(add(go,u.core("MeshFilter")));renderer.reset(add(go,u.core("MeshRenderer")));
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
                    Vec3 at{0,2.02f,0},scale{1,1,1};auto t=u.transform(tag);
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
        model=std::move(next);appearance=style;frame=-1;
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
    }
    if(!root.id||!model)return;
    u.active(root.get(),!hidden);if(hidden)return;
    if(nickname!=name){
        auto display=name;std::replace(display.begin(),display.end(),'<','(');std::replace(display.begin(),display.end(),'>',')');
        u.call(label.get(),"set_text","System.String",{u.string_new(display.c_str())});nickname=name;
    }
    auto rt=u.transform(root.get());
    // The remote body turns with yaw. Looking down must not rotate its feet through the floor.
    float yaw=std::atan2(2*(rotation.w*rotation.y+rotation.x*rotation.z),1-2*(rotation.x*rotation.x+rotation.y*rotation.y));
    Quat body{0,std::sin(yaw/2),0,std::cos(yaw/2)};
    u.call(rt,"set_position","UnityEngine.Vector3",{&feet});
    u.call(rt,"set_rotation","UnityEngine.Quaternion",{&body});
    auto cam=u.stat(u.core("Camera"),"get_main");if(cam){
        auto q=u.value<Quat>(u.call(u.transform(cam),"get_rotation"));
        u.call(u.transform(plate.get()),"set_rotation","UnityEngine.Quaternion",{&q});
    }
    int clip=moving?(running?2:1):0;const auto& c=model->clips[clip];
    int k=int(std::fmod(time,c.duration)/c.duration*c.count)%c.count;
    if(clip*128+k==frame)return;
    frame=clip*128+k;
    size_t n=model->uv.size();auto* raw=model->frames.data()+c.offset+size_t(k)*9*n;
    auto* packedNormals=reinterpret_cast<const int8_t*>(raw+6*n);
    auto* v=u.elements<Vec3>(vertices.get());auto* normalsOut=u.elements<Vec3>(normals.get());
    for(size_t i=0;i<n;i++){
        int16_t pt[3];memcpy(pt,raw+i*6,6);v[i]={pt[0]*.001f,pt[1]*.001f,pt[2]*.001f};
        normalsOut[i]={packedNormals[i*3]/127.f,packedNormals[i*3+1]/127.f,packedNormals[i*3+2]/127.f};
    }
    u.call(mesh.get(),"set_vertices","UnityEngine.Vector3[]",{vertices.get()});
    u.call(mesh.get(),"set_normals","UnityEngine.Vector3[]",{normals.get()});
    u.call(mesh.get(),"RecalculateBounds");
}
}
