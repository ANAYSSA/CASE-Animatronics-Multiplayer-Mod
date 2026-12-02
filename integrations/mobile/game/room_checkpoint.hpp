#pragma once
#include "vendor/json.hpp"
#include <cstdint>
#include <limits>

namespace station {
// Lives for one hosted investigation, including replacement Unity scenes.
struct RoomCheckpoint {
    using Json = nlohmann::json;
    Json saved, previousWorld;
    int marker{-1}, lastRestoreStory{-1};
    uint64_t run{};
    bool restoring{}, fallback{};
    double deadline{};

    bool available() const { return saved.is_object() && !restoring; }
    static Json persistentWorld(Json station) {
        station.erase("sounds");
        station.erase("soundSeq");
        // A fixture persists, the player's private use of it ends with the old scene.
        if (auto campaign = station.find("campaign"); campaign != station.end() && campaign->is_object()) {
            campaign->erase("action");
            auto fixtures = campaign->find("fixtures");
            if (fixtures != campaign->end() && fixtures->is_object())
                for (auto& fixture : *fixtures)
                    if (fixture.is_object() && fixture.contains("owner")) fixture["owner"] = "";
        }
        return station;
    }
    void remember(int reached, const Json& station) {
        if (restoring || reached <= marker || !station.is_object()) return;
        marker = reached;
        saved = persistentWorld(station);
    }
    bool beginRestore(Json previous, double now) {
        if (!available() || run == std::numeric_limits<uint64_t>::max()) return false;
        previousWorld = persistentWorld(std::move(previous));
        ++run;
        restoring = true;
        fallback = false;
        lastRestoreStory = -1;
        deadline = now + 15;
        return true;
    }
    const Json& target() const { return fallback ? previousWorld : saved; }
    bool expired(double now, int story) {
        if (lastRestoreStory != story) { lastRestoreStory = story; deadline = now + 15; }
        return now >= deadline;
    }
    bool useFallback(double now) {
        if (fallback || !previousWorld.is_object()) return false;
        fallback = true;
        lastRestoreStory = -1;
        deadline = now + 15;
        return true;
    }
    void finishRestore() { restoring = false; previousWorld = nullptr; }
    bool accepts(const Json& command) const {
        auto version = command.find("run");
        if (version == command.end()) return run == 0;
        return version->is_number_integer() && *version == run;
    }
};
}
