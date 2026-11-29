#include "spatial_audio.hpp"
namespace station {
const AcousticRoom* SpatialVoices::room(Vec3 point)const {
    const AcousticRoom* found=nullptr;
    float best=INFINITY;
    for(const auto& r:rooms){
        const float size=r.smallestBox(point);
        if(size<best){found=&r;best=size;}
    }
    return found;
}
void SpatialVoices::attach(const std::map<Obj,std::vector<Obj>>& boxes) {
    rooms.clear();volumeCount=0;
    auto source=unity.cls("UnityEngine.AudioModule.dll","UnityEngine","AudioSource");
    playWithSampleDelay=unity.method(source,"PlayHelper","UnityEngine.AudioSource,System.UInt64");
    for(auto area:unity.all(unity.game("RoomSystem"))){
        auto owned=boxes.find(unity.go(area));
        if(owned==boxes.end())continue;
        AcousticRoom room;
        for(auto box:owned->second){
            auto bounds=unity.value<AcousticBox>(unity.call(box,"get_bounds"));
            if(bounds.extents.x>.25f && bounds.extents.y>.25f && bounds.extents.z>.25f)
                room.boxes.push_back(bounds);
        }
        if(!room.boxes.empty()){volumeCount+=room.boxes.size();rooms.push_back(std::move(room));}
    }
}
void SpatialVoices::clear() {
    for(auto& v:voices){
        if(v.owner.id && unity.alive(v.owner.get()))unity.destroy(v.owner.get());
        v=Voice{};
    }
    rooms.clear();volumeCount=0;
}
bool SpatialVoices::voice(Obj clip,Vec3 point,float gain,float range,double now,double delay) {
    auto slot=std::find_if(voices.begin(),voices.end(),[&](const Voice& v){return v.end<=now;});
    if(slot==voices.end()){++dropped;return false;}
    if(!slot->audio.id){
        auto obj=unity.create("CASE Co-op Spatial Voice");
        if(!unity.alive(obj))return false;
        slot->owner.reset(obj);
        auto type=unity.cls("UnityEngine.AudioModule.dll","UnityEngine","AudioSource");
        slot->audio.reset(unity.call(obj,"AddComponent","System.Type",{unity.type(type)}));
        if(!unity.alive(slot->audio.get())){unity.destroy(obj);slot->owner.reset();return false;}
        float blend=1;
        unity.call(slot->audio.get(),"set_spatialBlend","System.Single",{&blend});
    }
    auto audio=slot->audio.get();
    unity.call(unity.transform(audio),"set_position","UnityEngine.Vector3",{&point});
    unity.call(audio,"set_maxDistance","System.Single",{&range});
    unity.call(audio,"set_volume","System.Single",{&gain});
    unity.call(audio,"set_clip","UnityEngine.AudioClip",{clip});
    slot->start=now+delay;
    slot->end=slot->start+std::clamp(unity.value<float>(unity.call(clip,"get_length"),1.f),.03f,30.f);
    slot->pending=false;
    if(delay<=0)unity.call(audio,"Play");
    else if(playWithSampleDelay){
        // Both original engines use 44.1-kHz reference samples for AudioSource.Play(delay).
        uint64_t samples=static_cast<uint64_t>(std::llround(delay*44100.0));
        Obj error=nullptr;
        void* arguments[]={audio,&samples};
        unity.runtime_invoke(playWithSampleDelay,nullptr,arguments,&error);
        if(error)slot->pending=true;
        else ++scheduledReflections;
    }else slot->pending=true;
    return true;
}
bool SpatialVoices::play(Obj clip,Vec3 point,Vec3 listener,float volume,float range,bool clearLine,double now) {
    if(!unity.alive(clip) || volume<=0)return false;
    auto path=acousticPath(point,listener,range,clearLine,room(point),room(listener));
    if(path.gain==0)return false;
    if(!voice(clip,point,path.gain*volume,range,now,0))return false;
    ++played;
    if(!clearLine)++occluded;
    if(path.reflection>0 && voice(clip,path.reflectionPoint,path.reflection*volume,range,now,path.delay)){
        ++reflections;lastReflectionGain=path.reflection*volume;lastReflectionDelay=path.delay;
    }
    return true;
}
void SpatialVoices::update(double now) {
    for(auto& v:voices)if(v.pending && now>=v.start){
        if(now<v.end && unity.alive(v.audio.get())){
            v.end+=now-v.start;
            unity.call(v.audio.get(),"Play");
        }
        v.pending=false;
    }
}
}
