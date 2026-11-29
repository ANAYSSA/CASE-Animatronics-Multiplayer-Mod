#include "scene_api.hpp"

namespace station {
Engine unity;
bool Engine::load(void*(*resolve)(const char*)) {
    if(loaded)return true;
    if(!resolve)return false;
#define BIND(name) name=reinterpret_cast<decltype(name)>(resolve("il2cpp_" #name)); if(!name){ note("Missing player export: il2cpp_" #name); return false; }
    BIND(thread_current); if(!thread_current())return false;
    BIND(domain_get); BIND(domain_get_assemblies); BIND(assembly_get_image); BIND(image_get_name);
    BIND(class_from_name); BIND(object_get_class); BIND(class_get_parent); BIND(class_get_name);
    BIND(class_get_type); BIND(class_get_methods); BIND(method_get_name); BIND(method_get_param);
    BIND(method_get_param_count); BIND(method_is_generic); BIND(method_get_return_type); BIND(type_get_name);
    BIND(class_from_type); BIND(type_get_object); BIND(object_new); BIND(runtime_invoke); BIND(object_unbox);
    BIND(string_new); BIND(string_length); BIND(string_chars); BIND(class_get_field_from_name);
    BIND(field_get_value_object); BIND(field_set_value); BIND(field_set_value_object); BIND(array_new); BIND(array_length);
    BIND(array_object_header_size); BIND(gchandle_new); BIND(gchandle_get_target); BIND(gchandle_free); BIND(free);
#undef BIND
    auto domain=domain_get(); if(!domain)return false;
    size_t count=0;auto assemblies=domain_get_assemblies(domain,&count);
    for(size_t i=0;i<count;i++){auto im=assembly_get_image(assemblies[i]);if(im)images[image_get_name(im)]=im;}
    loaded=core("GameObject")&&game("MainMenu")&&ui("Button");
    return loaded;
}
Method Engine::method(Class klass,const char* name,const char* signature) {
    if(!klass)return nullptr;
    auto key=std::make_tuple(klass,std::string(name),std::string(signature));
    auto hit=methods.find(key);if(hit!=methods.end())return hit->second;
    for(Class c=klass;c;c=class_get_parent(c)){
        void* it=nullptr;
        while(auto m=class_get_methods(c,&it)){
            if(strcmp(name,method_get_name(m))||method_is_generic(m))continue;
            std::string params;
            for(unsigned i=0;i<method_get_param_count(m);i++){
                char* t=type_get_name(method_get_param(m,i));
                if(i)params+=',';
                if(t){params+=t;free(t);}
            }
            if(params==signature){methods.emplace(key,m);return m;}
        }
    }
    note(std::string("Missing CASE method: ")+class_get_name(klass)+"."+name+"("+signature+")");
    methods.emplace(key,nullptr);return nullptr;
}
Obj Engine::invoke(Method m,Obj self,std::initializer_list<void*> args){
    if(!m)return nullptr;
    Obj error=nullptr;
    Obj result=runtime_invoke(m,self,const_cast<void**>(args.begin()),&error);
    if(error){note(std::string("CASE call: ")+method_get_name(m)+" / "+class_get_name(object_get_class(error)));return nullptr;}
    return result;
}
Obj Engine::field(Obj obj,const char* key){
    if(!obj)return nullptr;
    auto f=class_get_field_from_name(object_get_class(obj),key);
    return f?field_get_value_object(f,obj):nullptr;
}
std::string Engine::text(Obj s){
    if(!s||strcmp(class_get_name(object_get_class(s)),"String"))return {};
    const auto* chars=string_chars(s);int n=string_length(s);std::string out;
    for(int i=0;i<n;i++){uint32_t cp=chars[i];
        if(cp>=0xd800 && cp<=0xdbff && i+1<n && chars[i+1]>=0xdc00 && chars[i+1]<=0xdfff)
            cp=0x10000+((cp-0xd800)<<10)+(chars[++i]-0xdc00);
        if(cp<128)out.push_back(char(cp));
        else if(cp<2048){out.push_back(char(0xc0|(cp>>6)));out.push_back(char(0x80|(cp&63)));}
        else if(cp<65536){out.push_back(char(0xe0|(cp>>12)));out.push_back(char(0x80|((cp>>6)&63)));out.push_back(char(0x80|(cp&63)));}
        else{out.push_back(char(0xf0|(cp>>18)));out.push_back(char(0x80|((cp>>12)&63)));out.push_back(char(0x80|((cp>>6)&63)));out.push_back(char(0x80|(cp&63)));}
    }
    return out;
}
Obj Engine::create(const char* name){
    auto klass=core("GameObject");auto ctor=method(klass,".ctor","System.String");if(!ctor)return nullptr;
    auto obj=object_new(klass);invoke(ctor,obj,{string_new(name)});return obj;
}
std::vector<Obj> Engine::all(Class c){
    if(!c)return {};
    bool inactive=true;
    auto a=stat(core("Object"),"FindObjectsOfType","System.Type,System.Boolean",{type(c),&inactive});
    if(!a)return {};
    auto elems=elements<Obj>(a);
    // Braces would bind initializer_list<void*> and return the two cursor addresses.
    return std::vector<Obj>(elems,elems+array_length(a));
}
}
