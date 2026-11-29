#pragma once
#include "frame_budget.hpp"
#include "scene_api.hpp"
#include "vendor/json.hpp"

namespace station {
// The only game caller of Application.set_targetFrameRate on builds 13 and 104 is
// LunarConsoleActions.Update, which only reads DebugVariables.fpsLimit and forwards it.
// Suspend that writer in the co-op scene. Its CVar and any persisted console setting stay intact.
class StationFrameRate {
    FrameBudget budget;
    Ref setting;
    std::vector<Ref> writers;
    using FrameReader = int (*)();
    FrameReader readNative{};
    int registeredWriters{}, activeWriters{};
    std::optional<int> originalCap, nativeCap, configuredCap;
    const char* source{"unknown"};
    const char* decision{"idle"};
    static void write(int target) {
        unity.stat(unity.core("Application"), "set_targetFrameRate", "System.Int32", {&target});
    }
    int observed() const {
        return readNative ? readNative() : budget.requested();
    }
    int configured() const {
        return unity.value<int>(unity.call(setting.get(), "get_IntValue"), -1);
    }
    void returnToGame(std::optional<int> target) {
        bool enable = true;
        for (auto &writer : writers)
            if (unity.alive(writer.get()))
                unity.call(writer.get(), "set_enabled", "System.Boolean", {&enable});
        // Respect changes made to the game's own setting while our cap was active.
        if (target)
            write(setting.id ? configured() : *target);
        writers.clear();
        setting.reset();
    }
public:
    int displayHz{};
    int requested() const { return budget.requested(); }
    nlohmann::json diagnostics()const {
        auto nullable=[](std::optional<int> v){return v?nlohmann::json(*v):nlohmann::json(nullptr);};
        return {{"decision",decision},{"source",source},{"original",nullable(originalCap)},
                {"nativeAtEntry",nullable(nativeCap)},{"configuredAtEntry",nullable(configuredCap)},
                {"writers",registeredWriters},{"activeWriters",activeWriters},{"requested",budget.requested()}};
    }
    void enter(FrameReader reader) {
        release();
        readNative = reader;
        originalCap.reset();configuredCap.reset();nativeCap.reset();source="unknown";
        registeredWriters=activeWriters=0;
        if(readNative)nativeCap=readNative();
        auto resolution = unity.stat(unity.core("Screen"), "get_currentResolution");
        displayHz = unity.value<int>(unity.field(resolution, "m_RefreshRate"));
        if(displayHz<60||displayHz>240){decision="unsupported display refresh";return;}
        if(!unity.method(unity.core("Application"),"set_targetFrameRate","System.Int32")){
            decision="Unity setter unavailable";return;
        }
        auto actions = unity.cls("Assembly-CSharp.dll", "LunarConsolePluginInternal", "LunarConsoleActions");
        auto found=unity.all(actions);
        registeredWriters=static_cast<int>(found.size());
        for(auto item:found)if(unity.value<bool>(unity.call(item,"get_isActiveAndEnabled")))writers.emplace_back(item);
        activeWriters=static_cast<int>(writers.size());

        if (!writers.empty()) {
            auto vars = unity.game("DebugVariables");
            auto field = vars ? unity.class_get_field_from_name(vars, "fpsLimit") : nullptr;
            // The station writer initializes the console class before its first Update.
            setting.reset(field ? unity.field_get_value_object(field, nullptr) : nullptr);
            if (!setting.id || !unity.method(unity.object_get_class(setting.get()), "get_IntValue", "")) {
                decision="game writer present but no readable setting";writers.clear();setting.reset();return;
            }
            auto raw=unity.call(setting.get(),"get_IntValue");
            if(!raw){decision="game setting read failed";writers.clear();setting.reset();return;}
            configuredCap=unity.value<int>(raw);
        }else if(!nativeCap){decision="no active writer or native target reader";return;}
        originalCap=configuredCap?configuredCap:nativeCap;
        source=configuredCap?"game fpsLimit":"Unity native";
        int original=*originalCap;
        if (nativeCap && *nativeCap != original) {
            decision="native and game targets differ";
            writers.clear(); setting.reset();
            return;
        }
        auto target = budget.begin(displayHz, original);
        if (!target) {
            decision="game selected an explicit target";
            writers.clear(); setting.reset();
            return;
        }
        bool disable = false;
        for (auto &writer : writers)
            unity.call(writer.get(), "set_enabled", "System.Boolean", {&disable});
        write(*target);decision="co-op pacing active";
    }
    std::optional<int> sample(double fps, double p95) {
        if (!budget.requested())
            return {};
        if (setting.id && configured() != -1) {
            auto selected = configured();
            release();decision="game changed its target";
            return selected;
        }
        auto restore = budget.sample(fps, p95, observed());
        if (!budget.requested()){
            returnToGame(restore);
            decision=budget.reason()==FrameBudget::Reason::slowFrames?"restored after slow frame windows":"target changed externally";
        }
        return restore;
    }
    void release() {
        if (budget.requested())
            returnToGame(budget.release(observed()));
    }
};
}
