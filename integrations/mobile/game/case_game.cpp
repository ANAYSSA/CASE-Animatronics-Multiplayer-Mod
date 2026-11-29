#include "case_game.h"
#include "../network/case_net.h"
#include "coop_station.hpp"
#include "detective.hpp"
#include "entry.hpp"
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
std::atomic<bool> wantsRespawn{false},retryLaunch{false},stationReady{false};
double clockTime(){using namespace std::chrono;return duration<double>(steady_clock::now().time_since_epoch()).count();}
Json take(char* str){
    if(!str)return nullptr;
    std::unique_ptr<char,decltype(&case_net_free)> owner(str,&case_net_free);
    auto parsed=Json::parse(str,nullptr,false);return parsed.is_discarded()?Json(nullptr):parsed;
}
Json net(const Json& req){auto s=req.dump();return take(case_net_call(session(),s.c_str()));}
void send(const char* op,const Json& data){net({{"op",op},{"data",data.dump()}});}
Json xyz(Vec3 v){return {v.x,v.y,v.z};}
Json xyzw(Quat q){return {q.x,q.y,q.z,q.w};}
bool tuple(const Json& j,size_t size,float bound){
    if(!j.is_array()||j.size()!=size)return false;
    for(auto& cell:j)if(!cell.is_number()||!std::isfinite(cell.get<double>())||std::abs(cell.get<double>())>bound)return false;
    return true;
}
Vec3 vec(const Json& j){return {j[0].get<float>(),j[1].get<float>(),j[2].get<float>()};}
Quat quat(const Json& j){return {j[0].get<float>(),j[1].get<float>(),j[2].get<float>(),j[3].get<float>()};}
struct Actor {
    Vec3 position{};
    Quat rotation{};
    int outfit{}, generation{};
    bool moving{},running{},hidden{},dead{};
    Json encode()const{return {{"p",xyz(position)},{"q",xyzw(rotation)},{"a",outfit},{"m",moving},{"r",running},{"h",hidden},{"d",dead},{"g",generation}};}
    bool pose(const Json& j){
        if(!j.is_object()||!j.contains("p")||!j.contains("q")||!tuple(j["p"],3,10000)||!tuple(j["q"],4,1.01f))return false;
        auto q=quat(j["q"]);float n=q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w;
        if(n<.94f||n>1.06f)return false;
        auto a=j.value("a",0);if(a<0||a>3)return false;
        rotation=q;position=vec(j["p"]);outfit=a;moving=j.value("m",false);running=j.value("r",false);hidden=j.value("h",false);return true;
    }
};
class Match {
    Entry entry;
    CoopStation scene;
    Ref own,controller,capsule;
    float feetOffset{};
    std::map<std::string,Actor> actors;
    std::map<std::string,std::unique_ptr<Detective>> bodies;
    std::map<std::string,std::string> roster;
    bool launched{},attached{},host{},gated{},arrived{};
    std::string local;
    double nextNet{}, nextLookup{};
    Json pendingWorld;
    int generation{},launchAttempts{};
    double retryAt{};
    void reset(){
        if(gated && unity.alive(controller.get())){
            bool yes=true;unity.call(controller.get(),"StateControls","System.Boolean",{&yes});
        }
        bodies.clear();actors.clear();scene.clear();own.reset();controller.reset();capsule.reset();feetOffset=0;generation=0;gated=false;
        arrived=false;attached=launched=false;stationReady=false;retryLaunch=false;launchAttempts=0;retryAt=0;needsRespawn=0;wantsRespawn=false;pendingWorld=nullptr;
    }
    void attach(){
        auto go=unity.find("FPSPlayer(PC)");
        if(!go||!scene.attach(host))return;
        own.reset(unity.component(go,unity.game("PlayerHandler")));
        controller.reset(unity.component(go,unity.game("FirstPersonController")));
        capsule.reset(unity.component(go,unity.cls("UnityEngine.PhysicsModule.dll","UnityEngine","CapsuleCollider")));
        attached=own.id&&controller.id;stationReady.store(attached);
        if(attached)unity.note("CASE co-op attached to the police station");
    }
    Actor ownPose(){
        auto& u=unity;Actor me;
        auto body=u.transform(own.get()),cam=u.call(controller.get(),"get_PlayerCamera");
        me.position=u.value<Vec3>(u.call(body,"get_position"));
        if(capsule.id){
            struct Bounds{Vec3 center,extent;};
            auto bounds=u.value<Bounds>(u.call(capsule.get(),"get_bounds"));
            auto offset=bounds.center.y-bounds.extent.y-me.position.y;
            if(bounds.extent.y>.1f&&offset>=-3.f&&offset<=.15f)feetOffset=offset;
        }
        me.rotation=u.value<Quat>(u.call(cam?u.transform(cam):body,"get_rotation"));
        me.outfit=selected.load();me.moving=u.value<bool>(u.call(controller.get(),"IsMove"));
        me.running=u.value<bool>(u.call(controller.get(),"get_IsRunning"));
        // PlayerState literals in the supported station builds (verified against metadata).
        int state=u.value<int>(u.field(own.get(),"State"));
        me.hidden=state==3||state==4;
        return me;
    }
    void localLife(const Actor& me){
        if(me.generation>generation){generation=me.generation;scene.respawn(me.position,me.rotation);}
        if(me.dead!=gated){gated=me.dead;bool en=!gated;unity.call(controller.get(),"StateControls","System.Boolean",{&en});}
        needsRespawn=me.dead?1:0;
    }
    void control(const std::string& id,const Json& command){
        if(!host||!attached||!roster.count(id)||!command.is_object())return;
        std::string kind=command.value("k",std::string());auto& a=actors[id];
        if(command.value("g",-1)!=a.generation)return;
        if(kind=="respawn" && a.dead){
            a.position=scene.spawn();a.rotation=scene.spawn_rotation();a.dead=a.hidden=a.moving=a.running=false;
            if(a.generation<std::numeric_limits<int>::max())++a.generation;
            if(id==local)localLife(a);
        }else if(kind=="pose" && id!=local && !a.dead && command.contains("pose")){
            if(!a.pose(command["pose"]))return;
            if(command.value("down",false)){a.dead=true;return;}
            if(command.contains("intents"))scene.accept(command["intents"],a.position);
        }
    }
    void applyWorld(const Json& j){
        if(!j.is_object()||j.value("format",0)!=1||!j.contains("actors")||!j["actors"].is_object())return;
        if(j.contains("station")&&j["station"].is_object())scene.apply(j["station"]);
        // A client joining mid-story can emerge from its own opening sequence in a
        // different room. Join the host's investigation before sending the first pose.
        if(!arrived){
            auto h=j["actors"].find("host");
            Actor guide;
            if(h!=j["actors"].end() && guide.pose(*h)){
                auto here=unity.value<Vec3>(unity.call(unity.transform(own.get()),"get_position"));
                auto dest=guide.position;auto facing=guide.rotation;
                if(guide.hidden||h->value("d",false)){dest=scene.spawn();facing=scene.spawn_rotation();}
                float x=dest.x-here.x,y=dest.y-here.y,z=dest.z-here.z;
                if(x*x+y*y+z*z>9.f)scene.respawn(dest,facing);
                arrived=true;
            }
        }
        for(auto it=j["actors"].begin();it!=j["actors"].end();++it){
            if(!roster.count(it.key()))continue;
            Actor a;
            if(!a.pose(it.value()))continue;
            a.generation=it.value().value("g",0);a.dead=it.value().value("d",false);
            actors[it.key()]=a;if(it.key()==local)localLife(a);
        }
    }
public:
    void tick(const char* directory,void(*open)(),double now){
        entry.tick(now,open);
        if(now<nextNet)return;
        nextNet=now+.1;
        auto reply=net({{"op","state"},{"brief",true}});
        if(!reply.contains("state"))return;
        const auto& st=reply["state"];
        if(!st.value("connected",false)||!st.value("started",false)){if(launched||attached)reset();return;}
        host=st.value("host",false);local=st.value("localId",std::string());
        roster.clear();
        for(auto& person:st["players"])if(person.value("online",false))roster[person["id"].get<std::string>()]=person["name"].get<std::string>();
        if(attached&&!unity.alive(own.get())){reset();net({{"op","leave"}});return;}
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
                if(kind=="command")control(e.value("player",std::string()),data);
            }
        }
        if(!attached)return;
        if(wantsRespawn.exchange(false)){
            Json req={{"k","respawn"},{"g",generation}};
            if(host)control(local,req);else send("command",req);
        }
        for(auto i=actors.begin();i!=actors.end();){if(!roster.count(i->first))i=actors.erase(i);else ++i;}
        if(host){
            Actor captured=ownPose();auto& previous=actors[local];
            captured.dead=previous.dead || scene.local_dead();captured.generation=previous.generation;previous=captured;
            std::map<std::string,Vec3> living,hiding;
            for(const auto& x:actors){
                if(x.second.dead)continue;
                (x.second.hidden?hiding:living)[x.first]=x.second.position;
            }
            scene.target(living,local,hiding);
            for(auto& id:scene.take_kills())if(actors.count(id))actors[id].dead=true;
            localLife(actors[local]); Json poses=Json::object();for(auto& x:actors)poses[x.first]=x.second.encode();
            send("world",{{"format",1},{"actors",std::move(poses)},{"station",scene.capture()}});
        } else{
            auto intents=scene.local_intents(); // collect local changes before replacing them with the host snapshot
            if(!pendingWorld.is_null()){auto w=std::move(pendingWorld);pendingWorld=nullptr;applyWorld(w);}
            if(!arrived)return;
            auto me=ownPose();send("command",{{"k","pose"},{"g",generation},{"pose",me.encode()},{"down",scene.local_dead()},{"intents",std::move(intents)}});
        }
        for(auto it=bodies.begin();it!=bodies.end();){if(!roster.count(it->first))it=bodies.erase(it);else ++it;}
        for(auto& x:actors){
            if(x.first==local||!roster.count(x.first))continue;
            auto& body=bodies[x.first];if(!body)body=std::make_unique<Detective>();
            auto& a=x.second;std::string nick=roster[x.first];
            if(std::count_if(roster.begin(),roster.end(),[&](const auto& p){return p.second==nick;})>1)
                nick+=" · "+x.first.substr(0,6);
            auto feet=a.position;feet.y+=feetOffset;
            body->update(directory,a.outfit,nick,feet,a.rotation,a.moving,a.running,a.hidden||a.dead,now);
        }
    }
};
}
}
using namespace station;
extern "C" uint64_t case_game_session(){return session();}
extern "C" void case_game_appearance(int index){selected=index>=0&&index<4?index:0;}
extern "C" void case_game_respawn(){wantsRespawn=true;}
extern "C" void case_game_retry_launch(){retryLaunch=true;}
extern "C" int case_game_station_attached(){return stationReady.load()?1:0;}
extern "C" int case_game_needs_respawn(){return needsRespawn.load();}
extern "C" void case_game_tick(void*(*resolve)(const char*),const char* directory,void(*open)(),void(*log)(const char*)){
    try{
        unity.log=log;if(!unity.load(resolve))return;
        static auto* match=new Match();
        match->tick(directory?directory:"",open,clockTime());
    }catch(const std::exception& error){unity.note(std::string("CASE co-op tick: ")+error.what());}
}
