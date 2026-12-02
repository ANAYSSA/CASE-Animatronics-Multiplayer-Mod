#include "case_game.h"
#include "../network/case_net.h"
#include "coop_station.hpp"
#include "detective.hpp"
#include "entry.hpp"
#include "pause_entry.hpp"
#include "pose_playback.hpp"
#include "life_ticket.hpp"
#include "recovery_policy.hpp"
#include "room_checkpoint.hpp"
#include "station_frame_rate.hpp"
#include "station_beam.hpp"
#include "vendor/json.hpp"
#include <atomic>
#include <chrono>
#include <cmath>
#include <limits>

namespace station {
using Json=nlohmann::json;
namespace {
uint64_t session(){static const uint64_t handle=case_net_new();return handle;}
std::atomic<int> selected{0}, needsRespawn{0};
std::atomic<bool> wantsRespawn{false},retryLaunch{false},stationReady{false},canSkip{false},skipRequested{false};
std::atomic<bool> pauseRecover{false}, checkpointAvailable{false};
using FrameReader = int (*)();
FrameReader frameTargetReader{};
double clockTime(){using namespace std::chrono;return duration<double>(steady_clock::now().time_since_epoch()).count();}
Json take(char* str){
    if(!str)return nullptr;
    std::unique_ptr<char,decltype(&case_net_free)> owner(str,&case_net_free);
    auto parsed=Json::parse(str,nullptr,false);return parsed.is_discarded()?Json(nullptr):parsed;
}
Json net(const Json& req){auto s=req.dump();return take(case_net_call(session(),s.c_str()));}
bool send(const char* op,const Json& data){return net({{"op",op},{"data",data.dump()}}).value("ok",false);}
Json xyz(Vec3 v){return {v.x,v.y,v.z};}
Json xyzw(Quat q){return {q.x,q.y,q.z,q.w};}
bool tuple(const Json& j,size_t size,float bound){
    if(!j.is_array()||j.size()!=size)return false;
    for(auto& cell:j)if(!cell.is_number()||!std::isfinite(cell.get<double>())||std::abs(cell.get<double>())>bound)return false;
    return true;
}
Vec3 vec(const Json& j){return {j[0].get<float>(),j[1].get<float>(),j[2].get<float>()};}
Quat quat(const Json& j){return {j[0].get<float>(),j[1].get<float>(),j[2].get<float>(),j[3].get<float>()};}
struct Actor : LifeTicket {
    SeatPresence presence;
    Vec3 position{};
    Quat rotation{};
    int outfit{}, story{-1},gesture{};
    int step{}, stepClip{};
    float bodyYaw{};
    GearState gear{};
    float feetOffset{-1.04f},height{2.4f};
    std::string killer,deniedCover;
    CoverPose cover;
    RespawnGrace grace;
    Vec3 spawnAt{};Quat spawnFacing{};
    bool moving{},running{},hidden{},ackCapable{};
    Json encode()const{Json result={{"p",xyz(position)},{"q",xyzw(rotation)},{"a",outfit},{"m",moving},{"r",running},{"h",hidden},{"d",dead},{"g",generation},{"pending",pending},{"ack",true},{"foot",feetOffset},{"height",height},{"cause",killer},{"story",story},{"gesture",gesture}};
        if(!cover.key.empty())result["cover"]={{"key",cover.key},{"feet",xyz(cover.feet)},{"inside",cover.inside},{"time",cover.clipTime}};
        if(!deniedCover.empty())result["deniedCover"]=deniedCover;
        if(pending){result["spawn"]=xyz(spawnAt);result["spawnQ"]=xyzw(spawnFacing);}
        result["bodyYaw"]=bodyYaw;result["tabletHeld"]=gear.tabletHeld;result["switch"]=gear.torchSwitch;
        result["gear"]=(gear.torchHeld?1:0)|(gear.torchOn?2:0)|(gear.tabletUp?4:0)|(gear.usingLock?8:0);
        if(gear.torchOn){
            result["power"]=gear.torchIntensity;
            if(gear.hasBeamAim)result["beam"]=xyzw(gear.beamRotation);
        }
        result["step"]=step;result["stepClip"]=stepClip;
        return result;
    }
    bool pose(const Json& j){
        if(!j.is_object()||!j.contains("p")||!j.contains("q")||!tuple(j["p"],3,10000)||!tuple(j["q"],4,1.01f))return false;
        auto q=quat(j["q"]);float n=q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w;
        if(n<.94f||n>1.06f)return false;
        for(const char* name:{"a","gear","step","stepClip","story","gesture"}){
            auto v=j.find(name);
            if(v!=j.end() && (!v->is_number_integer() || v->get<double>()<std::numeric_limits<int>::min() ||
                              v->get<double>()>std::numeric_limits<int>::max()))return false;
        }
        for(const char* name:{"bodyYaw","power","foot","height"}){
            auto v=j.find(name);if(v!=j.end() && !v->is_number())return false;
        }
        for(const char* name:{"ack","m","r","h","tabletHeld","switch"}){
            auto v=j.find(name);if(v!=j.end() && !v->is_boolean())return false;
        }
        const float yaw=j.value("bodyYaw",rig::yaw(q));
        if(!std::isfinite(yaw)||std::abs(yaw)>3.142f)return false;
        const int flags=j.value("gear",0);
        if(flags<0||flags>15)return false;
        GearState equipment{};
        equipment.torchHeld=(flags&1)!=0;equipment.torchOn=(flags&2)!=0;
        equipment.tabletUp=(flags&4)!=0;equipment.tabletHeld=j.value("tabletHeld",equipment.tabletUp);
        equipment.usingLock=(flags&8)!=0;equipment.torchSwitch=j.value("switch",equipment.torchOn);
        if(equipment.torchOn){
            equipment.torchIntensity=j.value("power",0.f);
            if(!std::isfinite(equipment.torchIntensity)||equipment.torchIntensity<0||equipment.torchIntensity>128)return false;
            if(j.contains("beam")){
                if(!tuple(j["beam"],4,1.01f))return false;
                auto b=quat(j["beam"]);float norm=b.x*b.x+b.y*b.y+b.z*b.z+b.w*b.w;
                if(norm<.94f||norm>1.06f)return false;
                equipment.hasBeamAim=true;equipment.beamRotation=b;
            }
        }
        int sequence=j.value("step",0),clip=j.value("stepClip",0);
        if(sequence<0||clip<0||clip>1535)return false;
        auto a=j.value("a",0);if(a<0||a>3)return false;
        float f=j.value("foot",-1.04f),h=j.value("height",2.4f);
        if(!std::isfinite(f)||!std::isfinite(h)||std::abs(f)>4||h<.3f||h>4.f)return false;
        CoverPose next;
        if(auto c=j.find("cover");c!=j.end()){
            if(!c->is_object()||!c->contains("key")||!(*c)["key"].is_string()||
               !c->contains("feet")||!tuple((*c)["feet"],3,10000)||!c->contains("inside")||!(*c)["inside"].is_boolean())return false;
            next.key=(*c)["key"].get<std::string>();
            if(next.key.empty()||next.key.size()>512)return false;
            auto time=c->find("time");
            if(time!=c->end()&&(!time->is_number()||time->get<double>()<0||time->get<double>()>15))return false;
            next.feet=vec((*c)["feet"]);next.inside=(*c)["inside"].get<bool>();next.clipTime=c->value("time",0.f);
        }
        cover=std::move(next);
        gear=equipment;bodyYaw=yaw;step=sequence;stepClip=clip;
        rotation=q;position=vec(j["p"]);outfit=a;feetOffset=f;height=h;
        story=j.value("story",-1);ackCapable=j.value("ack",false);gesture=j.value("gesture",0);moving=j.value("m",false);running=j.value("r",false);hidden=j.value("h",false);return true;
    }
};
class Match {
    Entry entry;
    CoopStation scene;
    PauseEntry pauseEntry;
    Json lastPanelSample;
    GearSource gearSource;
    StationBeam stationBeam;
    Ref own,controller,capsule;
    Ref retiringPlayer, lastAppliedPlayer;
    std::string roomId;
    bool reloading{},capRequested{};
    StoryRecovery storyRecovery;
    RoomCheckpoint checkpoint;
    bool sendInput(Json command){
        command["run"]=checkpoint.run;
        return send("command",command);
    }
    StationFrameRate frameBudget;
    int authoritativeStory{-1};
    double lastPublished{},lastPose{},nextDiagnostic{},stationElapsed{},netElapsed{};
    int netTicks{},unityFrameStart{-1},lastSampledFrame{-1};
    uint64_t publishedRevision{},appliedRevision{},skippedRevisions{},metricsSequence{};
    std::vector<float> frameTimes;
    Json sentWorld,sentPose;
    std::map<std::string,PosePlayback> playback;
    std::map<std::string,Actor> actors;
    CoverReservations seats;
    std::map<std::string,std::unique_ptr<Detective>> bodies;
    std::map<std::string,std::string> roster,displayNames;
    std::map<std::string,uint64_t> connections;
    uint64_t publishedMembership{},clientConnection{};
    bool launched{},attached{},host{},gated{},arrived{};
    std::string local;
    double nextNet{}, nextLookup{};
    Json pendingWorld;
    int generation{},launchAttempts{},interactionCount{};
    double retryAt{},lastPlacementAttempt{},nextAcknowledge{};
    void reset(){
        pauseEntry.clear();lastPanelSample=nullptr;
        checkpointAvailable=false;pauseRecover=false;
        frameBudget.release();
        if(gated && unity.alive(controller.get())){
            bool yes=true;unity.call(controller.get(),"StateControls","System.Boolean",{&yes});
        }
        stationBeam.clear();bodies.clear();actors.clear();seats={};gearSource.clear();scene.clear();own.reset();controller.reset();capsule.reset();generation=interactionCount=0;gated=false;
        playback.clear();connections.clear();publishedMembership=clientConnection=0;retiringPlayer.reset();capRequested=false;reloading=false;
        sentWorld=nullptr;sentPose=nullptr;lastPublished=lastPose=nextDiagnostic=0;unityFrameStart=-1;
        publishedRevision=appliedRevision=skippedRevisions=0;lastPlacementAttempt=nextAcknowledge=0;lastSampledFrame=-1;frameTimes.clear();stationElapsed=netElapsed=0;netTicks=0;authoritativeStory=-1;
        arrived=false;attached=launched=false;stationReady=false;canSkip=false;skipRequested=false;retryLaunch=false;launchAttempts=0;retryAt=0;needsRespawn=0;wantsRespawn=false;pendingWorld=nullptr;
    }
    bool reloadStation(){
        auto stale=unity.find("FPSPlayer(PC)");
        if(!stale || !entry.launch(true))return false;
        reset();retiringPlayer.reset(stale);reloading=true;launched=true;
        return true;
    }
    void attach(){
        auto go=unity.find("FPSPlayer(PC)");
        if(!go||!scene.attach(host))return;
        own.reset(unity.component(go,unity.game("PlayerHandler")));
        controller.reset(unity.component(go,unity.game("FirstPersonController")));
        capsule.reset(unity.component(go,unity.cls("UnityEngine.PhysicsModule.dll","UnityEngine","CapsuleCollider")));
        attached=own.id&&controller.id;stationReady.store(attached);
        if(attached){
            gearSource.attach(go);
            scene.set_listener_id(local);
            unity.note("CASE co-op attached to the police station");
            frameBudget.enter(frameTargetReader);
        }
    }
    Actor ownPose(){
        auto& u=unity;Actor me;me.ackCapable=true;
        auto body=u.transform(own.get()),cam=u.call(controller.get(),"get_PlayerCamera");
        me.position=u.value<Vec3>(u.call(body,"get_position"));
        if(capsule.id){
            struct Bounds{Vec3 center,extent;};
            auto bounds=u.value<Bounds>(u.call(capsule.get(),"get_bounds"));
            auto offset=bounds.center.y-bounds.extent.y-me.position.y;
            if(bounds.extent.y>.15f&&bounds.extent.y<=2.f&&std::abs(offset)<=4.f){
                me.feetOffset=offset;me.height=bounds.extent.y*2;
            }
        }
        me.rotation=u.value<Quat>(u.call(cam?u.transform(cam):body,"get_rotation"));
        me.bodyYaw=rig::yaw(u.value<Quat>(u.call(body,"get_rotation")));
        me.gear=gearSource.sample();
        me.gear.usingLock=scene.using_keypad();
        auto foot=scene.local_step();me.step=foot.sequence;me.stepClip=foot.clip;
        me.outfit=selected.load();me.moving=u.value<bool>(u.call(controller.get(),"IsMove"));
        me.running=u.value<bool>(u.call(controller.get(),"get_IsRunning"));
        // PlayerState literals in the supported station builds (verified against metadata).
        int state=u.value<int>(u.field(own.get(),"State"));
        me.hidden=state==3||state==4;
        me.cover=scene.local_cover(me.feetOffset);
        if(!me.cover.key.empty()){me.hidden=true;me.bodyYaw=me.cover.bodyYaw;}
        me.story=scene.story_index();me.gesture=interactionCount;
        return me;
    }
    void gateControls(bool lock){
        if(lock==gated)return;
        gated=lock;bool enable=!lock;unity.call(controller.get(),"StateControls","System.Boolean",{&enable});
    }
    void localLife(Actor& me){
        double now=clockTime();
        // The original game can report a death one snapshot before the host names its cause.
        // The scene deduplicates its presentation and releases it on respawn.
        if(me.dead && !me.pending && !me.killer.empty())scene.apply_death_effect(me.killer);
        gateControls(me.dead);needsRespawn=me.dead&&!me.pending&&scene.death_menu_ready();
        if(me.dead && !me.pending){
            // A reconnecting detective may have died after several earlier lives.
            // Adopt the ticket so the button can request the next life; retain the death gate.
            generation=me.generation;
            return;
        }
        if(me.needsPlacement(generation)){
            if(now-lastPlacementAttempt<.25)return;
            lastPlacementAttempt=now;
            if(!scene.respawn(me.pending?me.spawnAt:me.position,me.pending?me.spawnFacing:me.rotation,!me.pending)){needsRespawn=true;return;}
            generation=me.generation;
            // The stock respawn may have enabled controls. Wait until the host accepts placement.
            if(me.pending){gated=false;gateControls(true);}
        }
        if(me.pending && generation==me.generation && now>=nextAcknowledge){
            nextAcknowledge=now+.5;
            if(host){
                if(me.acknowledge(generation)){
                    me.position=unity.value<Vec3>(unity.call(unity.transform(own.get()),"get_position"));
                    me.rotation=me.spawnFacing;me.killer.clear();me.grace.start(now);scene.guard_local_spawn(me.grace.until);gateControls(false);needsRespawn=0;
                }
            }else{
                auto placed=unity.value<Vec3>(unity.call(unity.transform(own.get()),"get_position"));
                sendInput({{"k","placed"},{"g",generation},{"at",xyz(placed)}});
            }
        }
    }
    bool present(const std::string& id,const Actor& actor)const{
        if(!roster.count(id))return false;
        auto it=connections.find(id);
        return id==local || (it!=connections.end() && actor.presence.ready(it->second));
    }
    void discardPresentation(const std::string& id){
        playback.erase(id);bodies.erase(id);
    }
    void reserve_cover(const std::string& id,Actor& a){
        const auto key=a.cover.key;
        if(!a.hidden||key.empty()){
            seats.release(id);a.cover={};a.deniedCover.clear();return;
        }
        if(seats.admit(id,key,scene.cover_in_reach(a.cover,a.position)))a.deniedCover.clear();
        else {
            a.deniedCover=key;a.cover={};a.hidden=false;
            if(id==local)scene.leave_rejected_cover(key);
        }
    }
    void control(const std::string& id,const Json& command){
        if(!host||!attached||!roster.count(id)||!command.is_object()||checkpoint.restoring||!checkpoint.accepts(command))return;
        auto kind=command.value("k",std::string());auto found=actors.find(id);
        if(found==actors.end()){
            if(kind!="pose" || command.value("g",-1)!=0 || !command.contains("pose"))return;
            Actor first;if(!first.pose(command["pose"]))return;
            found=actors.emplace(id,std::move(first)).first;
        }
        auto& a=found->second;
        if(command.value("g",-1)!=a.generation)return;
        const bool personalReturn=kind=="returnToCheckpoint" && id!=local && present(id,a);
        if((personalReturn || (kind=="respawn" && a.dead)) && !a.pending){
            Vec3 spawn;Quat facing;
            if(!scene.safe_spawn(spawn,facing) || a.generation==std::numeric_limits<int>::max())return;
            a.dead=true;
            if(!a.request(command.value("g",-1)))return;
            a.spawnAt=spawn;a.spawnFacing=facing;
            seats.release(id);a.cover={};a.deniedCover.clear();
            if(!a.ackCapable){a.position=a.spawnAt;a.rotation=a.spawnFacing;}
            a.hidden=a.moving=a.running=false;
            if(id==local)localLife(a);
        }else if(kind=="placed" && id!=local && command.contains("at") && tuple(command["at"],3,10000)
                 && expectedPlacement(vec(command["at"]),a.spawnAt,a.spawnAt) && a.acknowledge(command.value("g",-1))){
            a.grace.start(clockTime());a.position=vec(command["at"]);a.rotation=a.spawnFacing;a.killer.clear();a.presence.confirm(connections.at(id));
        }else if(kind=="pose" && id!=local && a.pending && !a.ackCapable && command.contains("pose")){
            // Older clients report the new generation in their first pose after placement.
            Actor placed;
            if(!command.value("down",false) && placed.pose(command["pose"]) &&
               expectedPlacement(placed.position,a.spawnAt,a.spawnAt) && a.acknowledge(command.value("g",-1))){
                a.grace.start(clockTime());a.position=placed.position;a.rotation=a.spawnFacing;a.killer.clear();a.presence.confirm(connections.at(id));
            }
        }else if(kind=="pose" && id!=local && !a.dead && command.contains("pose")){
            if(!a.pose(command["pose"]))return;
            reserve_cover(id,a);
            a.presence.confirm(connections.at(id));
            if(command.contains("intents"))scene.accept(command["intents"],a.position,id);
        }else if(kind=="pose" && id!=local && a.dead && !a.pending && command.contains("pose")){
            // The first post-placement pose also makes an already-dead detective visible again.
            // Keep the host's position and killer until the original respawn has succeeded.
            Actor submitted;
            if(submitted.pose(command["pose"]))a.presence.confirm(connections.at(id));
        }
    }
    void observe(const std::string& id,const Actor& a,double stamp,double now){
        if(id==local || !roster.count(id))return;
        VisualPose v;
        v.feet=a.position;v.feet.y+=a.feetOffset;v.rotation=a.rotation;v.generation=a.generation;
        v.gesture=a.gesture;v.height=a.height;v.moving=a.moving;v.running=a.running;v.hidden=a.hidden;v.dead=a.dead;
        if(a.hidden&&!a.cover.key.empty()){
            v.feet=a.cover.feet;v.underTable=scene.cover_type(a.cover.key)==3;
        }
        v.gear=a.gear;v.bodyYaw=a.bodyYaw;
        playback[id].push(v,stamp,now);
    }
    void applyWorld(const Json& j,double now){
        if(!j.is_object()||j.value("format",0)!=1||!j.contains("actors")||!j["actors"].is_object())return;
        const auto run = j.find("run");
        if(run!=j.end() && !run->is_number_unsigned())return;
        const uint64_t incomingRun=run==j.end()?0:run->get<uint64_t>();
        if(incomingRun<checkpoint.run)return;
        if(incomingRun>checkpoint.run){
            // A rollback can land on the same objective with different doors, items and enemies.
            if(lastAppliedPlayer.id && lastAppliedPlayer.get()==own.get()){
                if(!reloadStation())return;
                checkpoint.run=incomingRun;
                return;
            }
            checkpoint.run=incomingRun;
        }
        auto rev=j.value("revision",uint64_t(0));
        if(rev && rev<=appliedRevision)return;
        if(appliedRevision && rev>appliedRevision+1)skippedRevisions+=rev-appliedRevision-1;
        appliedRevision=rev;
        if(lastAppliedPlayer.get()!=own.get())lastAppliedPlayer.reset(own.get());
        if(j.contains("station") && j["station"].is_object()){
            scene.apply(j["station"],j.value("t",now));
            authoritativeStory=scene.expected_story();
            if(!scene.awaiting_mission_result(scene.story_index(),authoritativeStory) &&
               storyRecovery.due(scene.story_index(),authoritativeStory,now)){
                bool accepted=reloadStation();
                storyRecovery.attempt(accepted,now);
                if(accepted)return;
            }
        }
        // A client joining mid-story can emerge from its own opening sequence in a
        // different room. Join the host's investigation before sending the first pose.
        if(!arrived){
            auto h=j["actors"].find(local);
            bool returning=h!=j["actors"].end();
            if(!returning)h=j["actors"].find("host");
            Actor guide;
            if(h!=j["actors"].end() && guide.pose(*h)){
                auto here=unity.value<Vec3>(unity.call(unity.transform(own.get()),"get_position"));
                auto dest=guide.position;auto facing=guide.rotation;
                if(!returning && (guide.hidden||h->value("d",false))){dest=scene.spawn();facing=scene.spawn_rotation();}
                float x=dest.x-here.x,y=dest.y-here.y,z=dest.z-here.z;
                if((returning && h->value("d",false)) || x*x+y*y+z*z<=9.f){
                    arrived=true;
                    if(returning && !h->value("d",false))generation=h->value("g",generation);
                }else if(scene.respawn(dest,facing)){
                    arrived=true;
                    if(returning)generation=h->value("g",generation);
                }else{
                    lastPlacementAttempt=now;
                }
            }
        }
        for(auto it=j["actors"].begin();it!=j["actors"].end();++it){
            if(!roster.count(it.key()))continue;
            if(it.key()!=local && !it.value().value("ready",true)){
                discardPresentation(it.key());
                if(auto a=actors.find(it.key());a!=actors.end()){a->second.cover={};a->second.hidden=false;}
                continue;
            }
            Actor a;
            if(!a.pose(it.value()))continue;
            a.generation=it.value().value("g",0);a.dead=it.value().value("d",false);a.pending=it.value().value("pending",false);
            if(a.pending){
                const auto& raw=it.value();
                if(!raw.contains("spawn") || !tuple(raw["spawn"],3,10000) || !raw.contains("spawnQ") || !tuple(raw["spawnQ"],4,1.01f))continue;
                a.spawnAt=vec(raw["spawn"]);a.spawnFacing=quat(raw["spawnQ"]);
            }
            a.killer=it.value().value("cause",std::string());
            if(it.key()==local){
                auto denied=it.value().find("deniedCover");
                if(denied!=it.value().end() && denied->is_string())scene.leave_rejected_cover(denied->get<std::string>());
            }
            actors[it.key()]=a;if(it.key()==local)localLife(a);
            else observe(it.key(),a,j.value("t",now),now);
        }
    }
    void present_covers(){
        std::map<std::string,CoverPose> covers;
        for(const auto& [id,a]:actors)
            if(id!=local&&roster.count(id)&&(!host||present(id,a))&&a.hidden&&!a.dead&&!a.cover.key.empty())
                covers.emplace(a.cover.key,a.cover);
        scene.present_covers(covers);
    }
    void render(const char* directory,double now){
        if(playback.empty()){stationBeam.present(gearSource.originalShaderLight(),nullptr);return;}
        auto cam=unity.stat(unity.core("Camera"),"get_main");
        auto look=unity.value<Quat>(unity.call(unity.transform(cam),"get_rotation"));
        auto stock=gearSource.originalShaderLight();
        const bool borrow=stationBeam.available(stock);
        Detective* principal=nullptr;
        for(auto& [id,track]:playback){
            auto person=roster.find(id);if(person==roster.end())continue;
            auto& body=bodies[id];if(!body)body=std::make_unique<Detective>();
            auto& a=actors[id];
            auto pose=track.sample(now);
            body->update(directory,a.outfit,displayNames.at(id),pose,look,now,gearSource);
            if(borrow && !principal && body->activeBeam())principal=body.get();
        }
        const bool usesOriginal=stationBeam.present(stock,principal?principal->activeBeam():nullptr);
        for(auto& entry:bodies)if(entry.second)entry.second->setSurfacePass(!usesOriginal || entry.second.get()!=principal);
    }
    void diagnostic(double now){
        if(now<nextDiagnostic)return;
        int frame=unity.value<int>(unity.stat(unity.core("Time"),"get_frameCount"),-1);
        if(unityFrameStart>=0 && frame>=unityFrameStart && stationElapsed>0 && unity.log){
            double seconds=now-stationElapsed;
            int frames=frame-unityFrameStart;
            Json info={{"role",host?"host":"guest"},{"durationSec",seconds},{"frames",frames},
                       {"fps",frames/seconds},{"networkTickHz",netTicks/seconds},
                       {"frameMs",frames?Json(seconds*1000/frames):Json(nullptr)},
                       {"adapterNetTickMs",netTicks?netElapsed*1000/netTicks:0},
                       {"worldRevision",host?publishedRevision:appliedRevision},{"coalescedRevisions",skippedRevisions},
                       {"story",scene.story_index()},{"hostStory",host?scene.story_index():authoritativeStory},
                       {"transport",net({{"op","metrics"}}).value("metrics",Json::object())}};
            Json clients=Json::object();for(const auto& [id,a]:actors)if(roster.count(id))clients[id]=a.story;
            info["playerStory"]=std::move(clients);
            info["station"]=scene.diagnostics();
            Json localMetrics={{"op","localPanelMetrics"},{"fps",double(frames)/seconds},{"tickHz",double(netTicks)/seconds}};
            if(!host && appliedRevision>0)localMetrics["localWorldDifferences"]=info["station"]["mismatches"];
            net(localMetrics);
            info["sourceGear"]=gearSource.diagnostics();
            info["partnerUsesStationShader"]=stationBeam.assigned();
            Json equipment=Json::object();
            for(const auto& [id,actor]:actors){
                if(!roster.count(id))continue;
                auto& item=equipment[id];
                item={{"torchHeld",actor.gear.torchHeld},{"torchOn",actor.gear.torchOn},
                      {"tabletHeld",actor.gear.tabletHeld},{"tabletUp",actor.gear.tabletUp},{"usingLock",actor.gear.usingLock},
                      {"power",actor.gear.torchIntensity},{"stride",actor.step}};
                auto remote=bodies.find(id);
                if(remote!=bodies.end() && remote->second)item["rendered"]=remote->second->gearDiagnostics();
            }
            info["equipment"]=std::move(equipment);
            if(!frameTimes.empty()){
                std::sort(frameTimes.begin(),frameTimes.end());
                info["frameMsP95"]=frameTimes[(frameTimes.size()-1)*95/100];
                info["frameMsMax"]=frameTimes.back();info["sampledFrames"]=frameTimes.size();
            }
            info["displayHz"]=frameBudget.displayHz;
            info["framePolicy"]=frameBudget.diagnostics();
            info["coopFrameTarget"]=frameBudget.requested()?Json(frameBudget.requested()):Json(nullptr);
            if(frameBudget.requested() && !frameTimes.empty()){
                auto restore=frameBudget.sample(frames/seconds,frameTimes[(frameTimes.size()-1)*95/100]);
                if(restore){
                    info["restoredFrameTarget"]=*restore;
                }
            }
            auto record=info.dump(-1,' ',true);
            constexpr size_t chunk=3400; // Fits Android logcat's individual record limit.
            if(record.size()<=chunk)unity.log(("CASE metrics "+record).c_str());
            else{
                ++metricsSequence;
                const size_t total=(record.size()+chunk-1)/chunk;
                for(size_t i=0;i<total;++i){
                    auto header="CASE metrics-part "+std::to_string(metricsSequence)+" "+std::to_string(i+1)+"/"+std::to_string(total)+" ";
                    unity.log((header+record.substr(i*chunk,chunk)).c_str());
                }
            }
        }
        frameTimes.clear();unityFrameStart=frame;stationElapsed=now;netTicks=0;netElapsed=0;nextDiagnostic=now+5;
    }
public:
    void tick(const char* directory,void(*open)(),double now){
        if(!attached)entry.tick(now,open);
        else pauseEntry.tick(now,open);
        if(attached){
            auto time=unity.core("Time");
            int frame=unity.value<int>(unity.stat(time,"get_frameCount"),-1);
            if(frame>=0 && frame!=lastSampledFrame){
                float ms=unity.value<float>(unity.stat(time,"get_unscaledDeltaTime"))*1000;
                if(ms>0 && std::isfinite(ms) && frameTimes.size()<2048)frameTimes.push_back(ms);
                lastSampledFrame=frame;
            }
        }
        if(attached && scene.sample_interaction() && interactionCount<std::numeric_limits<int>::max())++interactionCount;
        if(now<nextNet){if(attached)render(directory,now);return;}
        // Retain the schedule across rendering jitter without catch-up bursts.
        nextNet=std::max(nextNet+.1,now+.001);
        auto reply=net({{"op","state"},{"brief",true}});
        if(!reply.contains("state"))return;
        const auto& st=reply["state"];
        if(!st.value("connected",false)||!st.value("started",false)){if(launched||attached)reset();return;}
        const auto incomingRoom=st.value("roomId",std::string());
        if(incomingRoom!=roomId){
            reset();lastAppliedPlayer.reset();roomId=incomingRoom;storyRecovery={};checkpoint={};
            if(unity.find("FPSPlayer(PC)")){reloading=true;}
        }
        host=st.value("host",false);local=st.value("localId",std::string());
        const auto connection=st.value("connection",uint64_t(0));
        if(!host && clientConnection!=connection){
            // A fast reconnect need not expose an intermediate disconnected tick.
            // Place from the new authoritative ticket before sending anything from this scene.
            scene.reconnect_listener_sound();
            clientConnection=connection;arrived=false;capRequested=false;sentPose=nullptr;pendingWorld=nullptr;
            appliedRevision=0;generation=0;needsRespawn=0;wantsRespawn=false;lastPose=lastPlacementAttempt=nextAcknowledge=0;
        }
        if(!host&&!capRequested){capRequested=net({{"op","enableMetrics"}}).value("ok",false);}
        std::map<std::string,std::string> currentRoster;
        std::map<std::string,uint64_t> sockets;
        for(auto& person:st["players"])if(person.value("online",false)){
            auto id=person["id"].get<std::string>();
            currentRoster[id]=person["name"].get<std::string>();
            if(host)sockets[id]=person.value("connection",uint64_t(0));
        }
        if(host && sockets!=connections){
            for(const auto& [id,prior]:connections){
                auto current=sockets.find(id);
                if(current==sockets.end() || current->second!=prior){
                    discardPresentation(id);scene.forget_actor_sound(id);
                    seats.release(id);
                    if(auto a=actors.find(id);a!=actors.end()){a->second.cover={};a->second.hidden=false;}
                }
            }
            connections=std::move(sockets);
        }
        if(currentRoster!=roster){
            roster=std::move(currentRoster);displayNames=roster;
            std::map<std::string,int> counts;
            for(const auto& pair:roster)++counts[pair.second];
            for(auto& [id,name]:displayNames)if(counts[name]>1)name+=" · "+id.substr(0,6);
        }
        if(attached&&!unity.alive(own.get())){
            // Stock scene transitions may replace the player's Unity object. Keep the LAN room.
            frameBudget.release();
            stationBeam.clear();gearSource.clear();bodies.clear();playback.clear();own.reset();controller.reset();capsule.reset();scene.clear();
            arrived=attached=false;stationReady=false;canSkip=false;gated=false;needsRespawn=0;
            launched=false;nextLookup=0;
        }
        if(reloading){
            if(!retiringPlayer.id && unity.find("FPSPlayer(PC)")){
                if(now>=nextLookup){nextLookup=now+.5;reloadStation();}
                return;
            }
            if(retiringPlayer.id && unity.alive(retiringPlayer.get()))return;
            // The old scene can finish unloading before the loader accepts our request.
            retiringPlayer.reset();reloading=false;nextLookup=0;
        }
        if(!attached&&now>=nextLookup){
            nextLookup=now+.5;attach();
            bool manual=retryLaunch.exchange(false);
            if(!attached && (manual || !launched || (launchAttempts<2 && now>=retryAt)) && entry.launch()){
                launched=true;++launchAttempts;retryAt=now+8;
            }
        }
        for(int i=0;i<64;i++){
            auto e=take(case_net_next(session()));if(e.is_null())break;
            auto kind=e.value("kind",std::string());
            if(kind=="command"||kind=="world"){
                auto data=Json::parse(e.value("data",std::string()),nullptr,false);
                if(data.is_discarded())continue;
                if(kind=="world"&&!host)pendingWorld=std::move(data);
                if(kind=="command"){
                    auto id=e.value("player",std::string());
                    auto socket=connections.find(id);
                    if(socket!=connections.end() && socket->second==e.value("connection",uint64_t(0)))control(id,data);
                }
            }
        }
        if(!attached)return;
        ++netTicks;
        if(pauseRecover.exchange(false)){
            if(host && checkpoint.available()){
                auto previous=scene.capture();
                if(reloadStation()){
                    checkpoint.beginRestore(std::move(previous),now);
                    return;
                }
            }else if(!host && arrived){
                sendInput({{"k","returnToCheckpoint"},{"g",generation}});
            }
        }
        if(host && checkpoint.restoring){
            const auto& target=checkpoint.target();
            const int wanted=target.at("story").get<int>();
            if(scene.story_index()>0)scene.apply(target,0,true);
            const int actual=scene.story_index();
            Vec3 spawn{};Quat facing{};
            const bool placed=actual==wanted && scene.safe_spawn(spawn,facing) && scene.respawn(spawn,facing,false);
            if(!placed){
                if(actual<=wanted && !checkpoint.expired(now,actual))return;
                if(checkpoint.useFallback(now) && reloadStation()){
                    net({{"op","checkpointNotice"},{"name","fallback"}});
                    return;
                }
                unity.note("CASE co-op checkpoint unreachable; resuming the live station");
            }
            net({{"op","checkpointNotice"},{"name",placed ? (checkpoint.fallback?"restoredPrevious":"restored") : "failed"}});
            if(placed){
                auto& grace=actors[local].grace;
                grace.start(now);
                scene.guard_local_spawn(grace.until);
            }
            checkpoint.finishRestore();
            sentWorld=nullptr;
        }
        canSkip=host&&scene.can_skip_intro();
        if(skipRequested.exchange(false)&&canSkip && scene.skip_intro())canSkip=false;
        if(wantsRespawn.exchange(false) && (host||arrived)){
            Json req={{"k","respawn"},{"g",generation}};
            if(host){req["run"]=checkpoint.run;control(local,req);}else sendInput(req);
        }
        for(auto i=playback.begin();i!=playback.end();){if(!roster.count(i->first)){bodies.erase(i->first);i=playback.erase(i);}else ++i;}
        if(host){
            Actor captured=ownPose();auto& previous=actors[local];
            if(!previous.pending && previous.generation<=generation){
                captured.grace=previous.grace;
                captured.dead=previous.dead||(!captured.grace.active(now)&&scene.local_dead());captured.killer=previous.killer;
                if(!captured.dead)reserve_cover(local,captured);
                captured.generation=previous.generation;previous=captured;
            }
            std::map<std::string,Vec3> living,hiding;
            std::map<std::string,std::string> coverKeys;
            std::set<std::string> protectedActors;
            for(const auto& x:actors){
                if(x.second.dead||x.second.pending||!present(x.first,x.second))continue;
                if(x.second.grace.active(now))protectedActors.insert(x.first);
                if(x.second.hidden && !x.second.cover.key.empty()){
                    hiding[x.first]=x.second.cover.feet;
                    coverKeys.emplace(x.first,x.second.cover.key);
                }
                else (x.second.hidden?hiding:living)[x.first]=x.second.position;
            }
            scene.target(living,local,hiding,coverKeys,protectedActors);
            for(auto& [id,enemy]:scene.take_kills()){
                auto found=actors.find(id);
                if(found==actors.end()||!present(id,found->second)||found->second.pending||found->second.grace.active(now)||!found->second.killer.empty())continue;
                actors[id].dead=true;actors[id].killer=enemy;
                scene.witness_death(enemy,id,actors[id].cover.key.empty()?actors[id].position:actors[id].cover.feet,actors[id].hidden);
                seats.release(id);
            }
            localLife(actors[local]);
            Json poses=Json::object();
            for(auto& [id,a]:actors)if(roster.count(id)){
                if(!present(id,a)){
                    // Keep the returning player's own placement and life ticket. Other peers
                    // suppress its body, equipment and authored world effects until ready.
                    auto seat=a.encode();seat["ready"]=false;seat["h"]=true;seat["m"]=false;seat["r"]=false;
                    poses[id]=std::move(seat);continue;
                }
                bool muted=a.dead||a.pending||a.hidden;
                scene.actor_step(id,a.step,a.stepClip,a.position,muted,id==local);
                scene.actor_gear(id,a.gear.torchSwitch,a.gear.tabletUp,a.position,muted,id==local);
                poses[id]=a.encode();observe(id,a,now,now);
            }
            present_covers();
            Json station=scene.capture();
            checkpoint.remember(scene.checkpoint_marker(),station);
            checkpointAvailable=checkpoint.available();
            Json world={{"format",1},{"run",checkpoint.run},{"actors",std::move(poses)},{"station",std::move(station)}};
            const auto membership=st.value("membership",uint64_t(0));
            if(membership!=publishedMembership || world!=sentWorld || now-lastPublished>=1){
                world["t"]=now;world["revision"]=publishedRevision+1;
                Json latestPanel={{"story",scene.story_index()},{"actors",Json::object()}};
                for(const auto& [id,a]:actors)if(roster.count(id))
                    latestPanel["actors"][id]={{"look",a.outfit},{"ready",present(id,a)},{"dead",a.dead},{"pending",a.pending},{"story",a.story}};
                Json publish={{"op","world"},{"data",world.dump()},{"membership",membership}};
                if(latestPanel!=lastPanelSample||membership!=publishedMembership)publish["panelSample"]=latestPanel;
                if(net(publish).value("ok",false)){
                    lastPanelSample=std::move(latestPanel);
                    publishedMembership=membership;++publishedRevision;lastPublished=now;
                    world.erase("t");world.erase("revision");sentWorld=std::move(world);
                }
            }
        }else{
            auto intents=scene.local_intents();
            if(!pendingWorld.is_null()){auto w=std::move(pendingWorld);pendingWorld=nullptr;applyWorld(w,now);}
            if(!attached||!arrived)return;
            present_covers();
            auto me=ownPose();
            Json pose=me.encode();
            if(pose!=sentPose || !intents.empty() || now-lastPose>=1){
                if(sendInput({{"k","pose"},{"g",generation},{"pose",pose},{"intents",std::move(intents)}})){
                    sentPose=std::move(pose);lastPose=now;
                }
            }
        }
        netElapsed+=clockTime()-now;
        diagnostic(now);render(directory,now);
    }
};
}
}
using namespace station;
extern "C" uint64_t case_game_session(){return session();}
extern "C" void case_game_appearance(int index){selected=index>=0&&index<4?index:0;}
extern "C" int case_game_can_skip_intro(){return canSkip.load()?1:0;}
extern "C" void case_game_skip_intro(){skipRequested=true;}
extern "C" void case_game_respawn(){wantsRespawn=true;}
extern "C" void case_game_pause_recover(){pauseRecover=true;}
extern "C" int case_game_has_checkpoint(){return checkpointAvailable.load()?1:0;}
extern "C" void case_game_retry_launch(){retryLaunch=true;}
extern "C" int case_game_station_attached(){return stationReady.load()?1:0;}
extern "C" int case_game_needs_respawn(){return needsRespawn.load();}
extern "C" void case_game_tick(void*(*resolve)(const char*),const char* directory,void(*open)(),void(*log)(const char*)){
    try{
        unity.log=log;if(!unity.load(resolve))return;
#if defined(__ANDROID__)
        // Both builds strip the managed getter. Android's Unity player retains the original native
        // binding; changing the cap is optional and requires a working getter for restoration.
        static const bool readFrameTargetAvailable=[](void* (*symbols)(const char*)){
            using ResolveCall = void* (*)(const char*);
            auto resolveCall=reinterpret_cast<ResolveCall>(symbols("il2cpp_resolve_icall"));
            if(resolveCall)frameTargetReader=reinterpret_cast<FrameReader>(resolveCall("UnityEngine.Application::get_targetFrameRate"));
            return frameTargetReader!=nullptr;
        }(resolve);
        (void)readFrameTargetAvailable;
#endif
        static auto* match=new Match();
        match->tick(directory?directory:"",open,clockTime());
    }catch(const std::exception& error){unity.note(std::string("CASE co-op tick: ")+error.what());}
}
