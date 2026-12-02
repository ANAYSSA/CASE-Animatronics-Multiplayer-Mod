#include "recovery_policy.hpp"
#include "coop_station.hpp"
#include "station_encounter.hpp"
#include "death_presentation.hpp"
#include "spatial_audio.hpp"
#include "campaign_actions.hpp"
#include "station_policy.hpp"
#include "door_sync.hpp"
#include "pose_playback.hpp"
#include <chrono>
#include <cmath>

namespace station {
namespace {
using json = nlohmann::json;
enum class Kind { door, enemy, pickup, mechanism };
struct Item {
    Kind kind;
    std::string type, key, card, identity, target;
    bool lastOn = false, presentingPose = false;
    PosePlayback poses;
    std::vector<Ref> renderers, branches;
    std::vector<Ref> parents;
    Ref script, object, transform, animator, interact, agent, findDoor;
    PickupClaim claim;
    bool previousLive = false, pickupAligned = false;
    double retryPickupUntil{};
    BreakerRequest powerRequest;
    Vec3 lastPickupPosition{};
    int previousDoor = -1, lastPhoneStory = -1;
    DoorAuthority doorAuthority, pressedDoor;
    int requestedDoor{-1};
    double lastHovered{-10};
    std::uint64_t pendingDoorTap{};
    Ref pickPrefab, pickPanel;
    float pickSweetspot{},pickTolerance{},finishedPickAngle{};
    bool hasPickChallenge{},finishedPick{};
    Ref clue, keypad, keypadOwner, doorAnimation, interactionCollider;
    std::string pendingDigits;
    std::vector<Ref> sounds;
    std::string soundOperator;
    int soundDoor{-1};
    bool soundStateKnown{}, soundState{};
    bool aiStepKnown{};
    Vec3 aiStepPosition{};
    float aiTravel{};
    int aiFoot{};
    std::string lastKeyInput;
    void *killField = nullptr;
    EncounterReach reach;
    SearchAttempts search;
    Ref searchedWardrobe, effectsParameter;
    double effectUntil{};
    double lastIntent = -10;
};
double now() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}
Vec3 pos(Obj transform) {
    return unity.value<Vec3>(unity.call(transform, "get_position"));
}
Quat rot(Obj transform) {
    return unity.value<Quat>(unity.call(transform, "get_rotation"));
}
float dist(Vec3 a, Vec3 b) {
    float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}
json as_json(Vec3 p) {
    return {{"x", p.x}, {"y", p.y}, {"z", p.z}};
}
json as_json(Quat q) {
    return {{"x", q.x}, {"y", q.y}, {"z", q.z}, {"w", q.w}};
}
const json &field(const json &v, const char *k) {
    static const json empty;
    auto it = v.find(k);
    return it == v.end() ? empty : *it;
}
float num(const json &v, const char *k, float fallback = 0) {
    auto &n = field(v, k);
    if (!n.is_number())
        return fallback;
    double x = n.get<double>();
    return std::isfinite(x) && std::abs(x) < 1e9 ? float(x) : fallback;
}
bool flag(const json &v, const char *k, bool fallback = false) {
    auto &f = field(v, k);
    return f.is_boolean() ? f.get<bool>() : fallback;
}
std::string text(const json &v, const char *k) {
    auto &f = field(v, k);
    return f.is_string() ? f.get<std::string>() : std::string();
}
Vec3 point(const json &v) {
    return {num(v, "x"), num(v, "y"), num(v, "z")};
}
Quat orient(const json &v) {
    Quat q{num(v, "x"), num(v, "y"), num(v, "z"), num(v, "w", 1)};
    float sq = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    return sq > .9f && sq < 1.1f ? q : Quat{};
}
bool active(Obj obj) {
    return unity.alive(obj) && unity.value<bool>(unity.call(obj, "get_activeInHierarchy"));
}
bool self(Obj obj) {
    return unity.alive(obj) && unity.value<bool>(unity.call(obj, "get_activeSelf"));
}
int integer(Obj obj, const char *k, int fallback = -1) {
    return unity.value<int>(unity.field(obj, k), fallback);
}
bool boolean(Obj obj, const char *k, bool fallback = false) {
    return unity.value<bool>(unity.field(obj, k), fallback);
}
bool property(Obj obj, const char *k, bool fallback = false) {
    return unity.value<bool>(unity.call(obj, k), fallback);
}
CapsuleShape bodyShape(Obj collider, Obj transform) {
    struct Bounds {
        Vec3 center, extents;
    };
    auto bounds = unity.value<Bounds>(unity.call(collider, "get_bounds"));
    return {std::max(bounds.extents.x, bounds.extents.z), bounds.extents.y,
            bounds.center.y - pos(transform).y};
}
void setBool(Obj obj, const char *get, const char *set, bool value) {
    if (unity.alive(obj) && property(obj, get) != value)
        unity.call(obj, set, "System.Boolean", {&value});
}
// IsOn's setter toggles the current leaf and selects a side using the local
// interactor. The stock animation entry point accepts two explicit DoorStates.
Method doorPoseMethod(const char *name, unsigned count) {
    void *it = nullptr;
    auto type = unity.game("Interactible_Door");
    if (!type) return nullptr;
    while (auto method = unity.class_get_methods(type, &it)) {
        if (strcmp(unity.method_get_name(method), name) || unity.method_get_param_count(method) != count)
            continue;
        auto first = unity.class_from_type(unity.method_get_param(method, 0));
        if (first && !strcmp(unity.class_get_name(first), "DoorState") &&
            (count == 1 || first == unity.class_from_type(unity.method_get_param(method, 1))))
            return method;
    }
    return nullptr;
}
void moveDoor(Obj script, Method transition, int from, int to) {
    if (!transition || from < 0 || from > 2 || to < 0 || to > 2) return;
    bool open = to != 2;
    if (property(script,"get_IsOn") != open)
        if (auto backing = unity.class_get_field_from_name(unity.object_get_class(script), "isOn"))
            unity.field_set_value(script, backing, &open);
    if (from != to)
        unity.invoke(transition,script,{&from,&to});
}
void syncCode(Obj textMesh, const std::string &digits) {
    if (keypadEntry(digits,digits) && unity.alive(textMesh) && unity.text(unity.call(textMesh,"get_text")) != digits)
        unity.call(textMesh,"set_text","System.String",{unity.string_new(digits.c_str())});
}
void endAttackAnimation(Item &enemy) {
    auto animator = enemy.animator.get();
    if (enemy.effectsParameter.id && unity.alive(animator)) {
        bool off = false;
        unity.call(animator, "SetBool", "System.String,System.Boolean", {enemy.effectsParameter.get(), &off});
    }
    enemy.effectsParameter.reset();
    enemy.effectUntil = 0;
}
Obj screamer(Item &enemy, int hide) {
    auto variants = unity.field(enemy.script.get(), "Screamers");
    if (variants)
        for (size_t i = 0; i < unity.array_length(variants); ++i) {
            auto candidate = unity.elements<Obj>(variants)[i];
            if (candidate && integer(candidate, "HiddenType") == hide)
                return candidate;
        }
    return nullptr;
}
void playAttack(Item &enemy, Obj variant, Obj audio, bool sampleCameraPose=false) {
    if (!variant)
        return;
    auto animator = enemy.animator.get(), parameter = unity.field(variant, "AnimatorParameter");
    auto sound = unity.field(variant, "Sound");
    if (unity.alive(audio) && unity.alive(sound))
        unity.call(audio, "PlayOneShot", "UnityEngine.AudioClip", {sound});
    if (unity.alive(animator) && parameter && !unity.text(parameter).empty()) {
        if (enemy.effectsParameter.id)
            endAttackAnimation(enemy);
        bool on = true;
        unity.call(animator, "SetBool", "System.String,System.Boolean", {parameter, &on});
        if(sampleCameraPose){
            // Replicated locomotion may still be in WalkRun when the victim is
            // notified. Sample the destination state before reading Cam_locator.
            auto state=screamerState(unity.text(parameter));
            if(state){
                int layer=0;float zero=0;
                unity.call(animator,"Play","System.String,System.Int32,System.Single",{unity.string_new(state),&layer,&zero});
                unity.call(animator,"Update","System.Single",{&zero});
            }
        }
        enemy.effectsParameter.reset(parameter);
        enemy.effectUntil = now() + std::clamp(unity.value<float>(unity.field(variant, "Length"),1.f), .1f, 10.f);
    }
}
// Attack.MoveNext lights the victim's view of a Wolf/Cat with its authored
// temporary light and white model colour. Only borrow the local scene values.
struct ScreamerLighting {
    Ref lamp,changer,model,originalLamp;
    bool lampEnabled{},changerEnabled{},lightmap{};
    Color previousColor{};
    void begin(Obj enemy){
        auto& u=unity;
        auto light=u.field(enemy,"_tempLight"),change=u.field(enemy,"_lightChanger"),surface=u.field(enemy,"_modelLmLight");
        if(!u.alive(light)||!u.alive(change)||!u.alive(surface))return;
        auto field=u.class_get_field_from_name(u.object_get_class(surface),"_Light");
        auto map=u.class_get_field_from_name(u.object_get_class(surface),"_useLightmapColor1");
        auto tint=u.class_get_field_from_name(u.object_get_class(surface),"_currentColor");
        if(!field||!map||!tint)return;
        lamp.reset(light);changer.reset(change);model.reset(surface);originalLamp.reset(u.field(surface,"_Light"));
        lampEnabled=property(light,"get_enabled");changerEnabled=property(change,"get_enabled");
        lightmap=boolean(surface,"_useLightmapColor1");
        previousColor=u.value<Color>(u.field(surface,"_currentColor"));
        setBool(light,"get_enabled","set_enabled",true);setBool(change,"get_enabled","set_enabled",false);
        u.field_set_value_object(surface,field,light);
        bool off=false;Color white{1,1,1,1};
        u.field_set_value(surface,map,&off);u.field_set_value(surface,tint,&white);
    }
    void end(){
        auto& u=unity;auto s=model.get();
        if(u.alive(s)){
            auto type=u.object_get_class(s);
            u.field_set_value_object(s,u.class_get_field_from_name(type,"_Light"),originalLamp.get());
            u.field_set_value(s,u.class_get_field_from_name(type,"_useLightmapColor1"),&lightmap);
            u.field_set_value(s,u.class_get_field_from_name(type,"_currentColor"),&previousColor);
            setBool(lamp.get(),"get_enabled","set_enabled",lampEnabled);
            setBool(changer.get(),"get_enabled","set_enabled",changerEnabled);
        }
        lamp.reset();changer.reset();model.reset();originalLamp.reset();
    }
};
void updateReach(Item &enemy, bool restore = false) {
    auto script = enemy.script.get();
    if (!enemy.killField || !unity.alive(script))
        return;
    auto boxed = unity.field_get_value_object(enemy.killField, script);
    if (!boxed)
        return;
    float current = unity.value<float>(boxed);
    if (restore ? enemy.reach.shouldRestore(current) : enemy.reach.observe(current)) {
        float value = restore ? enemy.reach.radius : EncounterReach::delegated;
        unity.field_set_value(script, enemy.killField, &value);
    }
}
void setAttempt(Obj script, int count) {
    auto f = unity.class_get_field_from_name(unity.object_get_class(script), "_currentAttempt");
    if (f)
        unity.field_set_value(script, f, &count);
}
// The delayed wardrobe search has a second solo attack path that is independent of KillDistance.
// Holding its completed-attempt count skips only the solo roll; the stock method still selects its next path.
void wardrobeSearch(Item &item, int state, Obj searchName, const std::map<std::string, Vec3> &hiding,
                    const std::map<std::string,std::string>& coverKeys, const std::map<Obj,std::string>& fixtures,
                    std::map<std::string, std::string> &kills) {
    auto script = item.script.get();
    int current = integer(script, "_currentAttempt");
    bool queued =
        state == 3 && unity.value<bool>(unity.call(script, "IsInvoking", "System.String", {searchName}));
    if (item.search.finished(queued, current)) {
        int total = item.search.release(current);
        if (state == 3 && current >= 0) {
            setAttempt(script, total);
            auto wardrobe = item.searchedWardrobe.get();
            if (current > 0 && unity.alive(wardrobe) && !hiding.empty()) {
                auto volume = unity.field(wardrobe, "ColliderInside");
                auto centre = pos(unity.transform(wardrobe));
                auto searched = fixtures.find(wardrobe);
                for (const auto &actor : hiding) {
                    auto reserved = coverKeys.find(actor.first);
                    bool inside = false;
                    if (reserved != coverKeys.end()) {
                        inside = searched != fixtures.end() && reserved->second == searched->second;
                    } else {
                        auto feet = actor.second;
                        auto closest = unity.alive(volume) && property(volume, "get_enabled")
                            ? unity.call(volume, "ClosestPoint", "UnityEngine.Vector3", {&feet}) : nullptr;
                        inside = closest ? dist(feet, unity.value<Vec3>(closest)) < .6f
                                         : dist(feet, centre) < 1.6f;
                    }
                    if (inside) {
                        int low = 0, high = 100;
                        auto roll = unity.stat(unity.core("Random"), "Range", "System.Int32,System.Int32",
                                               {&low, &high});
                        if (roll && unity.value<int>(roll) <= 10)
                            kills.emplace(actor.first, item.key);
                        break;
                    }
                }
            }
            current = total;
        }
        item.searchedWardrobe.reset();
    }
    if (item.search.hold(queued, current)) {
        auto t = unity.field(script, "_tempWardrobe");
        item.searchedWardrobe.reset(unity.component(unity.go(t), unity.game("Interactible_Wardrobe")));
        setAttempt(script, 0);
    }
}
void setFieldFlag(Obj script, const char *key, const json &state, const char *saved) {
    const auto &expected = field(state, saved);
    if (!expected.is_boolean() || !script)
        return;
    bool value = expected.get<bool>();
    auto f = unity.class_get_field_from_name(unity.object_get_class(script), key);
    if (f && unity.value<bool>(unity.field_get_value_object(f, script)) != value)
        unity.field_set_value(script, f, &value);
}
std::string sceneKey(Obj t, std::map<Obj, int> &indices) {
    std::vector<std::string> path;
    while (t) {
        auto parent = unity.call(t, "get_parent");
        auto name = unity.text(unity.call(t, "get_name"));
        if (parent) {
            if (!indices.count(t)) {
                int children = unity.value<int>(unity.call(parent, "get_childCount"));
                for (int i = 0; i < children; i++)
                    indices[unity.call(parent, "GetChild", "System.Int32", {&i})] = i;
            }
            auto child = indices.find(t);
            if (child == indices.end())
                return {};
            name += "[" + std::to_string(child->second) + "]";
        }
        path.push_back(std::move(name));
        t = parent;
    }
    std::string key;
    for (auto it = path.rbegin(); it != path.rend(); ++it) {
        if (!key.empty())
            key += "/";
        key += *it;
    }
    return key;
}
Obj first(Class c) {
    auto all = unity.all(c);
    for (auto obj : all)
        if (active(unity.go(obj)))
            return obj;
    return nullptr;
}
int count(Obj list) {
    return unity.value<int>(unity.call(list, "get_Count"));
}
Obj at(Obj list, int index) {
    return unity.call(list, "get_Item", "System.Int32", {&index});
}
Obj boxedGetter(Obj boxed, const char *name);
bool lineClear(Vec3 from, Vec3 to, Obj allowed, Obj ignored) {
    float length = dist(from, to);
    if (length < .01f)
        return true;
    Vec3 dir{(to.x - from.x) / length, (to.y - from.y) / length, (to.z - from.z) / length};
    int mask = -5, ignoreTriggers = 1;
    auto physics = unity.cls("UnityEngine.PhysicsModule.dll", "UnityEngine", "Physics");
    auto hits = unity.stat(physics, "RaycastAll",
                           "UnityEngine.Vector3,UnityEngine.Vector3,System.Single,System.Int32,UnityEngine."
                           "QueryTriggerInteraction",
                           {&from, &dir, &length, &mask, &ignoreTriggers});
    if (!hits)
        return false;
    for (int i = 0, n = int(unity.array_length(hits)); i < n; i++) {
        auto boxed = unity.call(hits, "GetValue", "System.Int32", {&i});
        auto t = boxedGetter(boxed, "get_transform");
        if (!t)
            return false;
        if (allowed && (t == allowed ||
                        unity.value<bool>(unity.call(t, "IsChildOf", "UnityEngine.Transform", {allowed}))))
            continue;
        if (ignored && (t == ignored ||
                        unity.value<bool>(unity.call(t, "IsChildOf", "UnityEngine.Transform", {ignored}))))
            continue;
        return false;
    }
    return true;
}
void move(Obj t, Vec3 p, Quat q) {
    unity.call(t, "set_position", "UnityEngine.Vector3", {&p});
    unity.call(t, "set_rotation", "UnityEngine.Quaternion", {&q});
}
Obj boxedGetter(Obj boxed, const char *name) {
    return boxed ? unity.invoke(unity.method(unity.object_get_class(boxed), name, ""),
                                unity.object_unbox(boxed), {})
                 : nullptr;
}
} // namespace

struct CoopStation::Data {
    SpatialVoices audio;
    CampaignActions campaign;
    SoundJournal sounds;
    SoundCursor heard;
    std::string listener;
    std::map<std::string,PlayerSoundInput> actorSounds;
    std::map<int,Ref> footSounds;
    std::map<Obj,int> footIndices;
    std::array<Ref,4> gearClips;
    double retryGearAudio{};
    std::map<std::string,unsigned> rejectedAudio;
    json lastRejected;
    Ref footAudio, fearSounds;
    struct HidingArea {Ref script,collider,animation,exit;int type;};
    std::map<std::string,HidingArea> hidingAreas;
    std::map<Obj,std::string> hideKeys,coverCameraKeys;
    std::map<std::string,Ref> lotteryWardrobes;
    std::map<std::string,bool> remoteCovers;
    double protectedUntil{};
    std::array<unsigned,7> heardKinds{};
    json lastHeard;
    Ref gameAudioSettings;
    struct NativeSound {Ref source,owner;float original{},applied{};bool adjusted{};};
    std::map<Obj,NativeSound> nativeSounds;
    double nextAcousticSample{};
    float stepLimit{};
    bool stepReady{};
    Footstep foot{};
    bool host = false, actionDown = false, flashlight = false, tablet = false;
    struct Trigger {
        Ref script, object;
        std::vector<Ref> colliders;
        std::set<std::string> inside;
    };
    std::map<std::string, Trigger> triggers;
    std::vector<std::string> storyKeys;
    std::map<int, std::pair<Vec3, Quat>> checkpoints;
    std::pair<int, int> attemptedStory{-1, -1};
    std::vector<std::pair<Ref, bool>> rigidbodies;
    Ref equipment, playerCollider, sightTarget, sightTransform, searchName;
    Ref player, playerGo, playerTransform, story, interaction, input, keyHandler;
    Vec3 entrance{};
    Quat entranceRotation{};
    std::map<std::string, Item> items;
    Method doorTransition{}, nextDoorPose{}, aimedInteractable{};
    Obj recentAim{};
    double nextAimSample{}, recentAimTime{-10};
    std::map<std::string, Ref> stationCodes;
    Ref ventilation;
    std::set<std::string> cards;
    std::map<std::string, std::string> kills;
    std::map<std::string, std::string> uniquePickups;
    std::map<Obj, std::string> interactions;
    std::set<std::string> pressed;
    DoorTapHistory doorTaps;
    std::vector<std::pair<std::string, Ref>> lamps;
    Ref energy, rigidbody, controller, cameraParent;
    Vec3 cameraLocalPosition{};
    Quat cameraLocalRotation{};
    int expectedStory = -1;
    double expectedTimer = -1;
    unsigned afterApplyMismatch{}, doorCorrections{};
    json lastDoorAction, lastDoorRequest, lastDoorDenial, lastMechanismDenial, lastMechanismRequest;
    std::vector<Item *> enemies, puzzles, tumblers;
    std::set<std::string> interrupted;
    bool stockAttack{}, bodyKinematic{}, colliderEnabled{};
    CapsuleShape standing = authoredStandingCapsule();
    double nextStoryRetry{};
    bool deathPresentation{}, fallbackAim{}, restoreController{}, restoreKinematic{};
    DeathPresentationClock deathClock;
    ScreamerLighting screamLight;
    Vec3 cameraLocalScale{1,1,1},normalCameraLocal{},normalCameraScale{1,1,1};
    Quat normalCameraRotation{};
    Ref normalCameraParent;
    double nextCameraBaseline{};
    json lastScreamer = json::object();
    std::string effectsEnemy;
    std::vector<std::pair<Ref, bool>> restore;
    void disable(Obj obj) {
        if (!unity.alive(obj))
            return;
        bool enabled = property(obj, "get_enabled");
        restore.emplace_back(Ref(obj), enabled);
        if (enabled)
            setBool(obj, "get_enabled", "set_enabled", false);
    }
};
CoopStation::CoopStation() : d(new Data) {}
CoopStation::~CoopStation() {
    clear();
}
void CoopStation::clear() {
    if (!d)
        return;
    end_death_effect();
    d->audio.clear();
    for(auto& [source,voice]:d->nativeSounds){
        if(voice.adjusted && unity.alive(source) &&
           std::abs(unity.value<float>(unity.call(source,"get_volume"))-voice.applied)<.001f)
            unity.call(source,"set_volume","System.Single",{&voice.original});
    }
    for(auto &p:d->items){
        auto& item=p.second;
        if(!d->host && item.finishedPick && unity.alive(item.script.get()) && property(item.script.get(),"get_LockMode"))
            setBool(item.script.get(),"get_LockMode","set_LockMode",false);
        if(unity.alive(item.keypad.get()) && unity.alive(item.keypadOwner.get())) {
            auto panel=item.keypad.get();
            auto f=unity.class_get_field_from_name(unity.object_get_class(panel),"lockParent");
            if(f && !unity.field_get_value_object(f,panel))
                unity.field_set_value_object(panel,f,item.keypadOwner.get());
        }
        if(item.kind!=Kind::door || !unity.alive(item.script.get()))continue;
        const char* fields[]={"DoorOpenSound","DoorCloseSound"};
        for(size_t i=0;i<item.sounds.size() && i<2;++i){
            auto f=unity.class_get_field_from_name(unity.object_get_class(item.script.get()),fields[i]);
            if(f && item.sounds[i].id && !unity.field_get_value_object(f,item.script.get()))
                unity.field_set_value_object(item.script.get(),f,item.sounds[i].get());
        }
    }
    for (auto enemy : d->enemies)
        if (enemy->effectsParameter.id)
            endAttackAnimation(*enemy);
    if (d->host)
        for (auto &pair : d->items) {
            auto &item = pair.second;
            if (item.killField)
                updateReach(item, true);
            auto script = item.script.get();
            if (item.search.held >= 0 && unity.alive(script) && integer(script, "_currentAttempt") == 0)
                setAttempt(script, item.search.held);
        }
    for (auto &saved : d->restore)
        if (unity.alive(saved.first.get()))
            setBool(saved.first.get(), "get_enabled", "set_enabled", saved.second);
    for (auto &saved : d->rigidbodies)
        if (unity.alive(saved.first.get()))
            setBool(saved.first.get(), "get_isKinematic", "set_isKinematic", saved.second);
    if (unity.alive(d->sightTarget.get()))
        unity.destroy(d->sightTarget.get());
    d.reset(new Data);
}
bool CoopStation::valid() {
    return d && unity.alive(d->player.get()) && unity.alive(d->playerGo.get());
}
bool CoopStation::attach(bool host) {
    clear();
    Obj p = first(unity.game("PlayerHandler"));
    if (!p)
        return false;
    d->host = host;
    if (host)
        d->searchName.reset(unity.string_new("NearestPlaceSearch"));
    d->player.reset(p);
    d->playerGo.reset(unity.go(p));
    d->playerTransform.reset(unity.transform(p));
    d->entrance = pos(d->playerTransform.get());
    d->entranceRotation = rot(d->playerTransform.get());
    d->story.reset(first(unity.game("LineStory")));
    auto points = unity.field(d->story.get(), "Story");
    for (int i = 0, n = count(points); i < n; ++i) {
        auto point = at(points, i);
        std::string key;
        if (unity.alive(point)) {
            key = std::string(unity.class_get_name(unity.object_get_class(point))) + "/" +
                  unity.text(unity.call(point, "get_name"));
            if (boolean(point, "IsCheckpoint")) {
                auto marker = unity.field(point, "PlayerSpawnCheckpoint");
                if (unity.alive(marker))
                    d->checkpoints.emplace(i, std::make_pair(pos(marker), rot(marker)));
            }
        }
        d->storyKeys.push_back(std::move(key));
    }
    d->interaction.reset(first(unity.game("InteractionManager")));
    if (!host && d->interaction.id)
        d->aimedInteractable=unity.method(unity.object_get_class(d->interaction.get()),"FindInteractable","Interactable&");
    d->input.reset(unity.stat(unity.game("InputHandler"), "get_Instance"));
    d->keyHandler.reset(unity.call(p, "get_PlayerKeyHander"));
    auto catalog = unity.field(d->keyHandler.get(), "PlayerKeyTypes");
    for (int i = 0, n = count(catalog); i < n; i++) {
        auto id = unity.text(unity.field(at(catalog, i), "KeyID"));
        if (!id.empty())
            d->cards.insert(id);
    }
    d->playerCollider.reset(unity.component(
        d->playerGo.get(), unity.cls("UnityEngine.PhysicsModule.dll", "UnityEngine", "CapsuleCollider")));
    d->standing.rememberStanding(bodyShape(d->playerCollider.get(), d->playerTransform.get()));
    d->rigidbody.reset(unity.component(
        d->playerGo.get(), unity.cls("UnityEngine.PhysicsModule.dll", "UnityEngine", "Rigidbody")));
    d->controller.reset(unity.call(p, "get_PlayerController"));
    d->bodyKinematic = property(d->rigidbody.get(), "get_isKinematic");
    d->colliderEnabled = property(d->playerCollider.get(), "get_enabled");
    d->energy.reset(first(unity.game("StationLightControl")));
    bool includeInactive = true;
    d->equipment.reset(unity.call(d->playerGo.get(), "GetComponentInChildren", "System.Type,System.Boolean",
                                  {unity.type(unity.game("PlayerItemTablet")), &includeInactive}));
    auto audioClass=unity.game("Settings");
    auto options=audioClass?unity.class_get_field_from_name(audioClass,"Audio"):nullptr;
    if(options)d->gameAudioSettings.reset(unity.field_get_value_object(options,nullptr));
    d->fearSounds.reset(unity.field(first(unity.game("PlayerBreathing")),"FearSounds"));
    std::map<Obj,int> indices;
    d->doorTransition=doorPoseMethod("OnStateChanged",2);
    d->nextDoorPose=doorPoseMethod("GetNextDoorState",1);
    for (auto generator : unity.all(unity.game("RandomClose"))) {
        auto wardrobes=unity.field(generator,"Wardrobes");
        if(wardrobes)for(size_t i=0;i<unity.array_length(wardrobes);++i){
            auto closet=unity.elements<Obj>(wardrobes)[i];
            if(!unity.alive(closet))continue;
            auto key=sceneKey(unity.transform(closet),indices);
            if(!key.empty())d->lotteryWardrobes.emplace(key,Ref(closet));
        }
        for (const char *name : {"CodePaper", "CodeProjector"}) {
            auto clue = unity.field(generator,name);
            if (unity.alive(clue)) {
                d->stationCodes.emplace(name, Ref(clue));
            }
        }
    }
    d->ventilation.reset(first(unity.game("PlayerCondition")));
    for(auto closet:unity.all(unity.game("Interactible_Wardrobe"))){
        auto inside=unity.field(closet,"ColliderInside");
        auto anim=unity.field(closet,"AnimRoot"), exit=unity.field(closet,"PlayerExitPoint");
        int type=integer(closet,"LocationType",-1);
        auto key=sceneKey(unity.transform(closet),indices);
        if(key.empty()||!unity.alive(exit)||type<1||type>3)continue;
        d->hideKeys.emplace(closet,key);
        auto cameraRoot=unity.field(closet,"CameraRoot");
        if(unity.alive(cameraRoot))d->coverCameraKeys.emplace(cameraRoot,key);
        d->hidingAreas.emplace(key,Data::HidingArea{Ref(closet),Ref(inside),Ref(anim),Ref(exit),type});
    }
    d->footAudio.reset(unity.field(d->controller.get(),"m_AudioSource"));
    const char* footFields[]={"m_FootstepWalkLeftSounds","m_FootstepWalkRightSounds","m_FootstepRunLeftSounds",
        "m_FootstepRunRightSounds","m_FootstepWoodLeftSounds","m_FootstepWoodRightSounds"};
    for(int lane=0;lane<6;++lane){
        auto array=unity.field(d->controller.get(),footFields[lane]);
        if(!array)continue;
        std::map<std::string,Obj> byName;
        for(size_t i=0;i<unity.array_length(array);++i){
            auto clip=unity.elements<Obj>(array)[i];
            if(unity.alive(clip))byName.emplace(unity.text(unity.call(clip,"get_name")),clip);
        }
        int slot=0;
        for(auto& [name,clip]:byName){
            (void)name;
            if(slot>=256)break;
            const int id=lane*256+slot++;
            d->footSounds.emplace(id,Ref(clip));d->footIndices.emplace(clip,id);
        }
    }
    bind_gear_audio();
    // Authored station trigger objects may have multiple box volumes on one GameObject.
    std::map<Obj, std::vector<Obj>> boxes;
    for (auto box : unity.all(unity.cls("UnityEngine.PhysicsModule.dll", "UnityEngine", "BoxCollider")))
        if (property(box, "get_isTrigger"))
            boxes[unity.go(box)].push_back(box);
    d->audio.attach(boxes);
    for (auto trigger : unity.all(unity.game("StoryTrigger"))) {
        Data::Trigger area;
        area.script.reset(trigger);
        auto owner = unity.go(trigger);
        area.object.reset(owner);
        auto key = sceneKey(unity.transform(trigger), indices);
        for (auto box : boxes[owner]) {
            area.colliders.emplace_back(box);
            if (!host)
                d->disable(box);
        }
        if (!area.colliders.empty() && !key.empty())
            d->triggers.emplace(std::move(key), std::move(area));
    }
    d->campaign.attach(host,p,d->story.get(),[&](Obj transform){return sceneKey(transform,indices);});
    auto nav = unity.cls("UnityEngine.AIModule.dll", "UnityEngine.AI", "NavMeshAgent");
    auto animator = unity.cls("UnityEngine.AnimationModule.dll", "UnityEngine", "Animator");
    for (auto lamp : unity.all(unity.game("RoomLight"))) {
        auto key = sceneKey(unity.transform(lamp), indices);
        if (!key.empty())
            d->lamps.emplace_back(std::move(key), Ref(lamp));
    }
    const char *types[] = {"Interactible_Door",
                           "Interactible_Monitor",
                           "Animatronic",
                           "Cat",
                           "Owl",
                           "PickupKeyCard",
                           "PickupBattery",
                           "PickupFlashlight",
                           "PickupTablet",
                           "PickupBook",
                           "PickupLockpicks",
                           "Interactible_ElectroBox",
                           "Interactible_Switch",
                           "Interactible_Shower",
                           "Interactible_Radio",
                           "Interactible_StateObjects",
                           "Interactible_MetalDoor",
                           "Interactible_Lamp",
                           "Telephone"};
    for (auto type : types)
        for (auto script : unity.all(unity.game(type))) {
            if (!unity.alive(script) ||
                strcmp(unity.class_get_name(unity.object_get_class(script)), type) != 0)
                continue;
            auto t = unity.transform(script), go = unity.go(script);
            if (!t || !go)
                continue;
            Item item;
            item.type = type;
            item.key = sceneKey(t, indices);
            if (item.key.empty())
                continue;
            item.script.reset(script);
            item.object.reset(go);
            item.transform.reset(t);
            item.previousLive = active(go);
            if (item.type == "Interactible_Door") {
                item.kind = Kind::door;
                item.previousDoor = integer(script, "_currentState");
                item.doorAnimation.reset(unity.field(script,"AnimObject"));
                item.interactionCollider.reset(unity.call(script,"get_ColliderCahched"));
                int lockType=integer(script,"DoorTypeKey");
                if (lockType==1) item.clue.reset(unity.field(script,"CodeTexture"));
                if (lockType==3) {
                    auto prefab=unity.component(unity.field(script,"LockObject"),
                        unity.cls("Assembly-CSharp.dll","LHToolkit","LHLock"));
                    if(unity.alive(prefab)) {
                        item.pickPrefab.reset(prefab);
                        item.pickTolerance=unity.value<float>(unity.field(prefab,"sweetspotRange"));
                        if(host) {
                            item.pickSweetspot=unity.value<float>(unity.field(prefab,"sweetspot"));
                            float range=unity.value<float>(unity.field(prefab,"rotateRange"))-item.pickTolerance-
                                unity.value<float>(unity.field(prefab,"sweetspotFalloff"));
                            if(boolean(prefab,"randomSweetspot") && range>0) {
                                float low=-range;
                                item.pickSweetspot=unity.value<float>(unity.stat(unity.core("Random"),"Range",
                                    "System.Single,System.Single",{&low,&range}),item.pickSweetspot);
                            }
                            item.hasPickChallenge=true;
                        }
                    }
                }
            } else if (item.type.compare(0, 6, "Pickup") == 0) {
                item.kind = Kind::pickup;
                item.interact.reset(unity.component(go, unity.game("Interactible_Pickup")));
                if (item.type == "PickupKeyCard") {
                    item.card = unity.text(unity.field(script, "CardID"));
                    if (!item.card.empty())
                        d->cards.insert(item.card);
                }
                auto name = unity.text(unity.call(go, "get_name"));
                int paper = item.type == "PickupBook" ? integer(script, "PapreID") : -1;
                item.identity = pickupIdentity(item.type, name, item.card, paper);
                auto insert = d->uniquePickups.emplace(item.identity, item.key);
                if (!insert.second)
                    insert.first->second.clear(); // Ambiguous authored instances require exact paths.
            } else if (item.type != "Cat" && item.type != "Animatronic" && item.type != "Owl") {
                item.kind = Kind::mechanism;
                item.interactionCollider.reset(unity.call(script,"get_ColliderCahched"));
                if (item.type == "Interactible_Monitor") {
                    item.clue.reset(unity.field(script,"CodeTexture"));
                }
                item.key += "#" + item.type; // A door and its switch may share an owner.
                if (item.type == "Telephone")
                    item.interact.reset(unity.component(go, unity.game("Interactable")));
                if (item.type != "Interactible_Lamp")
                    item.lastOn = property(script, "get_IsOn");
            } else {
                item.kind = Kind::enemy;
                item.animator.reset(unity.component(go, animator));
                item.agent.reset(unity.component(go, nav));
                std::vector<Obj> pending{t};
                auto rendererClass = unity.core("Renderer");
                while (!pending.empty()) {
                    auto node = pending.back();
                    pending.pop_back();
                    auto owner = unity.go(node);
                    if (auto renderer = unity.component(owner, rendererClass)) {
                        item.renderers.emplace_back(renderer);
                        // The script can switch off a mesh child or its intermediate parent without
                        // changing the enemy root. Mirror only the chain driving this enemy's visuals.
                        for (Obj parent = node; parent && parent != t;
                             parent = unity.call(parent, "get_parent")) {
                            auto branch = unity.go(parent);
                            if (std::none_of(item.branches.begin(), item.branches.end(),
                                             [&](const Ref &ref) { return ref.get() == branch; }))
                                item.branches.emplace_back(branch);
                        }
                    }
                    int n = unity.value<int>(unity.call(node, "get_childCount"));
                    for (int i = n - 1; i >= 0; --i)
                        pending.push_back(unity.call(node, "GetChild", "System.Int32", {&i}));
                }
                for (Obj ancestor = unity.call(t, "get_parent"); ancestor;
                     ancestor = unity.call(ancestor, "get_parent"))
                    item.parents.emplace_back(unity.go(ancestor));
                item.findDoor.reset(unity.component(go, unity.game("AIFindDoor")));
                if (host) {
                    item.killField =
                        unity.class_get_field_from_name(unity.object_get_class(script), "KillDistance");
                    updateReach(item);
                } else {
                    d->disable(script);
                    d->disable(item.agent.get());
                    d->disable(item.findDoor.get());
                    auto body = unity.component(
                        go, unity.cls("UnityEngine.PhysicsModule.dll", "UnityEngine", "Rigidbody"));
                    if (body) {
                        d->rigidbodies.emplace_back(Ref(body), property(body, "get_isKinematic"));
                        setBool(body, "get_isKinematic", "set_isKinematic", true);
                    }
                }
            }
            if(item.kind==Kind::door){
                item.soundDoor=item.previousDoor;
                for(const char* name:{"DoorOpenSound","DoorCloseSound"}){
                    // Both originals check for an absent clip before playing. The host now
                    // owns these two cues, including doors opened by an NPC or a story.
                    auto f=unity.class_get_field_from_name(unity.object_get_class(script),name);
                    auto clip=f?unity.field_get_value_object(f,script):nullptr;
                    item.sounds.emplace_back(clip);
                    if(clip)unity.field_set_value_object(script,f,nullptr);
                }
            }else if(item.kind==Kind::pickup){
                item.sounds.emplace_back(unity.field(script,"PickUpSound"));
                item.lastPickupPosition=pos(t);
            }else if(item.kind==Kind::mechanism){
                if(item.type=="Interactible_Switch")item.sounds.emplace_back(unity.field(script,"SwitchSound"));
                else if(item.type=="Interactible_MetalDoor")item.sounds.emplace_back(unity.field(script,"OpenSound"));
                else if(item.type=="Interactible_Lamp" || item.type=="Interactible_ElectroBox"){
                    auto clips=unity.field(script,"SwitchSounds");
                    for(int i=0;i<count(clips);++i)item.sounds.emplace_back(at(clips,i));
                }
            }else if(item.type=="Animatronic" || item.type=="Cat"){
                // Foot-grounded animation events call the AI only on the host, where
                // its enabled component and native navmesh agent drive real movement.
                for(const char* name:{"LeftWalkSounds","RightWalkSounds","LeftRunSounds","RightRunSounds"}){
                    auto clips=unity.field(script,name);
                    item.sounds.emplace_back(clips);
                }
            }
            if(host && (item.kind==Kind::enemy || item.kind==Kind::door || item.kind==Kind::mechanism)){
                Obj source=item.kind==Kind::enemy?unity.field(script,"Audio"):unity.field(script,"AudioSource");
                if(!source && item.type=="Interactible_MetalDoor")source=unity.field(script,"_audio");
                if(unity.alive(source) && !d->nativeSounds.count(source))
                    d->nativeSounds.emplace(source,Data::NativeSound{Ref(source),Ref(t),0,0,false});
            }
            const auto key = item.key;
            if (item.kind != Kind::enemy) {
                d->interactions.emplace(script, key);
                if (item.interact.get())
                    d->interactions.emplace(item.interact.get(), key);
            }
            auto added = d->items.emplace(key, std::move(item));
            if (added.second && added.first->second.pickPrefab.id)
                d->tumblers.push_back(&added.first->second);
            if (added.second && added.first->second.clue.id)
                d->puzzles.push_back(&added.first->second);
            if (added.second && added.first->second.kind == Kind::enemy)
                d->enemies.push_back(&added.first->second);
        }
    return true;
}
CoopStation::json CoopStation::capture() {
    json props = json::array(), items = json::array(), cards = json::array();
    if (!valid())
        return json::object();
    int story = unity.value<int>(unity.call(d->story.get(), "GetIndex"), -1);
    for (auto &pair : d->items) {
        auto &item = pair.second;
        Obj go = item.object.get(), script = item.script.get();
        bool live = unity.alive(go);
        if (item.kind == Kind::pickup && item.claim.observe(!live, now())) {
            d->tablet |= item.type == "PickupTablet";
            d->flashlight |= item.type == "PickupFlashlight";
        }
        if(item.kind==Kind::pickup && item.claim.available())item.soundOperator.clear();
        bool visible = live && self(go) && !item.claim.committed();
        json o = {{"key", item.key}, {"active", visible}};
        if (item.kind == Kind::pickup) {
            o["visible"] = active(go) && !item.claim.committed();
            if (!item.identity.empty() && d->uniquePickups[item.identity] == item.key)
                o["id"] = item.identity;
        }
        if (live && (item.kind == Kind::enemy || item.kind == Kind::pickup)) {
            o["position"] = as_json(pos(item.transform.get()));
            o["rotation"] = as_json(rot(item.transform.get()));
        }
        if (item.kind == Kind::pickup) {
            if(live)item.lastPickupPosition=pos(item.transform.get());
            if (!live && item.previousLive) {
                auto actor=item.soundOperator.empty()?d->listener:item.soundOperator;
                auto identity=d->uniquePickups.find(item.identity);
                const auto& key=identity!=d->uniquePickups.end() && !identity->second.empty()?item.identity:item.key;
                publish_sound({0,now(),SoundKind::pickup,actor,key,0,item.lastPickupPosition},actor!=d->listener);
                if (item.type == "PickupTablet")
                    d->tablet = true;
                if (item.type == "PickupFlashlight")
                    d->flashlight = true;
            }
            item.previousLive = active(go);
            items.push_back(std::move(o));
            continue;
        }
        if (item.kind == Kind::door && unity.alive(script)) {
            int current=integer(script,"_currentState");
            o["door"] = current;
            item.doorAuthority.observe(current,property(script,"get_DoorClosed"));
            o["doorRevision"]=item.doorAuthority.revision;
            if(item.hasPickChallenge) o["pickSweetspot"]=item.pickSweetspot;
            // Correct physical hinge drift even if logical enums already agree. Only
            // publish the resting local pose, allowing each side to animate in between.
            if (!property(item.doorAnimation.get(),"get_isPlaying"))
                o["hinge"]=as_json(unity.value<Quat>(unity.call(item.transform.get(),"get_localRotation")));
            if(item.soundDoor>=0 && current>=0 && current!=item.soundDoor)
                publish_sound({0,now(),SoundKind::door,"",item.key,current==2?1:0,pos(item.transform.get())},true);
            item.soundDoor=current;
            if (unity.alive(item.clue.get()))
                o["clue"] = unity.text(unity.call(item.clue.get(), "get_text"));
            o["closed"] = property(script, "get_DoorClosed");
            o["on"] = property(script, "get_IsOn");
        } else if (item.type == "Interactible_Monitor") {
            o["ventilation"]=property(d->ventilation.get(),"get_IsOn");
        } else if (item.kind == Kind::mechanism) {
            auto source = item.type == "Interactible_Lamp" ? unity.call(script, "get_Light") : script;
            if (unity.alive(source)){
                bool on=property(source,"get_IsOn");
                o["on"]=on;
                if(item.soundStateKnown && on!=item.soundState && !item.sounds.empty()){
                    auto actor=item.soundOperator.empty()?d->listener:item.soundOperator;
                    // Stock host TryInteract keeps its original cue. Local callers also
                    // heard their original interaction. Other observers need the pulse.
                    publish_sound({0,now(),SoundKind::switchClick,actor,item.key,0,pos(item.transform.get())},false);
                }
                item.soundState=on;item.soundStateKnown=true;item.soundOperator.clear();
            }
        } else if (item.kind == Kind::enemy) {
            o["hierarchyActive"] = active(go);
            o["brain"] = item.type == "Owl" ? int(boolean(script, "_isKillProcess"))
                                            : unity.value<int>(unity.call(script, "get_StateEx"), -1);
            o["target"] = item.target;
            if (visible) {
                json branches = json::array(), render = json::array();
                for (const auto &ref : item.branches)
                    branches.push_back(self(ref.get()));
                for (const auto &ref : item.renderers)
                    render.push_back(property(ref.get(), "get_enabled"));
                o["branches"] = std::move(branches);
                o["render"] = std::move(render);
            }
            o["door"] = -1;
            int layer = 0;
            auto anim = item.animator.get();
            if (active(go) && anim && property(anim, "get_isActiveAndEnabled")) {
                auto state = unity.call(anim, "GetCurrentAnimatorStateInfo", "System.Int32", {&layer});
                o["animation"] = integer(state, "m_FullPath", 0);
                o["phase"] = unity.value<float>(boxedGetter(state, "get_normalizedTime"));
                const auto location=pos(item.transform.get());
                const auto delta=dist(item.aiStepPosition,location);
                if(item.aiStepKnown && delta>.002f && delta<3.f && !item.sounds.empty()){
                    item.aiTravel+=delta;
                    auto velocity=unity.value<Vec3>(unity.call(item.agent.get(),"get_velocity"));
                    const bool running=dist(velocity,{})>2.7f;
                    float stride=running?1.15f:.83f;
                    if(item.aiTravel>=stride){
                        item.aiTravel=std::fmod(item.aiTravel,stride);
                        int lane=(running?2:0)+(item.aiFoot++%2);
                        publish_sound({0,now(),SoundKind::enemyStep,"",item.key,lane,location},false);
                    }
                }else if(delta>=3.f)item.aiTravel=0;
                item.aiStepKnown=true;item.aiStepPosition=location;
            }
        }
        if(item.kind==Kind::enemy && !active(go)){item.aiStepKnown=false;item.aiTravel=0;}
        props.push_back(std::move(o));
    }
    if (unity.alive(d->keyHandler.get()))
        for (const auto &id : d->cards)
            if (unity.value<bool>(unity.call(d->keyHandler.get(), "HaveKey", "System.String",
                                             {unity.string_new(id.c_str())})))
                cards.push_back(id);
    json pickups = {{"items", std::move(items)},
                    {"keys", std::move(cards)},
                    {"hasKeyInfo", unity.alive(d->keyHandler.get())},
                    {"tablet", d->tablet},
                    {"flashlight", d->flashlight},
                    {"battery", property(d->player.get(), "get_HasBattery")},
                    {"lockpicks", property(d->player.get(), "get_HasLockpicks")}};
    json stages = json::object();
    for (auto &pair : d->triggers) {
        auto &t = pair.second;
        auto script = t.script.get();
        if (unity.alive(script))
            stages[pair.first] = {{"active", self(t.object.get())},
                                  {"entered", boolean(script, "_onceEnter")},
                                  {"exited", boolean(script, "_onceExit")}};
    }
    const auto &names = d->storyKeys;
    std::string storyKey = story > 0 && size_t(story) <= names.size() ? names[story - 1] : "";
    json lamps = json::object();
    for (const auto &lamp : d->lamps)
        if (unity.alive(lamp.second.get()))
            lamps[lamp.first] = property(lamp.second.get(), "get_IsOn");
    int energy = unity.value<int>(unity.call(d->energy.get(), "get_StationEnergyMode"), -1);
    float timer = -1;
    auto point = unity.field(d->story.get(), "CurrentStoryPoint");
    if (unity.alive(point) && hasMissionClock(unity.class_get_name(unity.object_get_class(point))))
        timer = unity.value<float>(unity.field(point, "_timer"), -1.f);
    json sounds=json::array();
    for(auto& s:d->sounds.events)if(now()-s.time<=3.)
        sounds.push_back({s.id,s.time,int(s.kind),s.actor,s.object,s.clip,s.position.x,s.position.y,s.position.z});
    json codes=json::object();
    for(const auto &[key, label]:d->stationCodes) {
        const auto digits=unity.text(unity.call(label.get(),"get_text"));
        if(keypadEntry(digits,digits)) codes[key]=digits;
    }
    // A deterministic slot order keeps the station's independently randomized locker locks compact.
    std::string locks;
    for(const auto& entry:d->lotteryWardrobes)locks+=boolean(entry.second.get(),"Closed")?'1':'0';
    return {{"coverLocks",std::move(locks)},{"codes",std::move(codes)},{"campaign",d->campaign.capture(story,now())},{"soundSeq",d->sounds.last},{"sounds",std::move(sounds)},{"missionTime", timer},
            {"energy", energy},
            {"lamps", std::move(lamps)},
            {"story", story},
            {"storyKey", std::move(storyKey)},
            {"triggers", std::move(stages)},
            {"props", std::move(props)},
            {"pickups", std::move(pickups)}};
}
void CoopStation::apply(const json &state, double hostStamp, bool restoreHost) {
    if (!valid() || (d->host && !restoreHost) || !state.is_object())
        return;
    if(field(state,"sounds").is_array() && field(state,"soundSeq").is_number_unsigned() && hostStamp>0){
        std::deque<StationSound> sounds;
        const auto& list=field(state,"sounds");
        if(list.size()<=64)for(auto& s:list){
            if(!s.is_array() || s.size()!=9 || !s[0].is_number_unsigned() || !s[1].is_number()
                || !s[2].is_number_integer() || !s[3].is_string() || !s[4].is_string() || !s[5].is_number_integer()
                || !s[6].is_number() || !s[7].is_number() || !s[8].is_number())continue;
            auto k=s[2].get<int>();
            Vec3 p{s[6].get<float>(),s[7].get<float>(),s[8].get<float>()};
            if(k<0 || k>int(SoundKind::door) || !std::isfinite(dist(p,{})) || dist(p,{})>20000)continue;
            sounds.push_back({s[0].get<uint64_t>(),s[1].get<double>(),SoundKind(k),s[3].get<std::string>(),
                s[4].get<std::string>(),s[5].get<int>(),p});
        }
        d->heard.receive(sounds,state.at("soundSeq").get<uint64_t>(),hostStamp,[&](const auto& s){play_sound(s);});
    }
    const auto locks=text(state,"coverLocks");
    if(locks.size()==d->lotteryWardrobes.size() && locks.find_first_not_of("01")==std::string::npos){
        size_t slot=0;
        for(const auto& entry:d->lotteryWardrobes){
            auto closet=entry.second.get();
            const bool locked=locks[slot++]=='1';
            if(!unity.alive(closet) || boolean(closet,"Closed")==locked)continue;
            if(locked)unity.call(closet,"Close");
            else {
                // The unlocked prefab already uses the same 90-degree door rotation as Close().
                // Flipping accessibility must not play a local entry/camera animation.
                auto field=unity.class_get_field_from_name(unity.object_get_class(closet),"Closed");
                bool open=false;
                if(field)unity.field_set_value(closet,field,&open);
            }
        }
    }
    const auto &codes=field(state,"codes");
    if(codes.is_object()) for(const auto &[key,label]:d->stationCodes) {
        auto entry=codes.find(key);
        if(entry!=codes.end() && entry->is_string()) syncCode(label.get(),entry->get<std::string>());
    }
    int desired = int(num(state, "story", -1));
    auto story = d->story.get();
    auto key = text(state, "storyKey");
    desired = resolveStory(d->storyKeys,key,desired);
    int current = unity.value<int>(unity.call(story, "GetIndex"), -1);
    auto light = d->energy.get();
    int energy = int(num(state, "energy", -1));
    if (unity.alive(light) && energy >= 0 && energy <= 3 &&
        unity.value<int>(unity.call(light, "get_StationEnergyMode"), -1) != energy)
        unity.call(light, "SetStateInBackground", "EnergyMode", {&energy});
    const auto &lamps = field(state, "lamps");
    for (auto &lamp : d->lamps) {
        auto expected = lamps.find(lamp.first);
        if (expected != lamps.end() && expected->is_boolean())
            setBool(lamp.second.get(), "get_IsOn", "set_IsOn", expected->get<bool>());
    }
    // Completed story objects are destroyed. Advance through the live point once; replaying LoadPoint
    // from zero can invoke old delegates, duplicate checkpoint effects, or run a cutscene repeatedly.
    d->expectedStory = desired;
    d->campaign.apply(field(state,"campaign"),desired,now(),restoreHost);
    d->afterApplyMismatch = 0;
    auto transition = std::make_pair(current, desired);
    if (current > 0 && current < desired && size_t(desired) <= d->storyKeys.size() &&
        (transition != d->attemptedStory || now() >= d->nextStoryRetry)) {
        auto point = unity.field(story, "CurrentStoryPoint");
        if (unity.alive(point)) {
            d->attemptedStory = transition;
            d->nextStoryRetry = now() + 1.;
            fast_forward(point);
        }
    }
    d->expectedTimer = num(state, "missionTime", -1.f);
    if (d->expectedTimer >= 0 && d->expectedTimer <= 86400 && desired == story_index()) {
        auto objective = unity.field(story, "CurrentStoryPoint");
        if (unity.alive(objective) &&
            hasMissionClock(unity.class_get_name(unity.object_get_class(objective)))) {
            float expected = static_cast<float>(d->expectedTimer);
            auto currentTime = unity.value<float>(unity.field(objective, "_timer"), -1.f);
            if (std::abs(expected - currentTime) > .30f) {
                auto timer = unity.class_get_field_from_name(unity.object_get_class(objective), "_timer");
                if (timer)
                    unity.field_set_value(objective, timer, &expected);
            }
        }
    }
    const auto &triggers = field(state, "triggers");
    for (auto &saved : d->triggers) {
        auto &t = saved.second;
        auto script = t.script.get();
        if (!unity.alive(script))
            continue;
        // Mission setup can re-enable these colliders; the host owns story volume events.
        if (!d->host)
            for (auto &collider : t.colliders)
                setBool(collider.get(), "get_enabled", "set_enabled", false);
        const auto &entry = field(triggers, saved.first.c_str());
        if (entry.is_object()) {
            setFieldFlag(script, "_onceEnter", entry, "entered");
            setFieldFlag(script, "_onceExit", entry, "exited");
            auto go = t.object.get();
            if (field(entry, "active").is_boolean() && self(go) != flag(entry, "active"))
                unity.active(go, flag(entry, "active"));
        }
    }
    auto applyItems = [&](const json &list, bool pickups) {
        if (!list.is_array())
            return;
        for (auto &o : list) {
            auto found = d->items.find(text(o, "key"));
            if (pickups && !text(o,"id").empty()) {
                auto alias = d->uniquePickups.find(text(o, "id"));
                if (alias != d->uniquePickups.end() && !alias->second.empty())
                    found = d->items.find(alias->second);
            }
            if (found == d->items.end())
                continue;
            auto &item = found->second;
            if ((item.kind == Kind::pickup) != pickups ||
                (pickups && !text(o,"id").empty() && text(o,"id")!=item.identity))
                continue;
            if (pickups) {
                if (!flag(o, "visible", flag(o, "active")))
                    item.retryPickupUntil = 0;
                if (field(o, "position").is_object())
                    item.lastPickupPosition = point(field(o, "position"));
            }
            auto g = item.object.get(), s = item.script.get();
            if (!unity.alive(g) || !unity.alive(s))
                continue;
            const bool visible = flag(o, "active");
            bool shown = item.kind == Kind::pickup ? flag(o, "visible", visible) : visible;
            if (self(g) != shown)
                unity.active(g, shown);
            if (item.kind == Kind::pickup && shown && !active(g)) {
                // A random spawn under a closed/dormant local drawer would hide a host-visible item.
                unity.call(item.transform.get(), "set_parent", "UnityEngine.Transform", {nullptr});
            }
            item.previousLive = active(g);
            if (!shown) {
                if (item.kind == Kind::enemy) {
                    item.presentingPose = false;
                    item.poses = PosePlayback{};
                }
                continue;
            }
            if (item.type=="Interactible_Monitor") {
                if(field(o,"ventilation").is_boolean()) {
                    bool on=flag(o,"ventilation");
                    setBool(d->ventilation.get(),"get_IsOn","set_IsOn",on);
                    if(!on && property(s,"get_LockMode"))
                        setBool(s,"get_LockMode","set_LockMode",false);
                }
                continue;
            }
            if (item.kind == Kind::mechanism) {
                if (!field(o, "on").is_boolean())
                    continue;
                bool on = flag(o, "on");
                item.powerRequest.acknowledge(on);
                auto source = item.type == "Interactible_Lamp" ? unity.call(s, "get_Light") : s;
                if (unity.alive(source) && property(source, "get_IsOn") != on) {
                    if (item.type == "Interactible_ElectroBox")
                        unity.call(s, on ? "EnableInBackground" : "DisableInBackground");
                    else
                        setBool(source, "get_IsOn", "set_IsOn", on);
                }
                item.lastOn = on;
                if (unity.alive(source) && property(source, "get_IsOn") != on)
                    ++d->afterApplyMismatch;
                continue;
            }
            if (item.kind == Kind::enemy) {
                item.target = text(o, "target");
                if (flag(o, "hierarchyActive") && !active(g))
                    for (auto par = item.parents.rbegin(); par != item.parents.rend(); ++par)
                        if (unity.alive(par->get()) && !self(par->get()))
                            unity.active(par->get(), true);
                if (!d->host) {
                    setBool(s, "get_enabled", "set_enabled", false);
                    setBool(item.agent.get(), "get_enabled", "set_enabled", false);
                    setBool(item.findDoor.get(), "get_enabled", "set_enabled", false);
                }
                const auto &branches = field(o, "branches"), &renders = field(o, "render");
                if (branches.is_array() && branches.size() == item.branches.size())
                    for (size_t i = 0; i < branches.size(); i++) {
                        auto node = item.branches[i].get();
                        if (branches[i].is_boolean() && unity.alive(node) &&
                            self(node) != branches[i].get<bool>())
                            unity.active(node, branches[i].get<bool>());
                    }
                if (active(g) != flag(o, "hierarchyActive", visible))
                    ++d->afterApplyMismatch;
                if (renders.is_array() && renders.size() == item.renderers.size())
                    for (size_t i = 0; i < renders.size(); i++)
                        if (renders[i].is_boolean())
                            setBool(item.renderers[i].get(), "get_enabled", "set_enabled",
                                    renders[i].get<bool>());
            }
            if (item.kind == Kind::door) {
                // LockMode is the individual player's keypad camera and modal UI, not a door lock state.
                int desired=int(num(o,"door",-1)), current=integer(s,"_currentState");
                if(desired<0 || desired>2 || !field(o,"closed").is_boolean()) continue;
                const auto &wireRevision=field(o,"doorRevision");
                auto revision=wireRevision.is_number_unsigned()?wireRevision.get<std::uint64_t>():0;
                if(revision && revision<item.doorAuthority.revision) continue;
                bool locked=flag(o,"closed");
                if(item.pickPrefab.id && field(o,"pickSweetspot").is_number()) {
                    item.pickSweetspot=num(o,"pickSweetspot");
                    item.hasPickChallenge=true;
                }
                syncCode(item.clue.get(),text(o,"clue"));
                if (!locked && property(s,"get_LockMode")) setBool(s,"get_LockMode","set_LockMode",false);
                setBool(s,"get_DoorClosed","set_DoorClosed",locked);
                auto animation=item.doorAnimation.get();
                if(current!=desired) ++d->doorCorrections;
                if(current!=desired && property(animation,"get_isPlaying")) {
                    unity.call(s,"StopAllCoroutines");
                    unity.call(animation,"Stop");
                }
                moveDoor(s,d->doorTransition,current,desired);
                if(field(o,"hinge").is_object() && !property(animation,"get_isPlaying")) {
                    auto leaf=item.transform.get();
                    auto wanted=orient(field(o,"hinge"));
                    auto actual=unity.value<Quat>(unity.call(leaf,"get_localRotation"));
                    float cosine=std::abs(wanted.x*actual.x+wanted.y*actual.y+wanted.z*actual.z+wanted.w*actual.w);
                    if(cosine<.999999f) {
                        unity.call(leaf,"set_localRotation","UnityEngine.Quaternion",{&wanted});
                        ++d->doorCorrections;
                    }
                }
                item.previousDoor=desired;
                item.doorAuthority={desired,locked,revision};
                if(integer(s,"_currentState")!=desired || property(s,"get_DoorClosed")!=locked)
                    ++d->afterApplyMismatch;
            } else {
                if (field(o, "position").is_object() && field(o, "rotation").is_object()) {
                    auto location = point(field(o, "position"));
                    auto rotation = orient(field(o, "rotation"));
                    if (item.kind == Kind::enemy && restoreHost) {
                        auto agent = item.agent.get();
                        if (unity.alive(agent) && property(agent,"get_isOnNavMesh"))
                            unity.call(agent,"Warp","UnityEngine.Vector3",{&location});
                        move(item.transform.get(),location,rotation);
                    } else if (item.kind == Kind::enemy) {
                        const double received = now();
                        VisualPose sample;
                        sample.feet = location;
                        sample.rotation = rotation;
                        item.poses.push(sample, hostStamp > 0 ? hostStamp : received, received);
                        if (!item.presentingPose)
                            move(item.transform.get(), location, rotation);
                        item.presentingPose = true;
                    } else if (dist(location, pos(item.transform.get())) > .002f || !item.pickupAligned)
                        move(item.transform.get(), location, rotation);
                }
                if (item.kind == Kind::pickup) {
                    item.pickupAligned = true;
                    continue;
                }
                int layer = 0, hash = 0;
                const auto &a = field(o, "animation");
                if (a.is_number_integer())
                    hash = a.get<int>();
                auto anim = item.animator.get();
                float phase = num(o, "phase");
                if (anim && hash && !item.effectsParameter.id && property(anim, "get_isActiveAndEnabled")) {
                    auto current = unity.call(anim, "GetCurrentAnimatorStateInfo", "System.Int32", {&layer});
                    int currentHash = integer(current, "m_FullPath", 0);
                    float currentPhase = unity.value<float>(boxedGetter(current, "get_normalizedTime"));
                    if (currentHash != hash || std::abs(std::remainder(currentPhase - phase, 1.f)) > .09f)
                        unity.call(anim, "Play", "System.Int32,System.Int32,System.Single",
                                   {&hash, &layer, &phase});
                }
            }
        }
    };
    applyItems(field(state, "props"), false);
    const auto &inventory = field(state, "pickups");
    if (!inventory.is_object())
        return;
    applyItems(field(inventory, "items"), true);
    const auto &cards = field(inventory, "keys");
    if (flag(inventory, "hasKeyInfo") && cards.is_array() && d->keyHandler.get()) {
        for (const auto &id : d->cards) {
            bool wanted = std::find(cards.begin(), cards.end(), id) != cards.end();
            auto name = unity.string_new(id.c_str());
            if (unity.value<bool>(unity.call(d->keyHandler.get(), "HaveKey", "System.String", {name})) !=
                wanted)
                unity.call(d->keyHandler.get(), wanted ? "AddKey" : "DeleteKey", "System.String", {name});
        }
    }
    auto equipment = d->equipment.get();
    if (equipment &&
        ((flag(inventory, "flashlight") && !d->flashlight) || (flag(inventory, "tablet") && !d->tablet))) {
        auto wielded = unity.class_get_field_from_name(unity.object_get_class(equipment), "ItemWielded");
        bool yes = true;
        if (wielded)
            unity.field_set_value(equipment, wielded, &yes);
        if (flag(inventory, "flashlight") && !d->flashlight) {
            unity.call(equipment, "WieldFlashlight");
            d->flashlight = true;
        }
        if (flag(inventory, "tablet") && !d->tablet) {
            unity.call(equipment, "WieldTablet");
            d->tablet = true;
        }
    }
    setBool(d->player.get(), "get_HasBattery", "set_HasBattery", flag(inventory, "battery"));
    setBool(d->player.get(), "get_HasLockpicks", "set_HasLockpicks", flag(inventory, "lockpicks"));
}
bool CoopStation::sample_interaction() {
    if (!d->player.id)
        return false;
    const auto clock=now();
    if(!d->deathPresentation&&!d->stockAttack&&clock>=d->nextCameraBaseline){
        d->nextCameraBaseline=clock+.25;
        auto camera=unity.transform(unity.call(d->player.get(),"get_PlayerCamera"));
        auto parent=unity.call(camera,"get_parent");
        if(parent&&parent==d->playerTransform.get()){
            if(parent!=d->normalCameraParent.get())d->normalCameraParent.reset(parent);
            d->normalCameraLocal=unity.value<Vec3>(unity.call(camera,"get_localPosition"));
            d->normalCameraRotation=unity.value<Quat>(unity.call(camera,"get_localRotation"));
            d->normalCameraScale=unity.value<Vec3>(unity.call(camera,"get_localScale"),{1,1,1});
        }
    }
    if(d->deathPresentation&&d->deathClock.menuReady(clock)){
        if(d->screamLight.model.id)d->screamLight.end();
        if(d->fallbackAim)release_death_camera();
    }
    if(!d->host)d->campaign.frame(d->expectedStory,clock);
    d->audio.update(clock);
    if(d->host && clock>=d->nextAcousticSample && !d->nativeSounds.empty()){
        // Their original callbacks already play these spatial scene sources on the host.
        // Preserve the author's clip, mixer group, volume changes and voice timing;
        // only add the separation imposed by a current wall or closed door.
        d->nextAcousticSample=clock+.18;
        auto camera=unity.transform(unity.call(d->player.get(),"get_PlayerCamera"));
        if(unity.alive(camera)){
            auto listener=pos(camera);
            for(auto& [source,voice]:d->nativeSounds){
                if(!unity.alive(source))continue;
                bool playing=property(source,"get_isPlaying");
                if(!playing && !voice.adjusted)continue;
                float current=unity.value<float>(unity.call(source,"get_volume"));
                if(!voice.adjusted || std::abs(current-voice.applied)>.001f)voice.original=current;
                auto origin=pos(unity.transform(source));origin.y+=.05f;
                bool blocked=playing && dist(listener,origin)<45 && !lineClear(listener,origin,voice.owner.get(),d->playerTransform.get());
                voice.applied=voice.original*(blocked?.28f:1.f);
                if(std::abs(current-voice.applied)>.001f)unity.call(source,"set_volume","System.Single",{&voice.applied});
                voice.adjusted=blocked;
            }
        }
    }
    for (auto item : d->enemies) {
        auto script = item->script.get();
        if (d->deathPresentation && d->effectsEnemy==item->key && d->cameraParent.id){
            auto root=pos(item->transform.get());
            auto eye=pos(unity.transform(unity.call(d->player.get(),"get_PlayerCamera")));
            if(d->deathClock.menuReady(clock)||!safeAttackEye(eye.y-root.y,2*d->standing.halfHeight,dist(eye,root)))
                release_death_camera();
        }
        if (item->effectsParameter.id && now() >= item->effectUntil)
            endAttackAnimation(*item);
        if (!active(item->object.get()))
            continue;
        if (!d->host && item->presentingPose) {
            const auto visual = item->poses.sample(now());
            move(item->transform.get(), visual.feet, visual.rotation);
        }
        bool owl = item->type == "Owl";
        bool attacking = owl ? boolean(script, "_isKillProcess")
                             : unity.value<int>(unity.call(script, "get_StateEx"), -1) == 5;
        if (!attacking) {
            d->interrupted.erase(item->key);
            continue;
        }
        if (!d->interrupted.insert(item->key).second)
            continue;
        // The two original attack coroutines subsequently call the solo die screen/scene loader.
        // A scripted attack can be selected independently of our distance test.
        unity.call(script, "StopAllCoroutines");
        if (owl) {
            bool off = false;
            if (auto f = unity.class_get_field_from_name(unity.object_get_class(script), "_isKillProcess"))
                unity.field_set_value(script, f, &off);
        } else if (d->host) {
            int patrol = 2;
            unity.call(script, "set_StateEx", "AnimatronicState", {&patrol});
        }
        if (d->host) {
            if(clock>=d->protectedUntil)d->kills.emplace("host", item->key);
            d->stockAttack = true;
            if(clock<d->protectedUntil)
                respawn(pos(d->playerTransform.get()),rot(d->playerTransform.get()),false);
        }
    }
    for(auto item:d->tumblers) {
        if(!item->hasPickChallenge) continue;
        auto s=item->script.get(),go=unity.field(s,"_currentLockObject");
        if(!unity.alive(go)) {
            item->pickPanel.reset();
            item->finishedPick=false;
            continue;
        }
        if(!unity.alive(item->pickPanel.get()) || unity.go(item->pickPanel.get())!=go) {
            auto panel=unity.component(go,unity.cls("Assembly-CSharp.dll","LHToolkit","LHLock"));
            if(!unity.alive(panel)) continue;
            item->pickPanel.reset(panel);
            item->finishedPick=false;
            auto f=unity.class_get_field_from_name(unity.object_get_class(panel),"sweetspot");
            if(f) unity.field_set_value(panel,f,&item->pickSweetspot);
        }
        auto panel=item->pickPanel.get();
        if(!d->host && !item->finishedPick && integer(panel,"lockState")==3 && boolean(panel,"_isUnlocking")) {
            // The original cylinder reached its solved state and already started
            // its one-second completion sound. Defer the subsequent global Unlock.
            auto pick=unity.field(panel,"lockpick");
            if(!unity.alive(pick)) continue;
            item->finishedPickAngle=unity.value<Vec3>(unity.call(pick,"get_localEulerAngles")).z;
            unity.call(panel,"StopAllCoroutines");
            item->finishedPick=true;
        }
    }
    if (!d->host) {
        for (auto door : d->puzzles) {
            auto script=door->script.get();
            auto go=unity.field(script,door->kind==Kind::door?"_currentLockObject":"_currentMonitorObject");
            if (!unity.alive(go)) {
                door->keypad.reset();
                door->keypadOwner.reset();
                door->pendingDigits.clear();
                continue;
            }
            if (!unity.alive(door->keypad.get()) || unity.go(door->keypad.get())!=go) {
                auto panel=unity.component(go,unity.cls("Assembly-CSharp.dll","LHToolkit","LHElectroPanelLock"));
                if (!unity.alive(panel)) continue;
                door->keypad.reset(panel);
                door->keypadOwner.reset(unity.field(panel,"lockParent"));
                // The original Enter() guards a missing lockParent. Keep this local UI
                // and its sounds alive, and let only an accepted host answer unlock.
                auto ownerField=unity.class_get_field_from_name(unity.object_get_class(panel),"lockParent");
                if(ownerField) unity.field_set_value_object(panel,ownerField,nullptr);
                door->lastKeyInput.clear();
                door->pendingDigits.clear();
            }
            auto panel=door->keypad.get();
            auto clue=unity.text(unity.call(door->clue.get(),"get_text"));
            if(!keypadEntry(clue,clue)) continue;
            if(unity.text(unity.field(panel,"Code"))!=clue) {
                auto codeField=unity.class_get_field_from_name(unity.object_get_class(panel),"Code");
                if(codeField) unity.field_set_value_object(panel,codeField,unity.string_new(clue.c_str()));
            }
            auto digits=unity.text(unity.field(panel,"InputCode"));
            if(digits!=door->lastKeyInput) {
                // Automatic Enter(false) preserves InputCode. An explicit later
                // Enter(true) can clear it before the next 10 Hz network sample.
                if(keypadEntry(digits,clue)) door->pendingDigits=digits;
                door->lastKeyInput=std::move(digits);
            }
        }
    }
    bool pressed = property(d->input.get(), "get_ActionClick");
    bool edge = pressed && !d->actionDown;
    Obj rayHit=nullptr;
    if (!d->host && d->aimedInteractable && (edge || clock>=d->nextAimSample)) {
        d->nextAimSample=clock+.1;
        Obj hit=nullptr;
        if (unity.value<bool>(unity.invoke(d->aimedInteractable,d->interaction.get(),{&hit})) && d->interactions.count(hit)) {
            rayHit=hit;
            d->recentAim=hit; // The scene items keep this managed component alive.
            d->recentAimTime=clock;
            d->items.at(d->interactions.at(hit)).lastHovered=clock;
        }
    }
    if (edge && !d->host) {
        auto picked = rayHit ? rayHit : unity.field(d->interaction.get(), "m_CurrentCrosshairInteractable");
        if (!picked) picked = unity.field(d->interaction.get(), "m_CurrentInteractable");
        if (!picked && clock-d->recentAimTime<.25) picked=d->recentAim;
        d->campaign.press(picked);
        auto it = d->interactions.find(picked);
        if (it!=d->interactions.end()) {
            d->pressed.insert(it->second);
            auto &entry=d->items.at(it->second);
            if(entry.kind==Kind::door && entry.doorAuthority.revision) {
                int from=entry.doorAuthority.pose;
                entry.requestedDoor=unity.value<int>(unity.invoke(d->nextDoorPose,entry.script.get(),{&from}),-1);
                entry.pressedDoor=entry.doorAuthority;
                entry.pendingDoorTap=std::uint64_t(clock*1000000.);
            }
        }
    }
    // CanStart_Interact clears the crosshair on the same frame as the touch.
    // Its post-interaction target survives in m_LastInteractable. A transition
    // on that exact leaf is evidence of a stock interaction even when the short
    // input trigger disappeared between renders. Applied snapshots never change
    // a leaf away from the acknowledged state.
    if(!d->host) {
        for(const char *slot:{"m_CurrentCrosshairInteractable","m_CurrentInteractable","m_LastInteractable"}) {
            auto target=unity.field(d->interaction.get(),slot);
            auto found=d->interactions.find(target);
            if(found==d->interactions.end()) continue;
            auto &door=d->items.at(found->second);
            if (door.type=="Interactible_ElectroBox" && !door.lastOn && property(target,"get_IsOn"))
                door.powerRequest.activate(clock);
            if(door.kind!=Kind::door) continue;
            door.lastHovered=clock;
            int actual=integer(target,"_currentState");
            if(door.doorAuthority.canMove(door.doorAuthority.revision,door.doorAuthority.pose,actual) &&
               unity.field(target,"m_InteractActor")==d->playerGo.get()) {
                door.pressedDoor=door.doorAuthority;
                door.requestedDoor=actual;
                d->pressed.insert(door.key);
            }
        }
    }
    d->actionDown = pressed;
    return edge;
}
CoopStation::json CoopStation::local_intents() {
    json out = json::array();
    if (!valid() || d->host || local_dead())
        return out;
    std::set<std::string> pressed;
    pressed.swap(d->pressed);
    const auto playerPos = pos(d->playerTransform.get());
    double t = now();
    out=d->campaign.intents(story_index(),t);
    for (auto &pair : d->items) {
        auto &item = pair.second;
        if (item.kind == Kind::enemy)
            continue;
        Obj s = item.script.get(), g = item.object.get();
        bool live = active(g);
        bool vanished = item.kind == Kind::pickup && item.previousLive && !live;
        bool use = pressed.count(item.key) != 0;
        if(item.clue.id) {
            bool locked=item.kind==Kind::door?item.doorAuthority.locked:property(d->ventilation.get(),"get_IsOn");
            if(locked && !item.pendingDigits.empty() && t-item.lastIntent>.55) {
                int from=item.doorAuthority.pose;
                int to=item.kind==Kind::door?
                    unity.value<int>(unity.invoke(d->nextDoorPose,s,{&from}),-1):-1;
                out.push_back({{"action","keypad"},{"input",item.pendingDigits},{"key",item.key},{"poseTo",to},
                               {"from",from},{"doorRevision",item.doorAuthority.revision}});
                item.lastIntent=t;
                // Retry a valid code while waiting for the authoritative unlock.
                const auto clue=unity.text(unity.call(item.clue.get(),"get_text"));
                if(clue.empty() || item.pendingDigits.find(clue)==std::string::npos) item.pendingDigits.clear();
            }
            if(locked || item.kind==Kind::mechanism) continue;
        }
        if(item.kind==Kind::door) {
            if(item.finishedPick && item.doorAuthority.locked && t-item.lastIntent>.55) {
                int from=item.doorAuthority.pose;
                int to=unity.value<int>(unity.invoke(d->nextDoorPose,s,{&from}),-1);
                out.push_back({{"action","lockpick"},{"angle",item.finishedPickAngle},{"key",item.key},
                               {"poseTo",to},{"from",from},{"doorRevision",item.doorAuthority.revision}});
                item.lastIntent=t;
            }
            if(item.pickPrefab.id && item.doorAuthority.locked) continue;
            // Stock mobile Update stores the actor on the exact leaf and starts the
            // transition. It can consume a touch entirely between our callbacks. The
            // guest's canonical snapshot never moves a leaf away from its own pose.
            if(live) {
                int actual=integer(s,"_currentState");
                bool nativeTap=item.doorAuthority.canMove(item.doorAuthority.revision,item.doorAuthority.pose,actual) &&
                    unity.field(s,"m_InteractActor")==d->playerGo.get();
                if(nativeTap && (t-item.lastHovered<.8 || dist(pos(item.transform.get()),playerPos)<=4.f)) {
                    use=true;
                    item.pressedDoor=item.doorAuthority;
                    item.requestedDoor=actual;
                }
            }
            if(use && live && item.pressedDoor.canMove(item.pressedDoor.revision,item.pressedDoor.pose,item.requestedDoor)) {
                if (!item.pendingDoorTap) item.pendingDoorTap=std::uint64_t(t*1000000.);
                d->lastDoorRequest={{"key",item.key},{"from",item.pressedDoor.pose},{"to",item.requestedDoor},
                                   {"revision",item.pressedDoor.revision}};
                out.push_back({{"action","door"},{"key",item.key},{"from",item.pressedDoor.pose},
                               {"poseTo",item.requestedDoor},{"doorRevision",item.pressedDoor.revision},{"tap",item.pendingDoorTap}});
                item.lastIntent=t;
            } else item.pendingDoorTap=0;
            continue;
        }
        if(item.type=="Telephone")continue; // Owned narrative actions use the campaign protocol.
        const bool mechanism = item.kind == Kind::mechanism;
        bool changed = false;
        if (mechanism && live) {
            auto source = item.type == "Interactible_Lamp" ? unity.call(s, "get_Light") : s;
            if (unity.alive(source)) {
                bool on = property(source, "get_IsOn");
                changed = on != item.lastOn;
                item.lastOn = on;
            }
        }
        const bool breaker=item.type=="Interactible_ElectroBox";
        bool power=false;
        if (breaker) {
            if (use || (changed && item.lastOn)) item.powerRequest.activate(t);
            power=item.powerRequest.pending(t);
            // An older off snapshot can arrive between the original touch and the
            // next network sample. Only an on snapshot acknowledges this action.
            use=changed=false;
        }
        if (live && dist(pos(item.transform.get()), playerPos) > 4)
            use = changed = power = false;
        if (item.kind == Kind::pickup && (vanished || use))
            item.retryPickupUntil = t + 8.;
        const bool retryPickup = item.kind == Kind::pickup && t < item.retryPickupUntil &&
                                 dist(playerPos, item.lastPickupPosition) <= 4;
        if ((vanished || use || changed || power || retryPickup) && t - item.lastIntent > .45) {
            if(breaker) d->lastMechanismRequest={{"key",item.key},{"want",true}};
            out.push_back({{"action", mechanism ? "use" : "pickup"},
                           {"id", item.identity},
                           {"want", breaker || item.lastOn},
                           {"key", item.key}});
            item.lastIntent = t;
        }
        item.previousLive = live;
    }
    return out;
}
void CoopStation::accept(const json &inputs, Vec3 where, const std::string &actor) {
    if (!valid() || !d->host || !inputs.is_array() || !std::isfinite(where.x) || !std::isfinite(where.y) ||
        !std::isfinite(where.z))
        return;
    for (const auto &intent : inputs) {
        if(!intent.is_object())continue;
        if(d->campaign.accept(intent,actor,where,story_index(),now(),[&](Obj target,Vec3 p,float reach){
            p.y+=.9f;
            auto at=pos(target);
            return dist(p,at)<=reach && lineClear(p,at,target,d->playerTransform.get());
        },[&](Obj p){return fast_forward(p,true);}))continue;
        auto found = d->items.find(text(intent, "key"));
        if (text(intent,"action")=="pickup" && !text(intent,"id").empty()) {
            auto alias = d->uniquePickups.find(text(intent, "id"));
            if (alias != d->uniquePickups.end() && !alias->second.empty())
                found = d->items.find(alias->second);
        }
        if (found == d->items.end())
            continue;
        auto &item = found->second;
        const std::string action = text(intent, "action");
        if(action=="pickup" && !text(intent,"id").empty() && text(intent,"id")!=item.identity) continue;
        bool keypad = action == "keypad" && item.clue.id;
        bool lockpick=action=="lockpick" && item.pickPrefab.id && item.hasPickChallenge;
        if (!keypad && !lockpick && (action != "door" || item.kind != Kind::door) &&
            (action != "pickup" || item.kind != Kind::pickup) &&
            (action != "use" || item.kind != Kind::mechanism || item.type == "Telephone"))
            continue;
        int poseFrom=readDoorPose(field(intent,"from")), poseTo=readDoorPose(field(intent,"poseTo"));
        if(item.kind==Kind::door && (poseFrom<0 || poseTo<0)) continue;
        auto s = item.script.get();
        auto g = item.object.get();
        const bool breaker=item.type=="Interactible_ElectroBox";
        if (!item.claim.available() || !active(g) || !unity.alive(s) || !property(s, "get_isActiveAndEnabled")) {
            if (breaker) d->lastMechanismDenial={{"key",item.key},{"actor",actor},{"reason","inactive fixture"}};
            continue;
        }
        Vec3 target = pos(item.transform.get());
        Vec3 origin = where;
        origin.y += .9f;
        float reach = 3.f;
        if (unity.alive(item.interactionCollider.get())) {
            auto closest=unity.call(item.interactionCollider.get(),"ClosestPoint","UnityEngine.Vector3",{&origin});
            if(closest) target=unity.value<Vec3>(closest);
        }
        auto interact=item.interact.get()?item.interact.get():s;
        if (interact) {
            float configured = unity.value<float>(unity.field(interact, "InteractDistance"));
            if (configured > 0)
                reach = configured;
        }
        auto denied=[&](const char* reason){
            auto &last=item.kind==Kind::door ? d->lastDoorDenial : d->lastMechanismDenial;
            if(item.kind==Kind::door || item.kind==Kind::mechanism) last={{"key",item.key},{"action",action},{"reason",reason},
                {"distance",dist(origin,target)},{"limit",reach},{"actor",actor}};
        };
        if (dist(origin,target)>reach) {denied("reach");continue;}
        if (now()-item.lastIntent<.45) {denied("cooldown");continue;}
        if (!lineClear(origin,target,item.transform.get(),d->playerTransform.get())) {denied("obstruction");continue;}
        if (keypad || lockpick) {
            auto clue=unity.text(unity.call(item.clue.get(),"get_text"));
            const auto entered=text(intent,"input");
            bool monitor=item.type=="Interactible_Monitor";
            bool locked=monitor?property(d->ventilation.get(),"get_IsOn"):property(s,"get_DoorClosed");
            if(lockpick) {
                if(!locked || !property(s,"CanInteract") || !property(d->player.get(),"get_HasLockpicks") ||
                   !field(intent,"angle").is_number() ||
                   !lockpickMatches(num(intent,"angle",999.f),item.pickSweetspot,item.pickTolerance)) continue;
            } else if(!acceptsKeypad(entered,clue,locked,property(s,"CanInteract"),unity.alive(item.clue.get()),
                              [&]{return entered.find(clue)!=std::string::npos;})) continue;
            if(monitor) {
                setBool(d->ventilation.get(),"get_IsOn","set_IsOn",false);
                if(property(s,"get_LockMode")) setBool(s,"get_LockMode","set_LockMode",false);
            } else {
                int from=integer(s,"_currentState"), to=poseTo;
                const auto &revision=field(intent,"doorRevision");
                item.doorAuthority.observe(from,locked);
                if(!revision.is_number_unsigned() || !item.doorAuthority.canMove(revision.get<std::uint64_t>(),
                       poseFrom,to) || to==2 || !d->doorTransition) continue;
                // Run the original unlock notification, including OpenLockedDoor's
                // subscription. Only an operator already at this keypad exits its UI.
                setBool(s,"get_DoorClosed","set_DoorClosed",false);
                if(property(s,"get_LockMode")) setBool(s,"get_LockMode","set_LockMode",false);
                auto sound=unity.field(s,"ElectroDoorOpenSound");
                if(unity.alive(sound)) unity.call(s,"PlaySound","UnityEngine.AudioClip",{sound});
                moveDoor(s,d->doorTransition,integer(s,"_currentState"),to);
                item.doorAuthority.observe(integer(s,"_currentState"),property(s,"get_DoorClosed"));
            }
            d->lastDoorAction={{"actor",actor},{"action",action},{"key",item.key},
                               {"pose",item.doorAuthority.pose},{"revision",item.doorAuthority.revision}};
            item.lastIntent=now();
        } else if (item.kind == Kind::mechanism) {
            auto source = item.type == "Interactible_Lamp" ? unity.call(s, "get_Light") : s;
            // The shipped breakers can only turn on. Stock CanInteract additionally
            // tests the local host player's life; this interaction belongs to the
            // living remote actor already validated by the match.
            if (!unity.alive(source) || !field(intent, "want").is_boolean() ||
                property(source, "get_IsOn") == flag(intent, "want") ||
                (breaker ? !flag(intent,"want") : !property(s, "CanInteract"))) {denied("switch state");continue;}
            item.lastIntent = now();
            item.soundOperator=actor;
            unity.call(s, "TryInteract", "UnityEngine.GameObject", {d->playerGo.get()});
        } else if (item.kind == Kind::door) {
            int from=integer(s,"_currentState"), to=poseTo;
            const auto &revision=field(intent,"doorRevision");
            bool locked=property(s,"get_DoorClosed");
            item.doorAuthority.observe(from,locked);
            if(!revision.is_number_unsigned() || !d->doorTransition ||
               !item.doorAuthority.canMove(revision.get<std::uint64_t>(),poseFrom,to) ||
               !property(s,"CanInteract") || !property(s,"CanOpenDoor")) {denied("pose, revision or animation");continue;}
            // Native base TryInteract publishes OnInteract, which owns story actions
            // such as ShutdownTime's exit door. Calling the derived method would
            // toggle the leaf from the host's position and open the host's puzzle UI.
            auto dispatch=unity.method(unity.game("Interactable"),"TryInteract","UnityEngine.GameObject");
            if(!dispatch) continue;
            // ShutdownTime subscribes even failed attempts with a broken card. Preserve
            // that authored order, while a retransmission can never use the same tap twice.
            if(intent.contains("tap")) {
                const auto &tap=field(intent,"tap");
                if(!tap.is_number_unsigned() || tap==0 || !d->doorTaps.remember(actor,tap.get<std::uint64_t>())) continue;
            }
            item.lastIntent=now(); // Also bounds duplicate attempts from older clients without tap IDs.
            unity.invoke(dispatch,s,{d->playerGo.get()}); // Stock base always returns false after notification.
            if(locked && (integer(s,"DoorTypeKey")!=2 || !property(s,"CheckCard"))) continue;
            if(integer(s,"_currentState")!=from) continue;
            moveDoor(s,d->doorTransition,from,to);
            item.doorAuthority.observe(integer(s,"_currentState"),property(s,"get_DoorClosed"));
            d->lastDoorAction={{"actor",actor},{"action",action},{"key",item.key},
                               {"pose",item.doorAuthority.pose},{"revision",item.doorAuthority.revision}};
            item.lastIntent=now();
        } else {
            if (integer(s, "PickupType") == 1 &&
                (!item.interact.get() || !property(item.interact.get(), "CanInteract")))
                continue;
            auto pick = unity.method(unity.object_get_class(s), "Pickup", "PlayerHandler,System.Boolean");
            if (!pick || !item.claim.reserve(now()))
                continue;
            item.soundOperator=actor;
            // A remote award must not play as local, centered audio on the host.
            bool sound = actor.empty() || actor==d->listener;
            void *arguments[] = {d->player.get(), &sound};
            Obj error = nullptr;
            unity.runtime_invoke(pick, s, arguments, &error);
            // All six supported overrides destroy the pickup on completion. Visibility and shared
            // inventory are committed in capture after Unity has performed its end-of-frame destroy.
            if (error){
                item.claim.failed();
                item.soundOperator.clear();
            }
        }
    }
}
Vec3 CoopStation::entrance() const { return d->entrance; }
Vec3 CoopStation::spawn() {
    return checkpoint().first;
}
Quat CoopStation::spawn_rotation() {
    return checkpoint().second;
}
std::pair<Vec3, Quat> CoopStation::checkpoint() {
    // GetIndex is the next list index. Mission objects, including their checkpoint fields, may be destroyed.
    int index = valid() ? unity.value<int>(unity.call(d->story.get(), "GetIndex"), 0) : 0;
    auto after = d->checkpoints.lower_bound(index);
    if (after != d->checkpoints.begin())
        return std::prev(after)->second;
    return {d->entrance, d->entranceRotation};
}
int CoopStation::checkpoint_marker() {
    const int story = story_index();
    if (story < 2) return -1;
    // The playable entrance remains available before the first authored checkpoint.
    auto next = d->checkpoints.lower_bound(story);
    return next == d->checkpoints.begin() ? 0 : std::prev(next)->first + 1;
}
int CoopStation::expected_story() const { return d->expectedStory; }
int CoopStation::story_index() {
    return valid() ? unity.value<int>(unity.call(d->story.get(), "GetIndex"), -1) : -1;
}
bool CoopStation::can_skip_intro() {
    if (!valid() || !d->host)
        return false;
    auto point = unity.field(d->story.get(), "CurrentStoryPoint");
    return unity.alive(point) && isOpeningObjective(unity.class_get_name(unity.object_get_class(point))) &&
           !boolean(point, "Skipped");
}
bool CoopStation::fast_forward(Obj point,bool keepPosition) {
    if (!unity.alive(point))
        return false;
    const std::string objective = unity.class_get_name(unity.object_get_class(point));
    const bool opening = isOpeningObjective(objective);
    auto player = d->player.get(), controller = d->controller.get();
    auto root = d->playerTransform.get();
    bool yes = true, no = false;
    if (opening) {
        auto cam = unity.transform(unity.call(player, "get_PlayerCamera"));
        if (!unity.alive(cam) || !unity.alive(controller) || !unity.alive(root))
            return false;
        // The active coroutine parents the only gameplay camera (including its item camera) to
        // CameraPosition on the mission object. Next(true) destroys that owner at end of frame.
        auto parent = unity.field(point, "_tempCameraParent");
        if (!unity.alive(parent) || (parent != root && !unity.value<bool>(
                unity.call(parent, "IsChildOf", "UnityEngine.Transform", {root}))))
            parent = root;
        if (unity.call(cam, "get_parent") != parent) {
            unity.call(cam, "set_parent", "UnityEngine.Transform", {parent});
            Vec3 offset{0, 1, 0}; // authored FPSPlayer(PC)/FirstPersonCamera on both builds
            Quat identity{};
            unity.call(cam, "set_localPosition", "UnityEngine.Vector3", {&offset});
            unity.call(cam, "set_localRotation", "UnityEngine.Quaternion", {&identity});
        }
        if (!unity.value<bool>(unity.call(cam, "IsChildOf", "UnityEngine.Transform", {root})))
            return false;
        auto cameraAnimator = unity.component(unity.go(cam),
            unity.cls("UnityEngine.AnimationModule.dll", "UnityEngine", "Animator"));
        setBool(cameraAnimator, "get_enabled", "set_enabled", false);
        if (objective == "WakeUpTutorial") {
            auto original = unity.field(point, "_tempAzimuthCamera");
            auto aim = unity.field(point, "_aimingControl");
            if (unity.alive(original) && unity.alive(aim)) {
                auto c = unity.object_get_class(aim);
                if (auto node = unity.class_get_field_from_name(c, "_azimuthNode"))
                    unity.field_set_value_object(aim, node, original);
                if (auto clamp = unity.class_get_field_from_name(c, "_clampAzimuth"))
                    unity.field_set_value(aim, clamp, &no);
                const std::pair<const char *, const char *> angles[] = {
                    {"_tempAzimuthMinimumDegress", "_azimuthMinimumDegress"},
                    {"_tempAzimuthMaximumDegress", "_azimuthMaximumDegress"},
                    {"_tempElevetaionMinimumDegress", "_elevetaionMinimumDegress"},
                    {"_tempElevetaionMaximumDegress", "_elevetaionMaximumDegress"}};
                for (const auto &angle : angles) {
                    auto value = unity.field(point, angle.first);
                    auto destination = unity.class_get_field_from_name(c, angle.second);
                    if (value && destination)
                        unity.field_set_value(aim, destination, unity.object_unbox(value));
                }
            }
        }
        auto dialogue = first(unity.game("Dialogue"));
        if (unity.alive(dialogue)) {
            // The stock subtitle coroutine still reads CurrentSpeech.SpeechClip after its wait.
            // Stop that reader before resetting the voice/queue and keep the dialogue scheduler active.
            unity.call(dialogue, "StopAllCoroutines");
            if (unity.field(dialogue, "CurrentSpeech"))
                unity.call(dialogue, "ResetCurrentVoice");
            unity.call(dialogue, "ClearStack");
            unity.call(first(unity.game("PlayerInterface")), "HideSubtitles");
            unity.call(first(unity.game("PlayerBreathing")), "PlayLoopGeneral");
            unity.call(first(unity.game("PlayerHearting")), "Play");
        }
    }
    int before = story_index();
    // Base StoryPoint.SkipMission teleports the player whenever its optional checkpoint is set.
    // A guest replaying someone else's objective must retain their own aim, input and position.
    auto checkpoint = (!d->host || keepPosition) && !opening ? unity.field(point, "PlayerSpawnCheckpoint") : nullptr;
    auto checkpointField = checkpoint ? unity.class_get_field_from_name(unity.object_get_class(point),
                                                                         "PlayerSpawnCheckpoint") : nullptr;
    Ref savedCheckpoint(checkpoint);
    if (checkpointField)
        unity.field_set_value_object(point, checkpointField, nullptr);
    auto result = unity.call(point, "SkipMission", "System.Boolean", {&yes});
    if (checkpointField && unity.alive(point))
        unity.field_set_value_object(point, checkpointField, savedCheckpoint.get());
    bool advanced = story_index() != before;
    if (opening && advanced) {
        unity.call(point, "StopAllCoroutines");
        Vec2 rotation{90, 0};
        unity.call(unity.call(controller, "get_MouseLock"), "SetupRotation", "UnityEngine.Vector2", {&rotation});
        setBool(controller, "get_enabled", "set_enabled", true);
        unity.call(player, "PlayCinematicEffect", "System.Boolean,System.Boolean", {&no, &yes});
        unity.call(first(unity.game("PlayerInterface")), "CinematicClip", "System.Boolean", {&no});
        unity.call(controller, "StateControls", "System.Boolean", {&yes});
        unity.call(controller, "ClearInput");
        unity.note("CASE co-op opening camera returned to player and controls restored");
    }
    return advanced || (result && unity.value<bool>(result));
}
bool CoopStation::skip_intro() {
    return can_skip_intro() && fast_forward(unity.field(d->story.get(), "CurrentStoryPoint"));
}
bool CoopStation::local_dead() {
    return valid() && integer(d->player.get(), "State") == 2;
}
void CoopStation::set_listener_id(const std::string &id) {d->listener=id;d->campaign.set_listener(id);}
bool CoopStation::awaiting_mission_result(int local,int expected)const{return d->campaign.waiting_for_host(local,expected,now());}
CoopStation::Footstep CoopStation::local_step() {
    auto controller=d->controller.get();
    if(!controller || !d->footAudio.id)return d->foot;
    float limit=unity.value<float>(unity.field(controller,"m_NextStep"));
    if(d->stepReady && limit>d->stepLimit+.001f){
        auto clip=unity.call(d->footAudio.get(),"get_clip");
        auto it=d->footIndices.find(clip);
        if(it!=d->footIndices.end() && d->foot.sequence<INT32_MAX){++d->foot.sequence;d->foot.clip=it->second;}
    }
    d->stepLimit=limit;d->stepReady=true;
    return d->foot;
}
void CoopStation::forget_actor_sound(const std::string &id) { d->actorSounds.erase(id); }
void CoopStation::reconnect_listener_sound() { d->heard.reconnect(); }
void CoopStation::actor_step(const std::string &id,int sequence,int clip,Vec3 where,bool muted,bool local) {
    if(!d->host || !d->actorSounds[id].step.consume(sequence,clip,now(),muted) || !d->footSounds.count(clip))return;
    where.y-=.8f;
    publish_sound({0,now(),SoundKind::step,id,"",clip,where},!local);
}
void CoopStation::actor_gear(const std::string &id,bool torch,bool tablet,Vec3 where,bool muted,bool local) {
    if(!d->host)return;
    const int changes=d->actorSounds[id].gearChanges(torch,tablet,muted);
    if(!changes)return;
    where.y+=.55f;
    if(changes&1)publish_sound({0,now(),SoundKind::gear,id,"",int(torch),where},!local);
    if(changes&2)publish_sound({0,now(),SoundKind::gear,id,"",2+int(tablet),where},!local);
}
void CoopStation::publish_sound(StationSound sound,bool playOnHost){
    d->sounds.publish(std::move(sound));
    if(playOnHost)play_sound(d->sounds.events.back());
}
void CoopStation::bind_gear_audio(){
    // The introduction reparents FirstPersonCamera (and ItemsRoot) outside the
    // FPSPlayer hierarchy. Bind the authored rig independently of its current parent.
    auto camera=unity.transform(unity.call(d->player.get(),"get_PlayerCamera"));
    auto rig=unity.call(camera,"Find","System.String",{unity.string_new("FirstPersonItemCamera/ItemsRoot/Computer")});
    auto tablet=unity.component(unity.go(rig),unity.game("PlayerItemTablet"));
    if(!unity.alive(tablet)){
        auto cached=d->equipment.get();
        if(unity.alive(cached))tablet=cached;
        else for(auto obj:unity.all(unity.game("PlayerItemTablet"))){
            if(!unity.alive(obj) || unity.text(unity.call(obj,"get_name"))!="Computer")continue;
            if(tablet){tablet=nullptr;break;} // Ambiguous additive scene; retry after the transition.
            tablet=obj;
        }
    }
    if(!unity.alive(tablet))return;
    d->equipment.reset(tablet);
    auto flashlight=unity.field(tablet,"FlashLight");
    const char* gearKeys[]={"LightOffSound","LightOnSound","TabletOffSound","TabletOnSound"};
    for(int i=0;i<4;++i){
        // The local flashlight uses its own on/off source. Its tablet controller
        // also references these same two authored clips in both mobile builds.
        auto clip=i<2?unity.field(flashlight,gearKeys[i]):nullptr;
        if(!unity.alive(clip))clip=unity.field(tablet,gearKeys[i]);
        if(unity.alive(clip))d->gearClips[i].reset(clip);
    }
}
void CoopStation::play_sound(const StationSound &sound){
    auto rejected=[&](const char* reason,double distance=-1.){
        ++d->rejectedAudio[reason];
        d->lastRejected={{"event",sound.id},{"kind",int(sound.kind)},{"slot",sound.clip},{"reason",reason},{"distance",distance}};
    };
    if(!sound.actor.empty() && sound.actor==d->listener){rejected("operator-local");return;}
    Obj clip=nullptr,owner=nullptr;
    float range=24,volume=1;
    if(sound.kind==SoundKind::step){
        auto it=d->footSounds.find(sound.clip);
        if(it!=d->footSounds.end())clip=it->second.get();
        range=(sound.clip/256==2 || sound.clip/256==3)?25:17;
    }else if(sound.kind==SoundKind::gear){
        if(sound.clip>=0 && sound.clip<4){
            clip=d->gearClips[sound.clip].get();
            if(!unity.alive(clip) && now()>=d->retryGearAudio){
                d->retryGearAudio=now()+.3;
                bind_gear_audio();clip=d->gearClips[sound.clip].get();
            }
        }
        range=12;
    }else{
        auto it=d->items.find(sound.object);
        if(sound.kind==SoundKind::pickup){
            auto alias=d->uniquePickups.find(sound.object);
            if(alias!=d->uniquePickups.end())it=d->items.find(alias->second);
        }
        if(it==d->items.end())return;
        auto& item=it->second;owner=item.transform.get();
        if(sound.kind==SoundKind::attack && item.kind==Kind::enemy){
            auto variant=screamer(item,sound.clip);
            if(!variant)variant=screamer(item,0);
            if(!variant)return;
            if(d->effectsEnemy!=item.key || !d->deathPresentation)playAttack(item,variant,nullptr);
            // The personal screamer track belongs to the victim. Witnesses hear the
            // original detective's fear vocal from his body across the station.
            auto audio=d->fearSounds.get();
            if(audio && unity.array_length(audio))clip=unity.elements<Obj>(audio)[sound.id%unity.array_length(audio)];
            range=44;
        }else if(sound.kind==SoundKind::enemyStep && item.kind==Kind::enemy){
            if(sound.clip<0 || size_t(sound.clip)>=item.sounds.size())return;
            auto arr=item.sounds[sound.clip].get();
            if(arr && unity.array_length(arr))clip=unity.elements<Obj>(arr)[sound.id%unity.array_length(arr)];
            range=29;
        }else{
            if(item.sounds.empty())return;
            size_t variant=sound.kind==SoundKind::door?size_t(sound.clip):sound.id%item.sounds.size();
            if(variant<item.sounds.size())clip=item.sounds[variant].get();
            range=sound.kind==SoundKind::door?30:16;
        }
    }
    if(!unity.alive(clip)){rejected("clip-unavailable");return;}
    auto camera=unity.transform(unity.call(d->player.get(),"get_PlayerCamera"));
    if(!unity.alive(camera)){rejected("listener-unavailable");return;}
    auto listener=pos(camera);
    if(dist(listener,sound.position)>=range){rejected("out-of-range",dist(listener,sound.position));return;}
    auto settings=d->gameAudioSettings.get();
    if(settings)volume=std::clamp(unity.value<float>(unity.field(settings,"SoundsVolume"),1.f),0.f,1.f);
    bool open=lineClear(listener,sound.position,unity.alive(owner)?owner:nullptr,d->playerTransform.get());
    if(d->audio.play(clip,sound.position,listener,volume,range,open,now())){
        ++d->heardKinds[size_t(sound.kind)];
        const auto right=unity.value<Vec3>(unity.call(camera,"get_right"));
        const auto p=sound.position;
        const float side=((p.x-listener.x)*right.x+(p.y-listener.y)*right.y+(p.z-listener.z)*right.z)
            / std::max(.001f,dist(listener,p));
        d->lastHeard={{"event",sound.id},{"kind",int(sound.kind)},{"source",as_json(p)},{"listener",as_json(listener)},
            {"right",side},{"distance",dist(p,listener)},{"obstructed",!open},{"clip",unity.text(unity.call(clip,"get_name"))}};
    }else rejected(volume<=0?"game-muted":"voice-unavailable",dist(listener,sound.position));
}
void CoopStation::witness_death(const std::string &enemyKey,const std::string &victim,Vec3 position,bool hidden) {
    if(!valid() || !d->host || victim.empty())return;
    auto found=d->items.find(enemyKey);
    if(found==d->items.end() || found->second.kind!=Kind::enemy)return;
    int hide=0;
    if(hidden){
        float nearest=1.25f;
        for(auto& [key,area]:d->hidingAreas){
            auto col=area.collider.get();
            if(!unity.alive(col) || !property(col,"get_enabled"))continue;
            auto closest=unity.call(col,"ClosestPoint","UnityEngine.Vector3",{&position});
            if(!closest)continue;
            float distance=dist(position,unity.value<Vec3>(closest));
            if(distance<nearest){hide=area.type;nearest=distance;}
        }
    }
    publish_sound({0,now(),SoundKind::attack,victim,enemyKey,hide,position},victim!=d->listener);
}
bool CoopStation::apply_death_effect(const std::string &enemyKey) {
    if (!valid() || d->deathPresentation)
        return false;
    auto found = d->items.find(enemyKey);
    if (found == d->items.end() || found->second.kind != Kind::enemy)
        return false;
    auto &enemy = found->second;
    auto player = d->player.get();
    int hide = 0;
    auto cabinet = unity.field(player, "CurrentWardrobe");
    int state = integer(player, "State");
    if ((state == 3 || state == 4) && unity.alive(cabinet))
        hide = integer(cabinet, "LocationType", 0);
    auto variant = screamer(enemy, hide);
    if (!variant) variant = screamer(enemy, 0);
    if (!variant) return false;
    auto camera = unity.transform(unity.call(player, "get_PlayerCamera"));
    if (!unity.alive(camera))
        return false;
    auto originalParent=unity.call(camera,"get_parent");
    if(!active(enemy.object.get()))return false;
    auto rootPlayer=d->playerTransform.get();
    auto mode=returnCamera(originalParent==rootPlayer,d->normalCameraParent.get()==rootPlayer&&unity.alive(rootPlayer));
    d->cameraParent.reset(rootPlayer);
    if(mode==ReturnCamera::currentPlayerRig){
        d->cameraLocalPosition=unity.value<Vec3>(unity.call(camera,"get_localPosition"));
        d->cameraLocalRotation=unity.value<Quat>(unity.call(camera,"get_localRotation"));
        d->cameraLocalScale=unity.value<Vec3>(unity.call(camera,"get_localScale"),{1,1,1});
    }else if(mode==ReturnCamera::lastPlayerRig){
        d->cameraLocalPosition=d->normalCameraLocal;
        d->cameraLocalRotation=d->normalCameraRotation;
        d->cameraLocalScale=d->normalCameraScale;
    }else{
        d->cameraLocalPosition=unity.value<Vec3>(unity.field(d->controller.get(),"m_OriginalCameraPosition"),{0,1,0});
        d->cameraLocalRotation={};d->cameraLocalScale={1,1,1};
    }
    auto controller=d->controller.get(),body=d->rigidbody.get();
    d->restoreController=property(controller,"get_enabled");
    d->restoreKinematic=property(body,"get_isKinematic");
    unity.call(player,"OnScreamEventStart");
    // Attack.MoveNext also disables the component writing first-person camera
    // transforms and freezes the local body until the authored view is over.
    setBool(controller,"get_enabled","set_enabled",false);
    setBool(body,"get_isKinematic","set_isKinematic",true);
    d->deathPresentation=true;
    d->effectsEnemy=enemyKey;
    if(enemy.type!="Owl")d->screamLight.begin(enemy.script.get());
    playAttack(enemy,variant,unity.field(player,"Audio"),true);
    float duration=unity.value<float>(unity.field(variant,"Length"),.75f);
    d->deathClock.start(now(),duration);
    bool parent=boolean(variant,"IsCameraParenting"),offset=boolean(variant,"IsCameraOffset");
    auto target=enemy.transform.get();
    auto locator=parent?unity.stat(unity.game("Animatronic"),"FindTransformInChildren",
                      "UnityEngine.Transform,System.String",{target,unity.string_new("Cam_locator")}):nullptr;
    bool haveLocator=unity.alive(locator);
    if(haveLocator)unity.call(camera,"set_parent","UnityEngine.Transform",{locator});
    if((!parent||haveLocator)&&screamerOffsets(enemy.type=="Owl",parent,offset)){
        auto euler=unity.value<Vec3>(unity.field(variant,"CameraRotationOffset"));
        auto local=unity.value<Vec3>(unity.field(variant,"CameraPositionOffset"));
        unity.call(camera,"set_localEulerAngles","UnityEngine.Vector3",{&euler});
        unity.call(camera,"set_localPosition","UnityEngine.Vector3",{&local});
    }
    auto eye=pos(camera),root=pos(target);
    auto head=unity.call(target,"Find","System.String",{unity.string_new("BaseBone1/HzBone/ChestBone/L_NeckBone/L_HeadBone")});
    auto headPosition=unity.alive(head)?pos(head):root;
    if(!unity.alive(head))headPosition.y+=d->standing.halfHeight*1.5f;
    auto animator=enemy.animator.get();int layer=0;
    auto stateInfo=unity.call(animator,"GetCurrentAnimatorStateInfo","System.Int32",{&layer});
    int stateHash=integer(stateInfo,"m_FullPath",0);
    auto parameter=unity.text(unity.field(variant,"AnimatorParameter"));
    const char* statePath=screamerState(parameter);
    int desiredHash=statePath?unity.value<int>(unity.stat(unity.cls("UnityEngine.AnimationModule.dll","UnityEngine","Animator"),
                         "StringToHash","System.String",{unity.string_new(statePath)})):0;
    bool sampled=desiredHash&&stateHash==desiredHash;
    bool usable=(!parent||haveLocator)&&sampled&&safeAttackEye(eye.y-root.y,2*d->standing.halfHeight,dist(eye,root));
    if(!usable){
        // Stay at the victim's real eye if the mesh/animation has not supplied
        // a valid camera pose. Never frame a bind-pose bone below the floor.
        release_death_camera();
        unity.call(camera,"LookAt","UnityEngine.Vector3",{&headPosition});
        d->fallbackAim=true;
    }
    d->lastScreamer={{"variant",parameter},{"stateSampled",sampled},{"stateHash",stateHash},{"duration",duration},
                     {"locator",haveLocator},{"authoredView",usable},{"eye",as_json(eye)},{"enemy",as_json(root)},
                     {"head",as_json(headPosition)},{"forward",as_json(unity.value<Vec3>(unity.call(camera,"get_forward")))}};
    if(unity.log)unity.log(("CASE local screamer "+d->lastScreamer.dump()).c_str());
    return true;
}
bool CoopStation::death_menu_ready(){
    d->deathClock.causePending(now());
    return d->deathClock.menuReady(now());
}
void CoopStation::release_death_camera(){
    if(!d->cameraParent.id&&!d->fallbackAim)return;
    auto camera=unity.transform(unity.call(d->player.get(),"get_PlayerCamera"));
    if(d->fallbackAim){
        if(unity.alive(camera)&&unity.call(camera,"get_parent")==d->playerTransform.get())
            unity.call(camera,"set_localRotation","UnityEngine.Quaternion",{&d->cameraLocalRotation});
        d->fallbackAim=false;
    }
    if(!d->cameraParent.id)return;
    auto parent=d->cameraParent.get();
    if(!unity.alive(parent))parent=d->playerTransform.get();
    if(unity.alive(parent)&&unity.alive(camera)){
        unity.call(camera,"set_parent","UnityEngine.Transform",{parent});
        unity.call(camera,"set_localScale","UnityEngine.Vector3",{&d->cameraLocalScale});
        unity.call(camera,"set_localPosition","UnityEngine.Vector3",{&d->cameraLocalPosition});
        unity.call(camera,"set_localRotation","UnityEngine.Quaternion",{&d->cameraLocalRotation});
    }
    d->cameraParent.reset();
}

namespace {
bool ownCollider(Obj collider, Obj player) {
    auto t = unity.transform(collider);
    return t &&
           (t == player || unity.value<bool>(unity.call(t, "IsChildOf", "UnityEngine.Transform", {player})));
}
bool probeSpawn(Vec3 anchor, const CapsuleShape &capsule, Obj player, Vec3 &standing) {
    auto physics = unity.cls("UnityEngine.PhysicsModule.dll", "UnityEngine", "Physics");
    auto query = unity.method(physics, "RaycastAll",
                              "UnityEngine.Vector3,UnityEngine.Vector3,System.Single,System.Int32,"
                              "UnityEngine.QueryTriggerInteraction");
    auto overlap =
        unity.method(physics, "OverlapSphere",
                     "UnityEngine.Vector3,System.Single,System.Int32,UnityEngine.QueryTriggerInteraction");
    if (!query || !overlap || !capsule.valid())
        return false;
    // Prefer the requested spot; use the same level's neighbours when it lies in a wall or prop.
    const Vec2 offsets[] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
    for (auto offset : offsets) {
        Vec3 start = anchor;
        start.x += offset.x * (capsule.radius * 2.f + .1f);
        start.z += offset.y * (capsule.radius * 2.f + .1f);
        start.y += capsule.halfHeight + .35f;
        Vec3 down{0, -1, 0};
        float length = capsule.halfHeight * 3.f + .7f;
        int mask = -5, ignoreTriggers = 1;
        auto hits = unity.invoke(query, nullptr, {&start, &down, &length, &mask, &ignoreTriggers});
        if (!hits)
            return false;
        std::vector<std::pair<float, Vec3>> candidates;
        for (int i = 0; i < int(unity.array_length(hits)); i++) {
            auto hit = unity.call(hits, "GetValue", "System.Int32", {&i});
            auto collider = boxedGetter(hit, "get_collider");
            auto normal = unity.value<Vec3>(boxedGetter(hit, "get_normal"));
            if (!collider || ownCollider(collider, player) || !capsule.support(normal.y))
                continue;
            auto contact = unity.value<Vec3>(boxedGetter(hit, "get_point"));
            candidates.emplace_back(std::abs(capsule.standingPivot(contact.y) - anchor.y), contact);
        }
        std::sort(candidates.begin(), candidates.end(),
                  [](const auto &a, const auto &b) { return a.first < b.first; });
        for (auto &candidate : candidates) {
            auto floor = candidate.second;
            bool clear = capsule.checkClearance(floor.y, [&](float y, float radius) {
                Vec3 center{floor.x, y, floor.z};
                auto colliders = unity.invoke(overlap, nullptr, {&center, &radius, &mask, &ignoreTriggers});
                if (!colliders)
                    return false;
                for (size_t j = 0; j < unity.array_length(colliders); j++)
                    if (!ownCollider(unity.elements<Obj>(colliders)[j], player))
                        return false;
                return true;
            });
            if (clear) {
                standing = {floor.x, capsule.standingPivot(floor.y), floor.z};
                return true;
            }
        }
    }
    return false;
}
} // namespace
CoverPose CoopStation::local_cover(float feetOffset) {
    if(!valid())return {};
    auto player=d->player.get();const int state=integer(player,"State");
    auto camera=unity.transform(unity.call(player,"get_PlayerCamera"));
    if(!unity.alive(camera))return {};
    // InsideProcess parents the camera before its first yield. CurrentWardrobe
    // is assigned only after the entry animation has completed.
    auto parent=unity.call(camera,"get_parent");
    std::string id;
    if(auto key=d->coverCameraKeys.find(parent);key!=d->coverCameraKeys.end())id=key->second;
    else if(state==3||state==4){
        auto key=d->hideKeys.find(unity.field(player,"CurrentWardrobe"));
        if(key!=d->hideKeys.end())id=key->second;
    }
    if(id.empty())return {};
    auto& area=d->hidingAreas.at(id);auto cover=area.script.get();
    // The native entry moves the camera rig; the standing collider can stay outside the furniture.
    auto feet=pos(camera);feet.y=pos(d->playerTransform.get()).y+feetOffset;
    bool inside=property(cover,"get_Inside");
    auto anim=area.animation.get(),name=unity.string_new(inside?"Enter":"Exit");
    auto motion=unity.call(anim,"get_Item","System.String",{name});
    bool playing=unity.value<bool>(unity.call(anim,"IsPlaying","System.String",{name}));
    float seconds=unity.value<float>(unity.call(motion,playing?"get_time":"get_length"));
    Quat view=rot(unity.field(cover,"CameraRoot"));
    return {id,feet,inside,std::clamp(seconds,0.f,15.f),rig::yaw(view)};
}
bool CoopStation::cover_in_reach(const CoverPose& pose,Vec3 actor){
    auto found=d->hidingAreas.find(pose.key);
    if(found==d->hidingAreas.end() || !unity.alive(found->second.exit.get()) ||
       !active(unity.go(found->second.script.get())) || boolean(found->second.script.get(),"Closed"))return false;
    const auto exit=pos(found->second.exit.get());
    const float interaction=unity.value<float>(unity.field(found->second.script.get(),"InteractDistance"),3.f);
    const float range=std::clamp(interaction+2.f,3.f,6.f);
    return dist(actor,exit)<=range && dist(pose.feet,exit)<=range;
}
int CoopStation::cover_type(const std::string& key)const{
    auto area=d->hidingAreas.find(key);return area==d->hidingAreas.end()?0:area->second.type;
}
void CoopStation::leave_rejected_cover(const std::string& key){
    if(key.empty()||!valid())return;
    auto p=d->player.get(),cover=unity.field(p,"CurrentWardrobe");
    auto found=d->hideKeys.find(cover);
    if(found==d->hideKeys.end()||found->second!=key)return;
    // Wait until the genuine entry coroutine relinquishes the player's camera.
    if(integer(p,"State")==4 && property(cover,"get_Inside"))
        unity.call(cover,"TryWardrobe","PlayerHandler",{p});
}
void CoopStation::present_covers(const std::map<std::string,CoverPose>& states){
    if(!valid())return;
    if(states.empty()&&d->remoteCovers.empty())return;
    const auto local=local_cover(0);
    for(const auto& [key,area]:d->hidingAreas){
        auto next=states.find(key);auto prev=d->remoteCovers.find(key);
        if(next==states.end()&&prev==d->remoteCovers.end())continue;
        if(key==local.key){d->remoteCovers.erase(key);continue;}
        const bool inside=next!=states.end()&&next->second.inside;
        const bool wasInside=prev!=d->remoteCovers.end()&&prev->second;
        if((inside!=wasInside || (next!=states.end()&&prev==d->remoteCovers.end()))&&unity.alive(area.animation.get())){
            auto anim=area.animation.get(),name=unity.string_new(inside?"Enter":"Exit");
            unity.call(anim,"Play","System.String",{name});
            if(next!=states.end()){
                auto clip=unity.call(anim,"get_Item","System.String",{name});
                float seconds=std::clamp(next->second.clipTime,0.f,std::max(0.f,unity.value<float>(unity.call(clip,"get_length"))));
                unity.call(clip,"set_time","System.Single",{&seconds});
                unity.call(anim,"Sample");
            }
        }
        if(next==states.end())d->remoteCovers.erase(key);else d->remoteCovers[key]=inside;
    }
}
void CoopStation::guard_local_spawn(double until){d->protectedUntil=until;}
bool CoopStation::safe_spawn(Vec3& position,Quat& facing){
    if(!valid()||!d->host)return false;
    std::vector<EnemyClearance> enemies;
    for(const auto* item:d->enemies)if(active(item->object.get()))
        enemies.push_back({pos(item->transform.get()),item->reach.radius});
    std::vector<std::pair<Vec3,Quat>> markers;
    auto before=d->checkpoints.lower_bound(story_index());
    while(before!=d->checkpoints.begin())markers.push_back((--before)->second);
    markers.emplace_back(d->entrance,d->entranceRotation);
    auto check=[&](Vec3 candidate,Quat rotation){
        if(!safeFromEnemies(candidate,enemies))return false;
        Vec3 grounded;
        if(!probeSpawn(candidate,d->standing,d->playerTransform.get(),grounded)||!safeFromEnemies(grounded,enemies))
            return false;
        position=grounded;facing=rotation;return true;
    };
    for(const auto& [point,rotation]:markers)if(check(point,rotation))return true;
    // If all earned points are camped, search their connected, unobstructed surroundings.
    for(const auto& [point,rotation]:markers)for(float radius:{5.f,9.f,13.f}){
        for(int i=0;i<8;++i){
            float angle=i*.7853981634f;
            Vec3 candidate{point.x+radius*std::cos(angle),point.y,point.z+radius*std::sin(angle)};
            if(safeFromEnemies(candidate,enemies) && lineClear(point,candidate,nullptr,d->playerTransform.get())
               && check(candidate,rotation))return true;
        }
    }
    return false;
}
void CoopStation::end_death_effect() {
    if (d->deathPresentation) {
        release_death_camera();
        setBool(d->controller.get(),"get_enabled","set_enabled",d->restoreController||d->stockAttack);
        setBool(d->rigidbody.get(),"get_isKinematic","set_isKinematic",d->stockAttack?d->bodyKinematic:d->restoreKinematic);
        bool no = false, yes = true;
        unity.call(d->player.get(), "HideOrShowItems", "System.Boolean", {&no});
        unity.call(first(unity.game("PlayerInterface")), "StatePlayerTips", "System.Boolean", {&yes});
        d->cameraParent.reset();
        d->deathPresentation = false;
    }
    auto it = d->items.find(d->effectsEnemy);
    if (it != d->items.end() && it->second.effectsParameter.id)
        endAttackAnimation(it->second);
    d->effectsEnemy.clear();
    d->deathClock.reset();
    d->screamLight.end();
}
bool CoopStation::respawn(Vec3 position, Quat rotation,bool joinFallback) {
    if (!valid())
        return false;
    Obj player = d->player.get(), t = d->playerTransform.get(), controller = d->controller.get();
    auto collider = d->playerCollider.get();
    auto measured = bodyShape(collider, t);
    d->standing.rememberStanding(measured);
    Vec3 safe;
    if (!probeSpawn(position, d->standing, t, safe) && (!joinFallback||!probeSpawn(d->entrance, d->standing, t, safe))) {
        unity.note("CASE co-op respawn: no clear grounded capsule at checkpoint or entrance");
        return false;
    }
    auto fn =
        unity.method(unity.object_get_class(player), "Respawn", "UnityEngine.Vector3,UnityEngine.Quaternion");
    if (!fn)
        return false;
    auto wardrobe = unity.field(player, "CurrentWardrobe");
    int state = integer(player, "State");
    if ((state == 3 || state == 4) && unity.alive(wardrobe)) {
        unity.call(wardrobe, "CancelWardrobe");
        unity.call(wardrobe, "StopWardrobeEffects");
    }
    bool restoreBody = d->deathPresentation || d->stockAttack || local_dead();
    end_death_effect();
    if (restoreBody) {
        setBool(collider, "get_enabled", "set_enabled", d->colliderEnabled);
        setBool(d->rigidbody.get(), "get_isKinematic", "set_isKinematic", d->bodyKinematic);
    }
    if (local_dead() || d->stockAttack) {
        // The stock Respawn overload handles aim/position only. Clear the terminal state in this match.
        int free = 1;
        auto stateField = unity.class_get_field_from_name(unity.object_get_class(player), "State");
        if (stateField)
            unity.field_set_value(player, stateField, &free);
        d->stockAttack = false;
    }
    unity.call(controller, "ClearInput");
    Vec3 zero{};
    auto body = d->rigidbody.get();
    if (unity.alive(body) && !property(body, "get_isKinematic")) {
        unity.call(body, "set_velocity", "UnityEngine.Vector3", {&zero});
        unity.call(body, "set_angularVelocity", "UnityEngine.Vector3", {&zero});
    }
    Obj error = nullptr;
    void *arguments[] = {&safe, &rotation};
    unity.runtime_invoke(fn, player, arguments, &error);
    if (error || !unity.alive(t) || !unity.alive(controller))
        return false;
    unity.call(t, "set_position", "UnityEngine.Vector3", {&safe});
    if (dist(pos(t), safe) > .04f)
        return false;
    if (unity.log)
        unity.log("CASE co-op grounded respawn completed");
    return true;
}
bool CoopStation::using_keypad() {
    for(auto door:d->tumblers)
        if(property(door->script.get(),"get_LockMode"))return true;
    for(auto door:d->puzzles)
        if(property(door->script.get(),"get_LockMode"))return true;
    return false;
}
CoopStation::json CoopStation::diagnostics() {
    json enemies = json::object();
    for (auto item : d->enemies) {
        auto owner = item->object.get(), script = item->script.get();
        if (!unity.alive(owner))
            continue;
        int visible = 0;
        for (auto &rend : item->renderers)
            if (active(unity.go(rend.get())) && property(rend.get(), "get_enabled"))
                ++visible;
        enemies[item->key] = {{"active", active(owner)},
                              {"renderers", visible},
                              {"enabled", property(script, "get_enabled")},
                              {"pos", as_json(pos(item->transform.get()))},
                              {"target", item->target},
                              {"brain", item->type == "Owl"
                                            ? int(boolean(script, "_isKillProcess"))
                                            : unity.value<int>(unity.call(script, "get_StateEx"), -1)}};
    }
    // Fingerprint what this scene actually rendered, once per diagnostics window.
    // Door state corrections run continuously; QA can compare four settled clients
    // without emitting the full directory of station paths on every phone.
    std::uint32_t doorHash=2166136261u;
    int doorCount=0, movingDoors=0;
    json controlDoor=nullptr;
    for (const auto &[key,item]:d->items) {
        if(item.kind!=Kind::door || !unity.alive(item.script.get())) continue;
        int pose=integer(item.script.get(),"_currentState");
        bool locked=property(item.script.get(),"get_DoorClosed");
        bool moving=property(item.doorAnimation.get(),"get_isPlaying");
        for(unsigned char byte:key) doorHash=(doorHash^byte)*16777619u;
        doorHash=(doorHash^(unsigned(pose+1)*2+locked))*16777619u;
        ++doorCount;
        movingDoors+=moving;
        if(item.clue.id) {
            auto q=unity.value<Quat>(unity.call(item.transform.get(),"get_localRotation"));
            controlDoor={{"pose",pose},{"locked",locked},{"revision",item.doorAuthority.revision},
                         {"moving",moving},{"hinge",as_json(q)}};
        }
    }
    std::string keypad;
    for (auto door : d->puzzles)
        if (property(door->script.get(), "get_LockMode")) {
            keypad = door->key;
            break;
        }
    auto camera = unity.transform(unity.call(d->player.get(), "get_PlayerCamera"));
    bool playerCamera = unity.alive(camera) && unity.value<bool>(unity.call(
        camera, "IsChildOf", "UnityEngine.Transform", {d->playerTransform.get()}));
    auto current=unity.field(d->interaction.get(),"m_CurrentCrosshairInteractable");
    if(!current)current=unity.field(d->interaction.get(),"m_CurrentInteractable");
    auto aimed=d->hideKeys.find(current);
    const auto cover=local_cover(0);
    json gearBindings=json::array();
    for(const auto& cached:d->gearClips)gearBindings.push_back(unity.alive(cached.get())?unity.text(unity.call(cached.get(),"get_name")):"");
    return {{"audio",{{"gearClips",std::move(gearBindings)},{"skipped",d->rejectedAudio},{"lastSkipped",d->lastRejected},
            {"seq",d->host?d->sounds.last:d->heard.last},{"played",d->audio.played},{"occluded",d->audio.occluded},
            {"reflections",d->audio.reflections},{"sampleScheduled",0},{"framePlayedReflections",d->audio.playedReflections},{"rooms",d->audio.room_count()},{"roomBoxes",d->audio.volumeCount},
            {"reflectionGain",d->audio.lastReflectionGain},{"reflectionDelayMs",1000*d->audio.lastReflectionDelay},{"exhaustedVoices",d->audio.dropped},{"missed",d->heard.missed},
            {"expired",d->heard.expired},{"footstepCatalog",d->footSounds.size()},{"playedByKind",d->heardKinds},{"last",d->lastHeard}}},
            {"localKeypad",keypad},{"doors",{{"count",doorCount},{"hash",doorHash},{"moving",movingDoors},{"control",controlDoor}}},
            {"doorCorrections",d->doorCorrections},{"lastDoorAction",d->lastDoorAction},{"lastDoorRequest",d->lastDoorRequest},{"lastDoorDenial",d->lastDoorDenial},{"lastMechanismRequest",d->lastMechanismRequest},{"lastMechanismDenial",d->lastMechanismDenial},{"lastScreamer",d->lastScreamer}, {"cameraAlive", unity.alive(camera)},
            {"playerPosition", as_json(pos(d->playerTransform.get()))}, {"view", as_json(rot(camera))},
            {"cover",cover.key},{"aimedCover",aimed==d->hideKeys.end()?std::string():aimed->second},
            {"cameraOnPlayer", playerCamera},
            {"controllerOn", property(d->controller.get(), "get_enabled")},
            {"controls", property(d->controller.get(), "get_ControlsEnabled")},
            {"cinematic", boolean(d->player.get(), "Cinematic")},
            {"story", story_index()},
            {"expectedStory", d->expectedStory},
            {"expectedMissionSeconds", d->expectedTimer},
            {"mismatches", d->afterApplyMismatch},
            {"energy", unity.value<int>(unity.call(d->energy.get(), "get_StationEnergyMode"), -1)},
            {"enemies", std::move(enemies)}};
}
void CoopStation::target(const std::map<std::string, Vec3> &activePlayers, const std::string &local,
                         const std::map<std::string, Vec3> &hiding, const std::map<std::string,std::string>& coverKeys,
                         const std::set<std::string>& protectedActors) {
    if (!valid() || !d->host)
        return;
    d->campaign.retain_actors(activePlayers,hiding);
    auto searchable=hiding;
    for(const auto& id:protectedActors)searchable.erase(id);
    for (auto &record : d->triggers) {
        auto &trigger = record.second;
        if (!active(unity.go(trigger.script.get())) || !unity.alive(d->playerCollider.get())) {
            trigger.inside.clear();
            continue;
        }
        std::set<std::string> inside;
        for (const auto &entry : activePlayers) {
            auto centre = entry.second;
            centre.y += .8f;
            for (auto &ref : trigger.colliders) {
                auto collider = ref.get();
                if (!unity.alive(collider) || !property(collider, "get_enabled"))
                    continue;
                auto closest = unity.call(collider, "ClosestPoint", "UnityEngine.Vector3", {&centre});
                if (closest && dist(unity.value<Vec3>(closest), centre) < .30f) {
                    inside.insert(entry.first);
                    break;
                }
            }
        }
        // The host's physical collider already delivers the local enter/exit events.
        if (!inside.count(local) && !trigger.inside.count(local)) {
            if (trigger.inside.empty() && !inside.empty())
                unity.call(trigger.script.get(), "OnTriggerEnter", "UnityEngine.Collider",
                           {d->playerCollider.get()});
            if (inside.empty() && !trigger.inside.empty() &&
                std::any_of(trigger.inside.begin(), trigger.inside.end(),
                            [&](const std::string &id) { return activePlayers.count(id) != 0; }))
                unity.call(trigger.script.get(), "OnTriggerExit", "UnityEngine.Collider",
                           {d->playerCollider.get()});
        }
        trigger.inside = std::move(inside);
    }
    for (auto &pair : d->items) {
        auto &item = pair.second;
        auto s = item.script.get();
        if (item.kind != Kind::enemy)
            continue;
        auto previousTarget=std::move(item.target);
        item.target.clear();
        updateReach(item);
        if (!active(item.object.get()) || !property(s, "get_isActiveAndEnabled"))
            continue;
        bool owl = item.type == "Owl";
        int state = owl ? -1 : unity.value<int>(unity.call(s, "get_StateEx"), -1);
        if (!owl)
            wardrobeSearch(item, state, d->searchName.get(), searchable, coverKeys, d->hideKeys, d->kills);
        if (state == 5 || state == 6 || state == 7 || (!owl && boolean(s, "_isJumpProcess")))
            continue;
        bool sees = owl ? boolean(s, "CanSeePlayer") : property(s, "get_CanSee"),
             hears = !owl && property(s, "get_CanHear");
        if (!sees && !hears)
            continue;
        Vec3 enemy = pos(item.transform.get()), origin = enemy;
        origin.y += 1.0f;
        float range =
            owl ? item.reach.radius : std::max(float(integer(s, "SearchDistance", 10)), item.reach.radius);
        auto eyes = owl ? nullptr : unity.field(s, "_eyes");
        std::string chosen;
        bool chosenSeen = false;
        Vec3 goal{};
        float best = range;
        for (const auto &entry : activePlayers) {
            if(protectedActors.count(entry.first))continue;
            auto pawn = entry.second;
            float distance = dist(enemy, pawn);
            if (distance > best || std::abs(enemy.y - pawn.y) > 2.25f)
                continue;
            bool seen = sees;
            if (entry.first == local) {
                seen = sees && (owl ? boolean(s, "_owlSawPlayer") : property(eyes, "get_IsSawPlayer"));
            } else if (!owl && sees) {
                if (!d->sightTarget.id) {
                    auto marker = unity.create("CASE cooperative sight target");
                    d->sightTarget.reset(marker);
                    d->sightTransform.reset(unity.transform(marker));
                    if (marker)
                        unity.active(marker, false);
                }
                auto transform = d->sightTransform.get();
                unity.call(transform, "set_position", "UnityEngine.Vector3", {&pawn});
                float fov = float(integer(eyes, "fovAngle", 0));
                seen =
                    transform &&
                    unity.value<bool>(unity.call(eyes, "IsPlayerVisibleInCamera",
                                                 "UnityEngine.Transform,UnityEngine.Transform,System.Single",
                                                 {unity.transform(eyes), transform, &fov}));
            }
            if (!seen && (!hears || distance > 2.f))
                continue;
            pawn.y += 1.0f;
            if (!lineClear(origin, pawn, entry.first == local ? d->playerTransform.get() : nullptr,
                           item.transform.get()))
                continue;
            chosen = entry.first;
            chosenSeen = seen;
            goal = entry.second;
            best = distance;
        }
        if (chosen.empty()){
            if(!previousTarget.empty() &&
               clearLostChase(state,activePlayers.count(previousTarget)&&!protectedActors.count(previousTarget),false)){
                int patrol=2;
                unity.call(s,"set_StateEx","AnimatronicState",{&patrol});
            }
            continue;
        }
        item.target = chosen;
        if (chosenSeen && item.reach.encounter(best, now()))
            d->kills.emplace(chosen, item.key);
        else if (chosen != local && !owl && property(item.agent.get(), "get_isActiveAndEnabled"))
            unity.call(s, "MoveTo", "UnityEngine.Vector3", {&goal});
    }
}
std::map<std::string, std::string> CoopStation::take_kills() {
    std::map<std::string, std::string> out;
    out.swap(d->kills);
    return out;
}
} // namespace station
