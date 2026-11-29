#pragma once
#include "scene_api.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>

namespace station {
enum class SoundKind {step, gear, switchClick, pickup, enemyStep, attack, door};
struct StationSound {
    uint64_t id{};
    double time{};
    SoundKind kind{};
    std::string actor, object;
    int clip{};
    Vec3 position{};
};
struct SoundJournal {
    std::deque<StationSound> events;
    uint64_t last{};
    void publish(StationSound sound) {
        sound.id=++last;
        while (!events.empty() && (events.size()>=64 || sound.time-events.front().time>3.0))
            events.pop_front();
        events.push_back(std::move(sound));
    }
};
// Worlds travel over TCP but can coalesce before write. Each world retains a short
// tail of ordered events. Joining/rejoining establishes a cursor without replaying history.
struct SoundCursor {
    bool initialized{};
    uint64_t last{}, missed{}, expired{};
    void reconnect(){initialized=false;}
    template<class Play>
    void receive(const std::deque<StationSound>& events,uint64_t head,double hostNow,Play play) {
        if(!initialized){last=head;initialized=true;return;}
        if(head<=last)return;
        if(!events.empty() && events.front().id>last+1)missed+=events.front().id-last-1;
        for(const auto& e:events){
            if(e.id<=last || e.id>head)continue;
            last=e.id;
            const double age=hostNow-e.time;
            const double ttl=e.kind==SoundKind::attack?2.5:1.1;
            if(age>=-.05 && age<=ttl)play(e);else ++expired;
        }
        last=head;
    }
};
struct StepInput {
    int seen{-1};
    double lastTime{-1};
    bool consume(int sequence,int clip,double now,bool muted) {
        if(sequence<0 || clip<0 || clip>=1536 || sequence==seen)return false;
        if(sequence<seen){seen=sequence;return false;} // A returning station has a new local counter.
        const int previous=seen;
        seen=sequence;
        if(previous<0 || muted || now-lastTime<.14)return false;
        lastTime=now;
        return true;
    }
};
struct PlayerSoundInput {
    StepInput step;
    int gear{-1};
    int gearChanges(bool torch,bool tablet,bool muted){
        int old=gear;
        gear=muted?-1:(int(torch)|(int(tablet)<<1));
        return old<0||gear<0?0:old^gear;
    }
};
struct AcousticBox {
    Vec3 center, extents;
    bool contains(Vec3 point) const {
        // Footstep and ear anchors can sit a few cm above/below the room trigger.
        return std::abs(point.x-center.x)<=extents.x+.12f &&
               std::abs(point.y-center.y)<=extents.y+.08f &&
               std::abs(point.z-center.z)<=extents.z+.12f;
    }
    float volume() const {return extents.x*extents.y*extents.z;}
};
struct AcousticRoom {
    std::vector<AcousticBox> boxes;
    float smallestBox(Vec3 p)const {
        float size=INFINITY;
        for(const auto& b:boxes)if(b.contains(p))size=std::min(size,b.volume());
        return size;
    }
    bool contains(Vec3 p)const{return std::isfinite(smallestBox(p));}
    std::pair<float,float> walls(Vec3 p,bool x)const{
        const float along=x?p.x:p.z,cross=x?p.z:p.x;
        float lo=along,hi=along;
        // A few authored trigger pieces have a narrow seam. Follow the contiguous
        // line through pieces in this same room; never treat an internal face as a wall.
        for(size_t i=0;i<boxes.size();++i){
            const float beforeLo=lo,beforeHi=hi;
            for(const auto& b:boxes){
                if(std::abs(p.y-b.center.y)>b.extents.y+.08f ||
                   std::abs(cross-(x?b.center.z:b.center.x))>(x?b.extents.z:b.extents.x)+.12f)continue;
                const float c=x?b.center.x:b.center.z,e=x?b.extents.x:b.extents.z;
                if(c-e>hi+.25f || c+e<lo-.25f)continue;
                lo=std::min(lo,c-e);hi=std::max(hi,c+e);
            }
            if(beforeLo==lo && beforeHi==hi)break;
        }
        return {lo,hi};
    }
};
struct AcousticPath {float gain{},reflection{},delay{};Vec3 reflectionPoint{};};
inline AcousticPath acousticPath(Vec3 emit,Vec3 listener,float range,bool clear,const AcousticRoom* sourceRoom,const AcousticRoom* listenerRoom) {
    AcousticPath path;
    const float dx=listener.x-emit.x,dy=listener.y-emit.y,dz=listener.z-emit.z;
    const float distance=std::sqrt(dx*dx+dy*dy+dz*dz);
    if(distance>=range || !std::isfinite(distance))return path;
    path.gain=std::clamp((range-distance)/(range*.22f),0.f,1.f);
    if(!clear)path.gain*=sourceRoom && listenerRoom && sourceRoom!=listenerRoom?.20f:.31f;
    if(!sourceRoom || sourceRoom!=listenerRoom || !clear)return path;
    float shortest=range;
    for(bool x:{true,false}){
        const auto limits=sourceRoom->walls(emit,x);
        for(float wall:{limits.first,limits.second}){
            Vec3 image=emit;
            if(x)image.x=2*wall-emit.x;
            else image.z=2*wall-emit.z;
            const float xx=image.x-listener.x, zz=image.z-listener.z;
            const float reflected=std::sqrt(xx*xx+dy*dy+zz*zz);
            if(reflected-distance<1.f || reflected>=shortest)continue;
            shortest=reflected;
            path.reflectionPoint=image;
            path.reflection=.12f*path.gain;
            path.delay=std::clamp((reflected-distance)/343.f,.006f,.10f);
        }
    }
    return path;
}
class SpatialVoices {
    struct Voice {Ref owner,audio;double start{},end{};bool pending{};};
    std::array<Voice,24> voices;
    Method playWithSampleDelay{};
    std::vector<AcousticRoom> rooms;
    const AcousticRoom* room(Vec3 p)const;
    bool voice(Obj clip,Vec3 point,float volume,float range,double now,double delay);
  public:
    unsigned played{},occluded{},reflections{},scheduledReflections{},dropped{},volumeCount{};
    float lastReflectionGain{},lastReflectionDelay{};
    size_t room_count()const{return rooms.size();}
    void attach(const std::map<Obj,std::vector<Obj>>& boxes);
    void clear();
    void update(double now);
    bool play(Obj clip,Vec3 position,Vec3 listener,float volume,float range,bool clearLine,double now);
};
}
