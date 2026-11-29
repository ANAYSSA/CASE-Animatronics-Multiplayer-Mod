#pragma once
#include <cmath>
#include <optional>

namespace station {
class FrameBudget {
public:
    enum class Reason { idle, unsupportedRefresh, explicitGameTarget, active, slowFrames, externalTarget };
private:
    Reason state{Reason::idle};
    int original{}, target{}, slowWindows{};
public:
    Reason reason() const { return state; }
    int requested() const { return target; }
    std::optional<int> begin(int refresh, int current) {
        if (target) return {};
        if (refresh < 60 || refresh > 240) { state=Reason::unsupportedRefresh; return {}; }
        if (current != -1) { state=Reason::explicitGameTarget; return {}; }
        state=Reason::active;
        // On mobile, Unity snaps the frame interval to a display refresh divisor.
        int divisor = refresh / 60;
        int next = (refresh + divisor - 1) / divisor;
        original = current;
        target = next;
        slowWindows = 0;
        return target;
    }
    std::optional<int> release(int current) {
        bool ours = target && current == target;
        int restore = original;
        *this = {};
        if (!ours) state=Reason::externalTarget;
        return ours ? std::optional<int>(restore) : std::nullopt;
    }
    std::optional<int> sample(double fps, double p95ms, int current) {
        if (!target)
            return {};
        if (current != target)
            return release(current);
        if (!std::isfinite(fps) || !std::isfinite(p95ms) || fps <= 0 || p95ms <= 0)
            return {};
        bool slow = fps < target * .80 || p95ms > 1.90 * 1000 / target;
        slowWindows = slow ? slowWindows + 1 : 0;
        if (slowWindows < 2) return {};
        auto restore=release(current);
        state=Reason::slowFrames;
        return restore;
    }
};
}
