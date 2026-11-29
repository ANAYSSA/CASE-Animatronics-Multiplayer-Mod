#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace station {
using Obj = void*;
using Class = void*;
using Method = const void*;
struct Vec2 { float x{}, y{}; };
struct Vec3 { float x{}, y{}, z{}; };
struct Quat { float x{}, y{}, z{}, w{1}; };
struct Color { float r, g, b, a; };

// Used only by the embedded CASE station and its own Unity-thread callback.
struct Engine {
    void (*log)(const char*) = nullptr;
    void* (*thread_current)();
    void* (*domain_get)();
    void** (*domain_get_assemblies)(void*,size_t*);
    void* (*assembly_get_image)(void*);
    const char* (*image_get_name)(void*);
    Class (*class_from_name)(void*,const char*,const char*);
    std::map<std::string,void*> images;
    Class (*object_get_class)(Obj);
    Class (*class_get_parent)(Class);
    const char* (*class_get_name)(Class);
    const void* (*class_get_type)(Class);
    Method (*class_get_methods)(Class,void**);
    const char* (*method_get_name)(Method);
    uint32_t (*method_get_param_count)(Method);
    const void* (*method_get_param)(Method,uint32_t);
    bool (*method_is_generic)(Method);
    const void* (*method_get_return_type)(Method);
    char* (*type_get_name)(const void*);
    Class (*class_from_type)(const void*);
    Obj (*type_get_object)(const void*);
    Obj (*object_new)(Class);
    Obj (*runtime_invoke)(Method,Obj,void**,Obj*);
    void* (*object_unbox)(Obj);
    Obj (*string_new)(const char*);
    int32_t (*string_length)(Obj);
    const uint16_t* (*string_chars)(Obj);
    void* (*class_get_field_from_name)(Class,const char*);
    Obj (*field_get_value_object)(void*,Obj);
    void (*field_set_value)(Obj,void*,void*);
    void (*field_set_value_object)(Obj,void*,Obj);
    Obj (*array_new)(Class,uintptr_t);
    uintptr_t (*array_length)(Obj);
    uint32_t (*array_object_header_size)();
    uint32_t (*gchandle_new)(Obj,bool);
    Obj (*gchandle_get_target)(uint32_t);
    void (*gchandle_free)(uint32_t);
    void (*free)(void*);
    bool loaded = false;
    std::map<std::tuple<Class,std::string,std::string>,Method> methods;
    std::set<std::string> reported;
    void note(const std::string& s) { if(reported.insert(s).second && log) log(s.c_str()); }
    bool load(void*(*resolve)(const char*));
    Class cls(const char* image,const char* ns,const char* name) {
        auto i=images.find(image);
        return i==images.end()?nullptr:class_from_name(i->second,ns,name);
    }
    Class core(const char* name) { return cls("UnityEngine.CoreModule.dll","UnityEngine",name); }
    Class system(const char* name) { return cls("mscorlib.dll","System",name); }
    Class ui(const char* name) { return cls("UnityEngine.UI.dll","UnityEngine.UI",name); }
    Class game(const char* name) { return cls("Assembly-CSharp.dll","",name); }
    Method method(Class klass,const char* name,const char* signature);
    Obj invoke(Method m,Obj self,std::initializer_list<void*> args={});
    Obj stat(Class c,const char* name,const char* sig="",std::initializer_list<void*> args={}) {
        return invoke(method(c,name,sig),nullptr,args);
    }
    Obj call(Obj self,const char* name,const char* sig="",std::initializer_list<void*> args={}) {
        return self?invoke(method(object_get_class(self),name,sig),self,args):nullptr;
    }
    Obj type(Class c) { return c?type_get_object(class_get_type(c)):nullptr; }
    Obj field(Obj obj,const char* key);
    template<class T>T value(Obj o,T fallback=T{}) {
        if(!o) return fallback;
        T v; std::memcpy(&v,object_unbox(o),sizeof(v)); return v;
    }
    template<class T>T* elements(Obj array) {return reinterpret_cast<T*>(static_cast<char*>(array)+array_object_header_size());}
    template<class T>Obj array(Class element,const std::vector<T>& v) {
        Obj a=element?array_new(element,v.size()):nullptr;
        if(a&&!v.empty())std::memcpy(elements<T>(a),v.data(),v.size()*sizeof(T));
        return a;
    }
    std::string text(Obj s);
    Obj find(const char* path) { return stat(core("GameObject"),"Find","System.String",{string_new(path)}); }
    Obj component(Obj owner,Class klass) { return owner&&klass?call(owner,"GetComponent","System.Type",{type(klass)}):nullptr; }
    Obj transform(Obj obj){return call(obj,"get_transform");}
    Obj go(Obj comp){return call(comp,"get_gameObject");}
    bool alive(Obj obj){return obj&&value<bool>(stat(core("Object"),"op_Implicit","UnityEngine.Object",{obj}));}
    Obj create(const char* name);
    void destroy(Obj obj){if(obj)stat(core("Object"),"Destroy","UnityEngine.Object",{obj});}
    void active(Obj go,bool yes){ call(go,"SetActive","System.Boolean",{&yes});}
    std::vector<Obj> all(Class c);
};
extern Engine unity;

// Store managed wrappers only while their Unity scene is owned by the mod session.
struct Ref {
    uint32_t id{};
    Ref()=default;
    explicit Ref(Obj obj){reset(obj);}
    Ref(Ref&& other) noexcept : id(other.id) {other.id=0;}
    Ref& operator=(Ref&& other) noexcept {if(this!=&other){reset();id=other.id;other.id=0;}return *this;}
    Ref(const Ref&)=delete; Ref& operator=(const Ref&)=delete;
    ~Ref(){reset();}
    void reset(Obj obj=nullptr){if(id)unity.gchandle_free(id);id=obj?unity.gchandle_new(obj,false):0;}
    Obj get()const{return id?unity.gchandle_get_target(id):nullptr;}
};
}
