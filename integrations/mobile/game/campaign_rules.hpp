#pragma once
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace station {
enum class ChargeReconcile { stable, wait, start, stop };
inline ChargeReconcile reconcileCharge(bool installed, bool switching, bool mine) {
    if (switching)
        return ChargeReconcile::wait;
    if (installed == mine)
        return ChargeReconcile::stable;
    return mine ? ChargeReconcile::start : ChargeReconcile::stop;
}
struct CampaignLease {
    std::string owner, object;
    int story{-1};
    double touched{};
    bool matches(const std::string &actor, const std::string &key, int stage) const {
        return !actor.empty() && owner == actor && object == key && story == stage;
    }
    bool acquire(const std::string &actor, const std::string &key, int stage, double now) {
        if (actor.empty() || stage < 1 || key.empty())
            return false;
        if (!owner.empty() && !matches(actor, key, stage))
            return false;
        owner = actor;
        object = key;
        story = stage;
        touched = now;
        return true;
    }
    bool expired(int stage, double now) const {
        return !owner.empty() && (stage != story || now - touched > 30.);
    }
};
class CardRound {
    std::vector<bool> completed;
    bool lost{};
    std::vector<std::vector<int>> history;

  public:
    std::vector<std::string> faces;
    int pushLimit{}, attemptLimit{};
    bool start(const std::vector<std::string> &board, int pushed, int attempts) {
        *this = CardRound{};
        if (board.size() < 2 || board.size() > 64 || pushed < 2 || size_t(pushed) > board.size() ||
            attempts < 1 || attempts > 128)
            return false;
        std::map<std::string, int> counts;
        for (const auto &key : board) {
            if (key.empty() || key.size() > 128)
                return false;
            ++counts[key];
        }
        for (const auto &pair : counts)
            if (pair.second % 2)
                return false;
        faces = board;
        completed.assign(board.size(), false);
        pushLimit = pushed;
        attemptLimit = attempts;
        return true;
    }
    bool won() const {
        return !lost && !completed.empty() &&
               std::find(completed.begin(), completed.end(), false) == completed.end();
    }
    bool failed() const { return lost; }
    size_t rounds() const { return history.size(); }
    bool round(int seq, const std::vector<int> &pressed) {
        if (seq < 1)
            return false;
        if (size_t(seq) <= history.size())
            return history[seq - 1] == pressed;
        if (size_t(seq) != history.size() + 1 || won() || lost || pressed.size() != size_t(pushLimit))
            return false;
        std::set<int> seen;
        std::map<std::string, std::vector<int>> selected;
        for (int id : pressed) {
            if (id < 0 || size_t(id) >= faces.size() || completed[id] || !seen.insert(id).second)
                return false;
            selected[faces[id]].push_back(id);
        }
        history.push_back(pressed);
        // Original WaitingResetCart decrements actions and checks for a loss before CheckRules.
        if (seq >= attemptLimit) {
            lost = true;
            return true;
        }
        for (auto &[name, ids] : selected) {
            (void)name;
            for (size_t i = 1; i < ids.size(); i += 2)
                completed[ids[i - 1]] = completed[ids[i]] = true;
        }
        return true;
    }
};
} // namespace station
