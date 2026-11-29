#include "../scene_api.hpp"
#include <cassert>
#include <cstddef>
using namespace station;

struct TestArray { size_t count; Obj entries[3]; };
static int handles[4];
static TestArray array;
int main() {
    Engine engine{};
    Class root=&handles[3];
    engine.images["UnityEngine.CoreModule.dll"]=root;
    engine.class_from_name=[](void* im,const char*,const char*){return im;};
    engine.class_get_type=[](Class c)->const void*{return c;};
    engine.type_get_object=[](const void* v)->Obj{return const_cast<void*>(v);};
    engine.methods[{root,"FindObjectsOfType","System.Type,System.Boolean"}]=root;
    engine.runtime_invoke=[](Method,Obj,void**,Obj*)->Obj{return &array;};
    engine.array_object_header_size=[]()->uint32_t{return offsetof(TestArray,entries);};
    engine.array_length=[](Obj a)->uintptr_t{return static_cast<TestArray*>(a)->count;};
    assert(engine.all(root).empty());
    for(size_t i=0;i<3;i++){
        array.entries[i]=&handles[i];array.count++;
        auto objects=engine.all(root);assert(objects.size()==i+1);
        for(size_t j=0;j<=i;j++)assert(objects[j]==&handles[j]);
    }
}
