#include "campaign_actions.hpp"
#include "campaign_rules.hpp"
#include <cmath>
#include <limits>
namespace station {
namespace {
using json = nlohmann::json;
enum class Use { phone, cards, safe, drawer, charger };
bool flag(Obj obj, const char *name) { return obj && unity.value<bool>(unity.field(obj, name)); }
bool property(Obj obj, const char *name) { return obj && unity.value<bool>(unity.call(obj, name)); }
int integer(Obj obj, const char *name, int fallback = -1) {
    return unity.value<int>(unity.field(obj, name), fallback);
}
int count(Obj obj) { return obj ? unity.value<int>(unity.call(obj, "get_Count")) : 0; }
Obj at(Obj list, int i) { return unity.call(list, "get_Item", "System.Int32", {&i}); }
bool write(Obj obj, const char *key, bool value) {
    auto f = obj ? unity.class_get_field_from_name(unity.object_get_class(obj), key) : nullptr;
    if (!f)
        return false;
    unity.field_set_value(obj, f, &value);
    return true;
}
bool setRef(Obj obj, const char *key, Obj value) {
    auto f = obj ? unity.class_get_field_from_name(unity.object_get_class(obj), key) : nullptr;
    if (!f)
        return false;
    unity.field_set_value_object(obj, f, value);
    return true;
}
bool invoke(Obj obj, const char *method, const char *sig = "", void **args = nullptr) {
    auto fn = obj ? unity.method(unity.object_get_class(obj), method, sig) : nullptr;
    if (!fn)
        return false;
    Obj error = nullptr;
    unity.runtime_invoke(fn, obj, args, &error);
    return !error;
}
bool isActive(Obj comp) { return unity.alive(comp) && property(unity.go(comp), "get_activeInHierarchy"); }
bool phoneStory(const std::string &name) { return name == "PhoneInDirector" || name == "PhoneInCorridor"; }
std::string type(Obj obj) { return obj ? unity.class_get_name(unity.object_get_class(obj)) : ""; }
std::string spriteName(Obj obj) { return unity.alive(obj) ? unity.text(unity.call(obj, "get_name")) : ""; }
struct Fixture {
    Use kind;
    Ref script, interact;
    std::string key, owner;
    bool blocked{}, wasEnabled{}, canonical{}, canonicalKnown{}, pending{}, lastLocal{}, pendingValue{};
    bool reconciling{};
    double retry{}, expiry{}, chargeStart{};
    float initialEnergy{}, originalReach{};
    bool full{};
};
void block(Fixture &f, bool yes) {
    auto obj = f.interact.get();
    if (!unity.alive(obj) || f.blocked == yes)
        return;
    // InteractionManager caches the component by collider and calls CanInteract
    // directly even if Behaviour.enabled is false. Its authored positive reach
    // is also checked for every ray hit. Preserve the physical colliders.
    auto reach = unity.class_get_field_from_name(unity.object_get_class(obj), "InteractDistance");
    if (yes) {
        f.wasEnabled = property(obj, "get_enabled");
        f.originalReach = unity.value<float>(unity.field(obj, "InteractDistance"));
    }
    if (reach) {
        float distance = yes ? std::numeric_limits<float>::min() : f.originalReach;
        unity.field_set_value(obj, reach, &distance);
    }
    if (f.wasEnabled) {
        bool enabled = !yes;
        unity.call(obj, "set_enabled", "System.Boolean", {&enabled});
    }
    f.blocked = yes;
}
bool state(const Fixture &f) {
    auto obj = f.script.get();
    switch (f.kind) {
    case Use::safe:
        return flag(obj, "_isOpen");
    case Use::charger:
        return flag(obj, "_hasTablet");
    case Use::drawer:
        return property(obj, "get_IsOn");
    default:
        return false;
    }
}
bool busy(const Fixture &f) {
    return f.kind == Use::safe      ? flag(f.script.get(), "_process")
           : f.kind == Use::charger ? flag(f.script.get(), "_switching")
                                    : false;
}
void projectCharger(const Fixture &f, bool occupied, bool full = false) {
    auto script = f.script.get(), tablet = unity.field(script, "TabletObject");
    if (unity.alive(tablet) && property(tablet, "get_activeSelf") != occupied)
        unity.active(tablet, occupied);
    const auto field = occupied ? (full ? "ChargedEmessiveColor" : "ChargingEmessiveColor")
                                : (flag(script, "IsOn") ? "OnEmessiveColor" : "OffEmessiveColor");
    auto renderer = unity.field(script, "RendererObject"), color = unity.field(script, field);
    if (color && unity.alive(renderer)) {
        auto material = unity.call(renderer, "get_material");
        if (unity.alive(material))
            unity.call(material, "SetColor", "System.String,UnityEngine.Color",
                       {unity.string_new("_EmissionColor"), unity.object_unbox(color)});
    }
}
} // namespace
struct CampaignActions::Data {
    bool host{}, boardLocked{}, boardApplied{}, lastPushed{}, phoneStarted{}, terminalSent{};
    std::string listener, mine, nonce;
    int mineStage{-1}, serial{}, nativeResult{};
    double nextSend{}, openedAt{}, lastKeep{}, lastClaim{}, lastConfirmed{};
    Ref player, story, board, energy, reservedPoint, reservedInput, reservedCallback;
    const char *reservedEvent="OnInteract";
    float battery() const {
        return std::clamp(unity.value<float>(unity.call(energy.get(), "get_Energy")), 0.f, 1.f);
    }
    std::map<std::string, Fixture> fixtures;
    std::map<Obj, std::string> byComponent;
    CampaignLease lease;
    CardRound proof;
    std::vector<std::vector<int>> turns;
    size_t acknowledged{};
    Obj point() const { return unity.field(story.get(), "CurrentStoryPoint"); }
    bool designated(const Fixture &f) const {
        auto p = point();
        auto kind = type(p);
        if (f.kind == Use::phone)
            return phoneStory(kind) &&
                   unity.field(p, kind == "PhoneInCorridor" ? "Telephone" : "Phone") == f.script.get();
        if (f.kind == Use::cards)
            return kind == "PlayInQuest" && unity.field(p, "Quest") == f.script.get();
        return true;
    }
    void releaseStoryCallback(bool restore) {
        if (restore && unity.alive(reservedPoint.get()) && point() == reservedPoint.get() &&
            unity.alive(reservedInput.get()) && reservedCallback.get()) {
            auto current = unity.field(reservedInput.get(), reservedEvent);
            auto combined = unity.stat(unity.system("Delegate"), "Combine", "System.Delegate,System.Delegate",
                                       {current, reservedCallback.get()});
            if (combined)
                setRef(reservedInput.get(), reservedEvent, combined);
        }
        reservedPoint.reset();
        reservedInput.reset();
        reservedCallback.reset();
    }
    void reserveStoryCallback() {
        if (host) return; // Restoring a host checkpoint must retain its original objective subscriber.
        auto p = point();
        if (p == reservedPoint.get() && reservedCallback.get())
            return;
        if (reservedCallback.get())
            releaseStoryCallback(false);
        const auto name = type(p);
        const char *sourceField=nullptr;
        if (phoneStory(name)) {
            sourceField=name=="PhoneInCorridor" ? "_phoneInteractable" : "_interactPhone";
            reservedEvent="OnInteract";
        } else if (name=="EnableElectrobox" || name=="EnableElectrobox2") {
            sourceField=name=="EnableElectrobox" ? "LinkToElectrobox" : "LinkToElectrobox2";
            reservedEvent="OnStateChange";
        } else return;
        auto source = unity.field(p, sourceField);
        if (!unity.alive(source))
            return; // Wait for original Start to register this precise listener.
        auto combined = unity.field(source, reservedEvent);
        if (!combined)
            return;
        auto callbacks = unity.call(combined, "GetInvocationList");
        if (!callbacks)
            return;
        auto subscribers = unity.elements<Obj>(callbacks);
        for (size_t i = 0; i < unity.array_length(callbacks); ++i) {
            auto handler = subscribers[i];
            if (unity.call(handler, "get_Target") != p)
                continue;
            // The original breaker calls LineStory.Next synchronously. Only the host
            // advances that objective. Phones resume their own dialogue after a lease.
            // Other subscribers, the physical action and its crosshair remain active.
            auto remove = unity.method(unity.system("Delegate"), "Remove", "System.Delegate,System.Delegate");
            if (!remove)
                return;
            void *args[] = {combined, handler};
            Obj error = nullptr;
            auto others = unity.runtime_invoke(remove, nullptr, args, &error);
            if (!error && setRef(source, reservedEvent, others)) {
                reservedPoint.reset(p);
                reservedInput.reset(source);
                reservedCallback.reset(handler);
            }
            return;
        }
    }
    void endMine() {
        if (boardLocked && isActive(board.get()))
            write(board.get(), "BlockControl", false);
        mine.clear();
        nonce.clear();
        mineStage = -1;
        lastConfirmed = 0;
        nativeResult = 0;
        boardLocked = boardApplied = lastPushed = phoneStarted = terminalSent = false;
        turns.clear();
        acknowledged = 0;
    }
    void startMine(const std::string &key, int stage, double now) {
        if (mine == key && mineStage == stage)
            return;
        endMine();
        mine = key;
        mineStage = stage;
        openedAt = now;
        nextSend = 0;
        nonce = listener + "-" + std::to_string(++serial);
    }
    void release() {
        auto f = fixtures.find(lease.object);
        if (f != fixtures.end()) {
            auto &fixture = f->second;
            block(fixture, false);
            if (fixture.kind == Use::phone && designated(fixture)) {
                bool ring = true;
                void *args[] = {&ring};
                invoke(fixture.script.get(), "set_IsOn", "System.Boolean", args);
            }
        }
        lease = {};
        proof = {};
        lastClaim = 0;
        serverNonce.clear();
    }
    std::string serverNonce;
    std::vector<std::string> layout() const {
        std::vector<std::string> faces;
        auto list = unity.field(board.get(), "CardList");
        int n = count(list);
        if (n < 2 || n > 64)
            return faces;
        for (int i = 0; i < n; ++i)
            faces.push_back(spriteName(unity.field(at(list, i), "FrontSideTexture")));
        return faces;
    }
    bool applyBoard(const json &data) {
        auto boardObj = board.get();
        if (!isActive(boardObj) || !data.is_array())
            return false;
        auto cards = unity.field(boardObj, "CardList"), types = unity.field(boardObj, "CardTypesList");
        int n = count(cards), k = count(types);
        if (n < 2 || n > 64 || int(data.size()) != n || k < 1 || k > 64)
            return false;
        std::map<std::string, Obj> symbols;
        for (int i = 0; i < k; ++i) {
            auto sprite = unity.field(at(types, i), "FrontSideTexture");
            symbols.emplace(spriteName(sprite), sprite);
        }
        std::vector<Obj> mapped;
        for (const auto &value : data) {
            if (!value.is_string())
                return false;
            auto it = symbols.find(value.get<std::string>());
            if (it == symbols.end() || !unity.alive(it->second))
                return false;
            mapped.push_back(it->second);
        }
        for (int i = 0; i < n; ++i)
            if (!setRef(at(cards, i), "FrontSideTexture", mapped[i]))
                return false;
        if (boardLocked)
            write(boardObj, "BlockControl", false);
        boardLocked = false;
        return true;
    }
    void sampleCards() {
        auto b = board.get();
        if (!isActive(b) || !boardApplied)
            return;
        auto pushed = unity.field(b, "PushedCardsList"), cards = unity.field(b, "CardList");
        int k = count(pushed), limit = integer(b, "PushedCardsMax");
        if (k < 2 || k != limit || k > 64) {
            lastPushed = false;
            return;
        }
        if (lastPushed || turns.size() >= 128)
            return;
        std::vector<int> turn;
        int n = count(cards);
        for (int i = 0; i < k; ++i) {
            auto selected = at(pushed, i);
            bool found = false;
            for (int j = 0; j < n; ++j)
                if (selected == at(cards, j)) {
                    turn.push_back(j);
                    found = true;
                    break;
                }
            if (!found)
                return;
        }
        turns.push_back(std::move(turn));
        lastPushed = true;
    }
};
CampaignActions::CampaignActions() : d(new Data) {}
CampaignActions::~CampaignActions() {
    d->endMine();
    d->releaseStoryCallback(true);
    for (auto &[key, f] : d->fixtures) {
        (void)key;
        block(f, false);
    }
}
void CampaignActions::attach(bool host, Obj player, Obj story, const Path &path) {
    d->host = host;
    d->player.reset(player);
    d->story.reset(story);
    for (auto b : unity.all(unity.game("PlayerEnergy")))
        if (isActive(b)) {
            d->energy.reset(b);
            break;
        }
    for (auto b : unity.all(unity.game("CardQuestGame")))
        if (unity.alive(b)) {
            d->board.reset(b);
            break;
        }
    const std::pair<const char *, Use> types[] = {{"Telephone", Use::phone},
                                                  {"Interactible_AnswerQuest", Use::cards},
                                                  {"Interactible_Safe2", Use::safe},
                                                  {"Interactible_PlayAnimation", Use::drawer},
                                                  {"Interactible_Charger", Use::charger}};
    for (auto [cls, kind] : types)
        for (auto script : unity.all(unity.game(cls))) {
            if (!unity.alive(script) || type(script) != cls)
                continue;
            auto go = unity.go(script);
            auto input = (kind == Use::phone) ? unity.component(go, unity.game("Interactable")) : script;
            if (!input)
                continue;
            auto key = path(unity.transform(script)) + "#" + cls;
            Fixture f{};
            f.kind = kind;
            f.key = key;
            f.script.reset(script);
            f.interact.reset(input);
            f.lastLocal = state(f);
            d->fixtures.emplace(key, std::move(f));
            d->byComponent.emplace(input, key);
        }
}
void CampaignActions::set_listener(const std::string &id) { d->listener = id; }
void CampaignActions::retain_actors(const std::map<std::string, Vec3> &living,
                                    const std::map<std::string, Vec3> &hiding) {
    auto absent = [&](const std::string &id) {
        return !id.empty() && !living.count(id) && !hiding.count(id);
    };
    if (absent(d->lease.owner))
        d->release();
    for (auto &[key, f] : d->fixtures) {
        (void)key;
        if (f.kind == Use::charger && f.owner != d->listener && absent(f.owner)) {
            f.owner.clear();
            f.canonical = false;
            block(f, false);
            projectCharger(f, false);
        }
    }
}
void CampaignActions::press(Obj obj) {
    if (d->host)
        return;
    auto i = d->byComponent.find(obj);
    if (i == d->byComponent.end())
        return;
    auto &f = d->fixtures.at(i->second);
    if ((f.kind == Use::cards || (f.kind == Use::phone && obj == d->reservedInput.get())) && d->designated(f)) {
        auto stage = unity.value<int>(unity.call(d->story.get(), "GetIndex"));
        d->startMine(f.key, stage, d->lastKeep);
    }
}
void CampaignActions::frame(int stage, double now) {
    d->lastKeep = now;
    if (d->host)
        return;
    d->reserveStoryCallback();
    auto board = d->board.get();
    if (isActive(board) && d->mine.empty()) {
        auto it = d->byComponent.find(unity.field(board, "_quest"));
        if (it != d->byComponent.end() && d->designated(d->fixtures.at(it->second)))
            d->startMine(it->second, stage, now);
    }
    if (d->mine.empty())
        return;
    const auto &obj = d->fixtures.at(d->mine);
    if (obj.kind == Use::cards && isActive(board) && !d->boardApplied && !d->boardLocked &&
        !flag(board, "BlockControl") && integer(board, "PushedCards", 0) == 0) {
        d->boardLocked = write(board, "BlockControl", true);
    }
    if (obj.kind == Use::cards) {
        d->sampleCards();
        if (d->boardApplied && flag(obj.script.get(), "_complete"))
            d->nativeResult = flag(obj.script.get(), "_win") ? 1 : 2;
    }
}
CampaignActions::json CampaignActions::capture(int stage, double now) {
    json props = json::object();
    if (d->lease.expired(stage, now))
        d->release();
    for (auto &[key, f] : d->fixtures) {
        auto obj = f.script.get();
        if (!unity.alive(obj))
            continue;
        if (f.kind == Use::safe || f.kind == Use::drawer) {
            bool enabled = f.kind == Use::safe ? flag(obj, "IsOn") : property(obj, "get_IsCanInteract");
            props[key] = {{"open", state(f)}, {"enabled", enabled}};
        } else if (f.kind == Use::charger) {
            if (f.owner.empty() || f.owner == d->listener) {
                bool occupied = state(f);
                f.canonical = occupied;
                f.canonicalKnown = true;
                f.owner = occupied ? d->listener : "";
                f.full = occupied && d->battery() >= .99f;
            } else if (now > f.expiry) {
                f.owner.clear();
                f.canonical = false;
                block(f, false);
                projectCharger(f, false);
            }
            if (!f.owner.empty() && f.owner != d->listener && !f.full &&
                f.initialEnergy + float(std::floor(now - f.chargeStart)) * .01f >= .99f) {
                f.full = true;
                projectCharger(f, true, true);
            }
            props[key] = {{"owner", f.owner}, {"power", flag(obj, "IsOn")}, {"full", f.full}};
        }
    }
    json result = {{"fixtures", std::move(props)}};
    if (!d->lease.owner.empty()) {
        result["action"] = {{"owner", d->lease.owner},
                            {"key", d->lease.object},
                            {"stage", d->lease.story},
                            {"token", d->serverNonce},
                            {"acked", d->proof.rounds()}};
        if (!d->proof.faces.empty())
            result["action"]["faces"] = d->proof.faces;
    }
    return result;
}
void CampaignActions::apply(const json &stateObj, int stage, double now, bool restoreHost) {
    if ((d->host && !restoreHost) || !stateObj.is_object())
        return;
    auto props = stateObj.find("fixtures");
    if (props != stateObj.end() && props->is_object())
        for (auto it = props->begin(); it != props->end(); ++it) {
            auto found = d->fixtures.find(it.key());
            if (found == d->fixtures.end())
                continue;
            auto &f = found->second;
            auto s = f.script.get();
            if (!isActive(s))
                continue;
            if (f.kind == Use::safe || f.kind == Use::drawer) {
                if (!it->is_object() || !it->contains("open") || !it->at("open").is_boolean())
                    continue;
                bool wanted = it->at("open").get<bool>(), enabled = it->value("enabled", false);
                if (f.kind == Use::safe) {
                    if (flag(s, "IsOn") != enabled)
                        write(s, "IsOn", enabled);
                } else if (property(s, "get_IsCanInteract") != enabled) {
                    void *args[] = {&enabled};
                    invoke(s, "set_IsCanInteract", "System.Boolean", args);
                }
                f.canonical = wanted;
                f.canonicalKnown = true;
                if (f.pending && f.pendingValue == wanted)
                    f.pending = false;
                if (f.pending && now < f.expiry)
                    continue;
                f.pending = false;
                if (state(f) != wanted && !busy(f)) {
                    if (f.kind == Use::safe) {
                        auto playerGo = unity.go(d->player.get());
                        void *args[] = {playerGo};
                        // A remote observer can join after the authored cabinet has opened and
                        // subsequently lost power. Its animation is still canonical.
                        invoke(s, "TryInteract", "UnityEngine.GameObject", args);
                    } else {
                        void *args[] = {&wanted};
                        invoke(s, "set_IsOn", "System.Boolean", args);
                    }
                }
                f.lastLocal = state(f);
            } else if (f.kind == Use::charger && it->is_object() && it->contains("owner") &&
                       (*it)["owner"].is_string()) {
                auto owner = it->at("owner").get<std::string>();
                bool occupied = !owner.empty(), mine = occupied && owner == d->listener;
                bool power = it->value("power", false);
                if (flag(s, "IsOn") != power)
                    invoke(s, power ? "Enable" : "Disable");
                if (f.pending && (f.pendingValue ? mine : !occupied))
                    f.pending = false;
                if (f.pending && now < f.expiry && (owner.empty() || mine))
                    continue;
                const bool rejected = f.pending;
                f.pending = false;
                bool full = it->value("full", false);
                const bool ownerChanged = !f.canonicalKnown || f.owner != owner;
                if (ownerChanged || rejected)
                    f.reconciling = true;
                // An unchanged snapshot must not cancel an actor's own placing animation.
                // A new grant/revocation stays pending across snapshots until that animation
                // finishes; then reconcile the native _hasTablet and the source's held item.
                if (f.reconciling) {
                    const auto reconcile = reconcileCharge(state(f), busy(f), mine);
                    if (reconcile == ChargeReconcile::start)
                        invoke(s, "StartCharging");
                    if (reconcile == ChargeReconcile::stop)
                        invoke(s, "StopCharging");
                    if (reconcile == ChargeReconcile::stable) {
                        if (!mine)
                            projectCharger(f, occupied, full);
                        block(f, occupied && !mine);
                        f.reconciling = false;
                    }
                    f.lastLocal = state(f);
                } else if (f.full != full && !mine)
                    projectCharger(f, occupied, full);
                f.owner = owner;
                f.full = full;
                f.canonicalKnown = true;
                f.canonical = occupied;
            }
        }
    d->reserveStoryCallback();
    const auto action = stateObj.find("action");
    for (auto &[key, f] : d->fixtures) {
        if (f.kind != Use::phone && f.kind != Use::cards)
            continue;
        bool inUse = action != stateObj.end() && action->is_object() && action->value("key", "") == key;
        if (inUse && action->value("owner", "") != d->listener)
            block(f, true);
        else if (f.blocked)
            block(f, false);
    }
    if (d->mine.empty())
        return;
    const auto &local = d->fixtures.at(d->mine);
    if (action != stateObj.end() && action->is_object() && action->value("key", "") == d->mine) {
        if (action->value("owner", "") != d->listener) {
            if (local.kind == Use::cards && isActive(d->board.get()))
                invoke(d->board.get(), "LeaveGame");
            d->endMine();
            return;
        }
        if (action->value("token", "") == d->nonce) {
            d->lastConfirmed = now;
            if (local.kind == Use::phone && !d->phoneStarted && d->reservedPoint.get() == d->point() &&
                local.interact.get() == d->reservedInput.get() && d->reservedCallback.get()) {
                d->phoneStarted = invoke(d->reservedCallback.get(), "Invoke");
            }
            d->acknowledged = action->value("acked", size_t(0));
            if (!d->boardApplied && local.kind == Use::cards && action->contains("faces"))
                d->boardApplied = d->applyBoard(action->at("faces"));
        }
    } else if (stage > d->mineStage || (d->terminalSent && d->lastConfirmed > 0) || now - d->openedAt > 125 ||
               (d->lastConfirmed == 0 && now - d->openedAt > 5.)) {
        if (local.kind == Use::cards && isActive(d->board.get()) && stage == d->mineStage)
            invoke(d->board.get(), "LeaveGame");
        d->endMine();
    }
}
CampaignActions::json CampaignActions::intents(int stage, double now) {
    json messages = json::array();
    for (auto &[key, f] : d->fixtures) {
        if (f.kind != Use::safe && f.kind != Use::drawer && f.kind != Use::charger)
            continue;
        if (!isActive(f.script.get()) || f.blocked || f.reconciling)
            continue;
        bool changed = state(f);
        if (changed != f.lastLocal) {
            f.lastLocal = changed;
            if (f.canonicalKnown &&
                (changed != f.canonical || (f.kind == Use::charger && !f.owner.empty()))) {
                f.pending = true;
                f.pendingValue = changed;
                f.expiry = now + 5.;
                f.retry = 0;
            }
        }
        if (f.pending && now >= f.retry && now < f.expiry) {
            json message = {{"action", "fixture"}, {"key", key}, {"want", f.pendingValue}};
            if (f.kind == Use::charger && f.pendingValue)
                message["charge"] = d->battery();
            messages.push_back(std::move(message));
            f.retry = now + .3;
        } else if (f.kind == Use::charger && f.owner == d->listener && changed && now >= f.retry) {
            messages.push_back({{"action", "fixture"}, {"key", key}, {"want", true}});
            f.retry = now + 3.;
        }
    }
    if (d->mine.empty() || now < d->nextSend)
        return messages;
    auto &f = d->fixtures.at(d->mine);
    std::string kind = "begin";
    json msg = {{"action", "campaign"}, {"key", f.key}, {"token", d->nonce}, {"stage", d->mineStage}};
    if (f.kind == Use::phone && d->phoneStarted && stage > d->mineStage && d->lastConfirmed > 0)
        kind = "heard";
    else if (f.kind == Use::cards) {
        if (d->boardApplied && d->acknowledged < d->turns.size()) {
            kind = "turn";
            msg["seq"] = d->acknowledged + 1;
            msg["cards"] = d->turns[d->acknowledged];
        } else if (d->boardApplied && d->nativeResult) {
            kind = "result";
            msg["outcome"] = d->nativeResult;
            d->terminalSent = true;
        } else if (!isActive(d->board.get()) && stage == d->mineStage && now - d->openedAt > 2) {
            kind = "leave";
        }
    }
    msg["part"] = kind;
    messages.push_back(std::move(msg));
    d->nextSend = now + ((kind == "begin" && d->lastConfirmed > 0) ? .75 : .20);
    if (kind == "leave")
        d->endMine();
    return messages;
}
bool CampaignActions::accept(const json &msg, const std::string &actor, Vec3 location, int stage, double now,
                             const Reach &reach, const Advance &advance) {
    auto action = msg.value("action", "");
    if (action != "fixture" && action != "campaign")
        return false;
    if (!d->host || actor.empty())
        return true;
    auto it = d->fixtures.find(msg.value("key", ""));
    if (it == d->fixtures.end())
        return true;
    auto &f = it->second;
    auto s = f.script.get();
    auto interact = f.interact.get();
    if (!isActive(s) || !unity.alive(interact))
        return true;
    float distance =
        f.blocked ? f.originalReach : unity.value<float>(unity.field(interact, "InteractDistance"), 3.f);
    distance = distance > 0 ? std::min(distance, 12.f) : 3.f;
    bool close = reach(unity.transform(s), location, distance);
    if (action == "fixture") {
        if (!msg.contains("want") || !msg["want"].is_boolean())
            return true;
        bool wanted = msg["want"].get<bool>();
        if (f.kind == Use::charger && f.owner == actor && wanted) {
            f.expiry = now + 30;
            return true;
        }
        if (!close)
            return true;
        if (f.kind == Use::charger) {
            if (!flag(s, "IsOn") || busy(f) || (!f.owner.empty() && f.owner != actor) ||
                (f.owner.empty() && state(f)))
                return true;
            f.owner = wanted ? actor : "";
            f.canonical = wanted;
            f.canonicalKnown = true;
            f.expiry = now + 30;
            auto charge = msg.find("charge");
            f.initialEnergy =
                charge != msg.end() && charge->is_number() ? std::clamp(charge->get<float>(), 0.f, 1.f) : 0.f;
            f.chargeStart = now;
            f.full = wanted && f.initialEnergy >= .99f;
            block(f, wanted);
            projectCharger(f, wanted, f.full);
        } else if ((f.kind == Use::safe || f.kind == Use::drawer) && !busy(f) && state(f) != wanted &&
                   property(interact, "CanInteract")) {
            auto player = unity.go(d->player.get());
            void *args[] = {player};
            invoke(interact, "TryInteract", "UnityEngine.GameObject", args);
        }
        return true;
    }
    if (f.kind != Use::phone && f.kind != Use::cards)
        return true;
    const auto part = msg.value("part", ""), token = msg.value("token", "");
    if (token.empty() || token.size() > 128 || msg.value("stage", -1) != stage || !d->designated(f))
        return true;
    if (d->lease.expired(stage, now))
        d->release();
    if (part == "begin") {
        if (d->lease.matches(actor, f.key, stage) && token == d->serverNonce) {
            d->lease.touched = now;
            return true;
        }
        if (!d->lease.owner.empty() || !close || !property(interact, "get_isActiveAndEnabled") ||
            !property(interact, "CanInteract"))
            return true;
        if (f.kind == Use::cards) {
            auto b = d->board.get();
            if (!unity.alive(b) || isActive(b) || !invoke(b, "RandomizateGame") ||
                !d->proof.start(d->layout(), integer(b, "PushedCardsMax"), integer(b, "ActionMax")))
                return true;
        } else {
            if (!property(s, "get_IsOn"))
                return true; // Only the actual ringing story phone.
        }
        d->lease.acquire(actor, f.key, stage, now);
        d->serverNonce = token;
        d->lastClaim = now;
        block(f, true);
        if (f.kind == Use::phone) {
            bool off = false;
            void *args[] = {&off};
            invoke(s, "set_IsOn", "System.Boolean", args);
        } else {
            // Starts the original mission's AI pacing and narrative. The guest alone
            // owns the CardQuestGame screen and controller lock.
            auto evt = unity.field(s, "OnQuestPlay");
            if (evt)
                invoke(evt, "Invoke");
        }
        return true;
    }
    if (!d->lease.matches(actor, f.key, stage) || token != d->serverNonce)
        return true;
    d->lease.touched = now;
    if (part == "leave") {
        d->release();
        return true;
    }
    if (f.kind == Use::phone && part == "heard" && now - d->lastClaim >= 1.) {
        // The remote operator has reached the next point through the original telephone
        // sequence. Apply its authored terminal world state, without borrowing the host camera.
        if (advance(d->point()))
            d->release();
    } else if (f.kind == Use::cards && part == "turn" && msg.contains("cards") && msg["cards"].is_array() &&
               msg["cards"].size() <= 64) {
        std::vector<int> cards;
        for (const auto &id : msg["cards"]) {
            if (!id.is_number_integer())
                return true;
            cards.push_back(id.get<int>());
        }
        d->proof.round(msg.value("seq", 0), cards);
    } else if (f.kind == Use::cards && part == "result") {
        const auto result = msg.value("outcome", 0);
        if ((result == 1 && d->proof.won()) || (result == 2 && d->proof.failed()))
            if (invoke(s, result == 1 ? "WinQuest" : "LoseQuest"))
                d->release();
    }
    return true;
}
bool CampaignActions::waiting_for_host(int current, int expected, double now) const {
    return !d->mine.empty() && current == expected + 1 && expected == d->mineStage && d->lastConfirmed > 0 &&
           now - d->lastConfirmed < 4 && now - d->openedAt < 125;
}
} // namespace station
