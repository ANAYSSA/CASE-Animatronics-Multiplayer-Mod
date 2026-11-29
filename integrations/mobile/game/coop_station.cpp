#include "coop_station.hpp"
#include "station_encounter.hpp"
#include "death_presentation.hpp"
#include "spatial_audio.hpp"
#include "campaign_actions.hpp"
#include "station_policy.hpp"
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
    Vec3 lastPickupPosition{};
    int previousDoor = -1, lastPhoneStory = -1;
    Ref clue, keypad;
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
                for (const auto &actor : hiding) {
                    auto feet = actor.second;
                    auto closest = unity.alive(volume) && property(volume, "get_enabled")
                                       ? unity.call(volume, "ClosestPoint", "UnityEngine.Vector3", {&feet})
                                       : nullptr;
                    bool inside =
                        closest ? dist(feet, unity.value<Vec3>(closest)) < .6f : dist(feet, centre) < 1.6f;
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
    struct HidingArea {Ref collider;int type;};
    std::vector<HidingArea> hidingAreas;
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
    std::set<std::string> cards;
    std::map<std::string, std::string> kills;
    std::map<std::string, std::string> uniquePickups;
    std::map<Obj, std::string> interactions;
    std::set<std::string> pressed;
    std::vector<std::pair<std::string, Ref>> lamps;
    Ref energy, rigidbody, controller, cameraParent;
    Vec3 cameraLocalPosition{};
    Quat cameraLocalRotation{};
    int expectedStory = -1;
    double expectedTimer = -1;
    unsigned afterApplyMismatch{};
    std::vector<Item *> enemies, puzzles;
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
    if(host)for(auto closet:unity.all(unity.game("Interactible_Wardrobe"))){
        auto inside=unity.field(closet,"ColliderInside");
        int type=integer(closet,"LocationType",-1);
        if(unity.alive(inside) && type>=1 && type<=3)d->hidingAreas.push_back({Ref(inside),type});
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
    std::map<Obj, int> indices;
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
                if (integer(script, "DoorTypeKey") == 1)
                    item.clue.reset(unity.field(script, "CodeTexture"));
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
            if(item.soundDoor>=0 && current>=0 && current!=item.soundDoor)
                publish_sound({0,now(),SoundKind::door,"",item.key,current==2?1:0,pos(item.transform.get())},true);
            item.soundDoor=current;
            if (unity.alive(item.clue.get()))
                o["clue"] = unity.text(unity.call(item.clue.get(), "get_text"));
            o["closed"] = property(script, "get_DoorClosed");
            o["on"] = property(script, "get_IsOn");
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
    return {{"campaign",d->campaign.capture(story,now())},{"soundSeq",d->sounds.last},{"sounds",std::move(sounds)},{"missionTime", timer},
            {"energy", energy},
            {"lamps", std::move(lamps)},
            {"story", story},
            {"storyKey", std::move(storyKey)},
            {"triggers", std::move(stages)},
            {"props", std::move(props)},
            {"pickups", std::move(pickups)}};
}
void CoopStation::apply(const json &state, double hostStamp) {
    if (!valid() || d->host || !state.is_object())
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
    int desired = int(num(state, "story", -1));
    auto story = d->story.get();
    auto key = text(state, "storyKey");
    if (!key.empty()) {
        auto it = std::find(d->storyKeys.begin(), d->storyKeys.end(), key);
        desired = it == d->storyKeys.end() ? -1 : int(it - d->storyKeys.begin()) + 1;
    }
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
    d->campaign.apply(field(state,"campaign"),desired,now());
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
            if (found == d->items.end() && pickups) {
                auto alias = d->uniquePickups.find(text(o, "id"));
                if (alias != d->uniquePickups.end() && !alias->second.empty())
                    found = d->items.find(alias->second);
            }
            if (found == d->items.end())
                continue;
            auto &item = found->second;
            if ((item.kind == Kind::pickup) != pickups)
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
            if (item.kind == Kind::mechanism) {
                if (!field(o, "on").is_boolean())
                    continue;
                bool on = flag(o, "on");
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
                setBool(s, "get_enabled", "set_enabled", false);
                setBool(item.agent.get(), "get_enabled", "set_enabled", false);
                setBool(item.findDoor.get(), "get_enabled", "set_enabled", false);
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
                auto clue = item.clue.get();
                if (unity.alive(clue) && field(o, "clue").is_string()) {
                    auto value = text(o, "clue");
                    if (keypadEntry(value, value) && unity.text(unity.call(clue, "get_text")) != value)
                        unity.call(clue, "set_text", "System.String", {unity.string_new(value.c_str())});
                }
                if (!flag(o, "closed") && property(s, "get_LockMode"))
                    setBool(s, "get_LockMode", "set_LockMode", false);
                setBool(s, "get_IsOn", "set_IsOn", flag(o, "on"));
                setBool(s, "get_DoorClosed", "set_DoorClosed", flag(o, "closed"));
                int dg = int(num(o, "door", -1)), current = integer(s, "_currentState");
                if (dg >= 0 && dg <= 2 && current != dg) {
                    if (dg == 2)
                        unity.call(s, "ForceClose");
                    else {
                        bool left = dg == 0;
                        unity.call(s, "ForceOpen", "System.Boolean", {&left});
                    }
                }
                item.previousDoor = dg;
                if (integer(s, "_currentState") != dg)
                    ++d->afterApplyMismatch;
            } else {
                if (field(o, "position").is_object() && field(o, "rotation").is_object()) {
                    auto location = point(field(o, "position"));
                    auto rotation = orient(field(o, "rotation"));
                    if (item.kind == Kind::enemy) {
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
            d->kills.emplace("host", item->key);
            d->stockAttack = true;
        }
    }
    if (!d->host) {
        for (auto door : d->puzzles) {
            auto go = unity.field(door->script.get(), "_currentLockObject");
            if (unity.alive(go) && (!unity.alive(door->keypad.get()) || unity.go(door->keypad.get()) != go)) {
                auto panel = unity.component(go, unity.cls("Assembly-CSharp.dll", "LHToolkit", "LHElectroPanelLock"));
                if (unity.alive(panel)) {
                    door->keypad.reset(panel);
                    door->lastKeyInput.clear();
                }
            }
        }
    }
    bool pressed = property(d->input.get(), "get_ActionClick");
    bool edge = pressed && !d->actionDown;
    if (edge && !d->host) {
        auto picked = unity.field(d->interaction.get(), "m_CurrentCrosshairInteractable");
        if (!picked)
            picked = unity.field(d->interaction.get(), "m_CurrentInteractable");
        d->campaign.press(picked);
        auto it = d->interactions.find(picked);
        if (it != d->interactions.end())
            d->pressed.insert(it->second);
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
        int door = item.kind == Kind::door && live ? integer(s, "_currentState") : -1;
        bool doorChange =
            item.kind == Kind::door && item.previousDoor >= 0 && door >= 0 && door != item.previousDoor;
        bool vanished = item.kind == Kind::pickup && item.previousLive && !live;
        bool use = pressed.count(item.key) != 0;
        if (item.clue.id) {
            // Keep the managed panel reference until its last typed value is read. On a correct digit
            // the original Unity panel destroys its GameObject before the next network tick.
            auto panel = item.keypad.get();
            if (panel) {
                auto entered = unity.text(unity.field(panel, "InputCode"));
                if (entered.size() > 32)
                    entered.erase(0, entered.size() - 32);
                auto clue = unity.text(unity.call(item.clue.get(), "get_text"));
                if (entered != item.lastKeyInput && keypadEntry(entered, clue))
                    out.push_back({{"action", "keypad"}, {"input", entered}, {"key", item.key}});
                item.lastKeyInput = std::move(entered);
                if (!unity.alive(panel))
                    item.keypad.reset();
            }
            if (property(s, "get_DoorClosed")) {
                item.previousDoor = door;
                continue; // The guest's keypad never commandeers the host's camera.
            }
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
        if (live && dist(pos(item.transform.get()), playerPos) > 4)
            use = doorChange = changed = false;
        if (item.kind == Kind::pickup && (vanished || use))
            item.retryPickupUntil = t + 8.;
        const bool retryPickup = item.kind == Kind::pickup && t < item.retryPickupUntil &&
                                 dist(playerPos, item.lastPickupPosition) <= 4;
        if ((doorChange || vanished || use || changed || retryPickup) && t - item.lastIntent > .45) {
            out.push_back({{"action", mechanism ? "use" : (item.kind == Kind::door ? "door" : "pickup")},
                           {"id", item.identity},
                           {"want", item.lastOn},
                           {"key", item.key},
                           {"from", item.previousDoor}});
            item.lastIntent = t;
        }
        item.previousDoor = door;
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
        if (found == d->items.end()) {
            auto alias = d->uniquePickups.find(text(intent, "id"));
            if (alias != d->uniquePickups.end() && !alias->second.empty())
                found = d->items.find(alias->second);
        }
        if (found == d->items.end())
            continue;
        auto &item = found->second;
        const std::string action = text(intent, "action");
        bool keypad = action == "keypad" && item.kind == Kind::door && item.clue.id;
        if (!keypad && (action != "door" || item.kind != Kind::door) &&
            (action != "pickup" || item.kind != Kind::pickup) &&
            (action != "use" || item.kind != Kind::mechanism || item.type == "Telephone"))
            continue;
        auto s = item.script.get();
        auto g = item.object.get();
        if (!item.claim.available() || !active(g) || !unity.alive(s) || !property(s, "get_isActiveAndEnabled"))
            continue;
        Vec3 target = pos(item.transform.get());
        Vec3 origin = where;
        origin.y += .9f;
        float reach = 3.f;
        if (item.interact.get()) {
            float configured = unity.value<float>(unity.field(item.interact.get(), "InteractDistance"));
            if (configured > 0)
                reach = configured;
        }
        if (dist(origin, target) > reach || now() - item.lastIntent < .45)
            continue;
        if (!lineClear(origin, target, item.transform.get(), d->playerTransform.get()))
            continue;
        if (keypad) {
            auto point = unity.field(d->story.get(), "CurrentStoryPoint");
            auto clue = unity.call(item.clue.get(), "get_text");
            auto entered = text(intent, "input");
            // LHElectroPanelLock.Enter(false) uses this String.Contains comparison then sends
            // "Unlock" to the owning door. Never open a keypad camera on the host for a peer.
            bool allowed = acceptsKeypad(entered, unity.text(clue), property(s, "get_DoorClosed"),
                property(s, "CanInteract"), unity.alive(point) && unity.field(point, "Door") == s, [&] {
                    auto input = unity.string_new(entered.c_str());
                    return unity.value<bool>(unity.call(input, "Contains", "System.String", {clue}));
                });
            if (allowed) {
                item.lastIntent = now();
                if (property(s, "get_LockMode")) {
                    unity.call(s, "Unlock"); // The host is using this same keypad.
                } else {
                    // SetDoorClosed(false) dispatches the authored OnDoorUnlocked delegate, including
                    // mission progress. The local SetLookMode(false) branch is only for the operator.
                    bool no = false;
                    unity.call(s, "set_DoorClosed", "System.Boolean", {&no});
                    auto sound = unity.field(s, "ElectroDoorOpenSound");
                    if (unity.alive(sound))
                        unity.call(s, "PlaySound", "UnityEngine.AudioClip", {sound});
                    unity.call(s, "TryInteract", "UnityEngine.GameObject", {d->playerGo.get()});
                }
            }
        } else if (item.kind == Kind::mechanism) {
            auto source = item.type == "Interactible_Lamp" ? unity.call(s, "get_Light") : s;
            if (!unity.alive(source) || !field(intent, "want").is_boolean() ||
                property(source, "get_IsOn") == flag(intent, "want") || !property(s, "CanInteract"))
                continue;
            item.lastIntent = now();
            item.soundOperator=actor;
            unity.call(s, "TryInteract", "UnityEngine.GameObject", {d->playerGo.get()});
        } else if (item.kind == Kind::door) {
            int type = integer(s, "DoorTypeKey");
            if ((type == 1 || type == 3) && property(s, "get_DoorClosed"))
                continue; // Only the player at the puzzle can operate their keypad or lockpicks.
            int previous = int(num(intent, "from", -1));
            if (previous >= 0 && integer(s, "_currentState") != previous)
                continue;
            if (!property(s, "CanInteract"))
                continue;
            item.lastIntent = now();
            item.soundOperator=actor;
            unity.call(s, "TryInteract", "UnityEngine.GameObject", {d->playerGo.get()});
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
        for(auto& area:d->hidingAreas){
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
bool CoopStation::respawn(Vec3 position, Quat rotation) {
    if (!valid())
        return false;
    Obj player = d->player.get(), t = d->playerTransform.get(), controller = d->controller.get();
    auto collider = d->playerCollider.get();
    auto measured = bodyShape(collider, t);
    d->standing.rememberStanding(measured);
    Vec3 safe;
    if (!probeSpawn(position, d->standing, t, safe) && !probeSpawn(d->entrance, d->standing, t, safe)) {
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
    std::string keypad;
    for (auto door : d->puzzles)
        if (property(door->script.get(), "get_LockMode")) {
            keypad = door->key;
            break;
        }
    auto camera = unity.transform(unity.call(d->player.get(), "get_PlayerCamera"));
    bool playerCamera = unity.alive(camera) && unity.value<bool>(unity.call(
        camera, "IsChildOf", "UnityEngine.Transform", {d->playerTransform.get()}));
    json gearBindings=json::array();
    for(const auto& cached:d->gearClips)gearBindings.push_back(unity.alive(cached.get())?unity.text(unity.call(cached.get(),"get_name")):"");
    return {{"audio",{{"gearClips",std::move(gearBindings)},{"skipped",d->rejectedAudio},{"lastSkipped",d->lastRejected},
            {"seq",d->host?d->sounds.last:d->heard.last},{"played",d->audio.played},{"occluded",d->audio.occluded},
            {"reflections",d->audio.reflections},{"sampleScheduled",d->audio.scheduledReflections},{"rooms",d->audio.room_count()},{"roomBoxes",d->audio.volumeCount},
            {"reflectionGain",d->audio.lastReflectionGain},{"reflectionDelayMs",1000*d->audio.lastReflectionDelay},{"exhaustedVoices",d->audio.dropped},{"missed",d->heard.missed},
            {"expired",d->heard.expired},{"footstepCatalog",d->footSounds.size()},{"playedByKind",d->heardKinds},{"last",d->lastHeard}}},
            {"localKeypad", keypad},{"lastScreamer",d->lastScreamer}, {"cameraAlive", unity.alive(camera)},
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
                         const std::map<std::string, Vec3> &hiding) {
    if (!valid() || !d->host)
        return;
    d->campaign.retain_actors(activePlayers,hiding);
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
        item.target.clear();
        updateReach(item);
        if (!active(item.object.get()) || !property(s, "get_isActiveAndEnabled"))
            continue;
        bool owl = item.type == "Owl";
        int state = owl ? -1 : unity.value<int>(unity.call(s, "get_StateEx"), -1);
        if (!owl)
            wardrobeSearch(item, state, d->searchName.get(), hiding, d->kills);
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
        if (chosen.empty())
            continue;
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
