#pragma once
#include "scene_api.hpp"
#include "vendor/json.hpp"
#include <memory>

namespace station {
class CoopStation {
  public:
    using json = nlohmann::json;
    CoopStation();
    ~CoopStation();
    bool attach(bool host);
    bool valid();
    void clear();
    json capture();
    void apply(const json &state);
    json local_intents();
    void accept(const json &intents, Vec3 authenticated_position);
    Vec3 spawn();
    Quat spawn_rotation();
    bool local_dead();
    void respawn(Vec3 position, Quat rotation);
    void target(const std::map<std::string, Vec3> &active, const std::string &local_id,
                const std::map<std::string, Vec3> &hiding = {});
    std::vector<std::string> take_kills();

  private:
    std::pair<Vec3, Quat> checkpoint();
    struct Data;
    std::unique_ptr<Data> d;
};
} // namespace station
