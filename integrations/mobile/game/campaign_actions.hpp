#pragma once
#include "scene_api.hpp"
#include "vendor/json.hpp"
#include <functional>
#include <memory>
namespace station {
class CampaignActions {
  public:
    using json = nlohmann::json;
    using Path = std::function<std::string(Obj)>;
    using Reach = std::function<bool(Obj, Vec3, float)>;
    using Advance = std::function<bool(Obj)>;
    CampaignActions();
    ~CampaignActions();
    void attach(bool host, Obj player, Obj story, const Path &path);
    void set_listener(const std::string &id);
    void press(Obj interaction);
    void retain_actors(const std::map<std::string, Vec3> &living, const std::map<std::string, Vec3> &hiding);
    void frame(int stage, double now);
    json capture(int stage, double now);
    void apply(const json &, int stage, double now, bool restoreHost = false);
    json intents(int stage, double now);
    bool accept(const json &, const std::string &actor, Vec3 pos, int stage, double now, const Reach &,
                const Advance &);
    bool waiting_for_host(int current, int expected, double now) const;

  private:
    struct Data;
    std::unique_ptr<Data> d;
};
} // namespace station
