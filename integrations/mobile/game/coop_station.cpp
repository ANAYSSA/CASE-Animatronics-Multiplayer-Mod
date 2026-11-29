#include "coop_station.hpp"
#include "station_encounter.hpp"
#include <chrono>
#include <cmath>

namespace station {
namespace {
using json = nlohmann::json;
enum class Kind { door, enemy, pickup };
struct Item {
    Kind kind;
    std::string type, key, card;
    Ref script, object, transform, animator, interact, agent, findDoor;
    bool claimed = false, previousLive = false;
    int previousDoor = -1;
    void *killField = nullptr;
    EncounterReach reach;
    SearchAttempts search;
    Ref searchedWardrobe;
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
void setBool(Obj obj, const char *get, const char *set, bool value) {
    if (unity.alive(obj) && property(obj, get) != value)
        unity.call(obj, set, "System.Boolean", {&value});
}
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
                    std::set<std::string> &kills) {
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
                            kills.insert(actor.first);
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
    std::set<std::string> cards, kills;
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
    auto colliderType = unity.cls("UnityEngine.PhysicsModule.dll", "UnityEngine", "Collider");
    d->playerCollider.reset(unity.component(d->playerGo.get(), colliderType));
    bool includeInactive = true;
    d->equipment.reset(unity.call(d->playerGo.get(), "GetComponentInChildren", "System.Type,System.Boolean",
                                  {unity.type(unity.game("PlayerItemTablet")), &includeInactive}));
    // Authored station trigger objects may have multiple box volumes on one GameObject.
    std::map<Obj, std::vector<Obj>> boxes;
    for (auto box : unity.all(unity.cls("UnityEngine.PhysicsModule.dll", "UnityEngine", "BoxCollider")))
        if (property(box, "get_isTrigger"))
            boxes[unity.go(box)].push_back(box);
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
    auto nav = unity.cls("UnityEngine.AIModule.dll", "UnityEngine.AI", "NavMeshAgent");
    auto animator = unity.cls("UnityEngine.AnimationModule.dll", "UnityEngine", "Animator");
    const char *types[] = {
        "Interactible_Door", "Animatronic",      "Cat",          "Owl",        "PickupKeyCard",
        "PickupBattery",     "PickupFlashlight", "PickupTablet", "PickupBook", "PickupLockpicks"};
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
            } else if (item.type.compare(0, 6, "Pickup") == 0) {
                item.kind = Kind::pickup;
                item.interact.reset(unity.component(go, unity.game("Interactible_Pickup")));
                if (item.type == "PickupKeyCard") {
                    item.card = unity.text(unity.field(script, "CardID"));
                    if (!item.card.empty())
                        d->cards.insert(item.card);
                }
            } else {
                item.kind = Kind::enemy;
                item.animator.reset(unity.component(go, animator));
                item.agent.reset(unity.component(go, nav));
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
            const auto key = item.key;
            d->items.emplace(key, std::move(item));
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
        bool live = unity.alive(go), visible = live && self(go) && !item.claimed;
        json o = {{"key", item.key}, {"active", visible}};
        if (live) {
            o["position"] = as_json(pos(item.transform.get()));
            o["rotation"] = as_json(rot(item.transform.get()));
        }
        if (item.kind == Kind::pickup) {
            if (!live && item.previousLive) {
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
            o["door"] = integer(script, "_currentState");
            o["locked"] = property(script, "get_LockMode");
            o["closed"] = property(script, "get_DoorClosed");
            o["on"] = property(script, "get_IsOn");
        } else {
            o["door"] = -1;
            int layer = 0;
            auto anim = item.animator.get();
            if (active(go) && anim && property(anim, "get_isActiveAndEnabled")) {
                auto state = unity.call(anim, "GetCurrentAnimatorStateInfo", "System.Int32", {&layer});
                o["animation"] = integer(state, "m_FullPath", 0);
                o["phase"] = unity.value<float>(boxedGetter(state, "get_normalizedTime"));
            }
        }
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
    return {{"story", story},
            {"storyKey", std::move(storyKey)},
            {"triggers", std::move(stages)},
            {"props", std::move(props)},
            {"pickups", std::move(pickups)}};
}
void CoopStation::apply(const json &state) {
    if (!valid() || d->host || !state.is_object())
        return;
    int desired = int(num(state, "story", -1));
    auto story = d->story.get();
    auto key = text(state, "storyKey");
    if (!key.empty()) {
        auto it = std::find(d->storyKeys.begin(), d->storyKeys.end(), key);
        desired = it == d->storyKeys.end() ? -1 : int(it - d->storyKeys.begin()) + 1;
    }
    int current = unity.value<int>(unity.call(story, "GetIndex"), -1);
    // Completed story objects are destroyed. Advance through the live point once; replaying LoadPoint
    // from zero can invoke old delegates, duplicate checkpoint effects, or run a cutscene repeatedly.
    auto transition = std::make_pair(current, desired);
    if (current > 0 && current < desired && size_t(desired) <= d->storyKeys.size() &&
        transition != d->attemptedStory) {
        auto point = unity.field(story, "CurrentStoryPoint");
        if (unity.alive(point)) {
            d->attemptedStory = transition;
            bool fast = true;
            unity.call(point, "SkipMission", "System.Boolean", {&fast});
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
            if (found == d->items.end())
                continue;
            auto &item = found->second;
            if ((item.kind == Kind::pickup) != pickups)
                continue;
            auto g = item.object.get(), s = item.script.get();
            if (!unity.alive(g) || !unity.alive(s))
                continue;
            const bool visible = flag(o, "active");
            if (self(g) != visible)
                unity.active(g, visible);
            item.previousLive = active(g);
            if (!visible)
                continue;
            if (item.kind == Kind::door) {
                setBool(s, "get_LockMode", "set_LockMode", flag(o, "locked"));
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
            } else {
                if (field(o, "position").is_object() && field(o, "rotation").is_object())
                    move(item.transform.get(), point(field(o, "position")), orient(field(o, "rotation")));
                int layer = 0, hash = 0;
                const auto &a = field(o, "animation");
                if (a.is_number_integer())
                    hash = a.get<int>();
                auto anim = item.animator.get();
                float phase = num(o, "phase");
                if (anim && hash && property(anim, "get_isActiveAndEnabled")) {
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
CoopStation::json CoopStation::local_intents() {
    json out = json::array();
    if (!valid() || d->host || local_dead())
        return out;
    Obj selected = unity.field(d->interaction.get(), "m_CurrentCrosshairInteractable");
    if (!selected)
        selected = unity.field(d->interaction.get(), "m_CurrentInteractable");
    bool pressed = property(d->input.get(), "get_ActionClick"), edge = pressed && !d->actionDown;
    d->actionDown = pressed;
    const auto playerPos = pos(d->playerTransform.get());
    double t = now();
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
        bool use = edge && selected && (selected == s || selected == item.interact.get());
        if (live && dist(pos(item.transform.get()), playerPos) > 4)
            use = doorChange = false;
        if ((doorChange || vanished || use) && t - item.lastIntent > .45) {
            out.push_back({{"action", item.kind == Kind::door ? "door" : "pickup"},
                           {"key", item.key},
                           {"from", item.previousDoor}});
            item.lastIntent = t;
        }
        item.previousDoor = door;
        item.previousLive = live;
    }
    return out;
}
void CoopStation::accept(const json &inputs, Vec3 where) {
    if (!valid() || !d->host || !inputs.is_array() || !std::isfinite(where.x) || !std::isfinite(where.y) ||
        !std::isfinite(where.z))
        return;
    for (const auto &intent : inputs) {
        const auto found = d->items.find(text(intent, "key"));
        if (found == d->items.end())
            continue;
        auto &item = found->second;
        const std::string action = text(intent, "action");
        if ((action != "door" || item.kind != Kind::door) &&
            (action != "pickup" || item.kind != Kind::pickup))
            continue;
        auto s = item.script.get();
        auto g = item.object.get();
        if (item.claimed || !active(g) || !unity.alive(s) || !property(s, "get_isActiveAndEnabled"))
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
        if (item.kind == Kind::door) {
            int previous = int(num(intent, "from", -1));
            if (previous >= 0 && integer(s, "_currentState") != previous)
                continue;
            if (!property(s, "CanInteract"))
                continue;
            item.lastIntent = now();
            unity.call(s, "TryInteract", "UnityEngine.GameObject", {d->playerGo.get()});
        } else {
            if (integer(s, "PickupType") == 1 &&
                (!item.interact.get() || !property(item.interact.get(), "CanInteract")))
                continue;
            auto pick = unity.method(unity.object_get_class(s), "Pickup", "PlayerHandler,System.Boolean");
            if (!pick)
                continue;
            item.claimed = true;
            if (item.type == "PickupTablet")
                d->tablet = true;
            if (item.type == "PickupFlashlight")
                d->flashlight = true;
            bool sound = true;
            unity.invoke(pick, s, {d->player.get(), &sound});
        }
    }
}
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
bool CoopStation::local_dead() {
    return valid() && integer(d->player.get(), "State") == 2;
}
void CoopStation::respawn(Vec3 position, Quat rotation) {
    if (!valid())
        return;
    Obj p = d->player.get();
    int state = integer(p, "State");
    auto wardrobe = unity.field(p, "CurrentWardrobe");
    if ((state == 3 || state == 4) && unity.alive(wardrobe)) {
        unity.call(wardrobe, "CancelWardrobe");
        unity.call(wardrobe, "StopWardrobeEffects");
    }
    auto m = unity.method(unity.object_get_class(p), "Respawn", "UnityEngine.Vector3,UnityEngine.Quaternion");
    if (m) {
        unity.invoke(m, p, {&position, &rotation});
        // Stock Respawn preserves height. A co-op spawn can come from a different floor.
        unity.call(d->playerTransform.get(), "set_position", "UnityEngine.Vector3", {&position});
        return;
    }
    auto overload = unity.method(unity.object_get_class(p), "Respawn", "UnityEngine.Transform");
    if (!overload)
        return;
    Obj marker = unity.create("CASE cooperative checkpoint");
    if (!marker)
        return;
    auto t = unity.transform(marker);
    move(t, position, rotation);
    unity.invoke(overload, p, {t});
    unity.call(d->playerTransform.get(), "set_position", "UnityEngine.Vector3", {&position});
    unity.destroy(marker);
}
void CoopStation::target(const std::map<std::string, Vec3> &activePlayers, const std::string &local,
                         const std::map<std::string, Vec3> &hiding) {
    if (!valid() || !d->host)
        return;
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
        if (chosenSeen && item.reach.encounter(best, now()))
            d->kills.insert(chosen);
        else if (chosen != local && !owl && property(item.agent.get(), "get_isActiveAndEnabled"))
            unity.call(s, "MoveTo", "UnityEngine.Vector3", {&goal});
    }
}
std::vector<std::string> CoopStation::take_kills() {
    std::vector<std::string> out(d->kills.begin(), d->kills.end());
    d->kills.clear();
    return out;
}
} // namespace station
