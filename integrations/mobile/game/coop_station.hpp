#pragma once
#include "scene_api.hpp"
#include "cover_spawn.hpp"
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
    void apply(const json &state, double hostStamp = 0, bool restoreHost = false);
    int checkpoint_marker();
    bool sample_interaction();
    json diagnostics();
    bool using_keypad();
    bool awaiting_mission_result(int local,int expected)const;
    json local_intents();
    int story_index();
    int expected_story() const;
    bool can_skip_intro();
    bool skip_intro();
    bool apply_death_effect(const std::string &enemyKey);
    bool death_menu_ready();
    struct Footstep { int sequence{}, clip{}; };
    void set_listener_id(const std::string &id);
    Footstep local_step();
    void forget_actor_sound(const std::string &id);
    void reconnect_listener_sound();
    void actor_step(const std::string &id, int sequence, int clip, Vec3 position, bool muted, bool local);
    void actor_gear(const std::string &id, bool torch, bool tablet, Vec3 position, bool muted, bool local);
    void witness_death(const std::string &enemyKey, const std::string &victim, Vec3 position, bool hidden);
    void accept(const json &intents, Vec3 authenticated_position, const std::string &actor = {});
    Vec3 entrance() const;
    Vec3 spawn();
    Quat spawn_rotation();
    bool local_dead();
    CoverPose local_cover(float feetOffset);
    bool cover_in_reach(const CoverPose&,Vec3 actor);
    int cover_type(const std::string&) const;
    void leave_rejected_cover(const std::string&);
    void present_covers(const std::map<std::string,CoverPose>&);
    bool safe_spawn(Vec3&,Quat&);
    void guard_local_spawn(double until);
    bool respawn(Vec3 position, Quat rotation, bool joinFallback=true);
    void target(const std::map<std::string, Vec3> &active, const std::string &local_id,
                const std::map<std::string, Vec3> &hiding, const std::map<std::string,std::string>& coverKeys,
                const std::set<std::string>& protectedActors);
    std::map<std::string, std::string> take_kills();

  private:
    void bind_gear_audio();
    void play_sound(const struct StationSound &event);
    void publish_sound(struct StationSound event, bool playOnHost);
    bool fast_forward(Obj point,bool keepPosition=false);
    void end_death_effect();
    void release_death_camera();
    std::pair<Vec3, Quat> checkpoint();
    struct Data;
    std::unique_ptr<Data> d;
};
} // namespace station
