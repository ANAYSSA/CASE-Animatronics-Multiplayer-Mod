#include "../campaign_rules.hpp"
#include <cassert>
using namespace station;
int main() {
    CardRound board;
    assert(board.start({"a", "b", "a", "b"}, 2, 5));
    assert(!board.round(2, {0, 2}));
    assert(!board.round(1, {0, 0}));
    assert(board.round(1, {0, 1}));
    assert(!board.won());
    assert(board.round(2, {0, 2}));
    assert(board.round(2, {0, 2}));
    assert(!board.won());
    assert(!board.round(3, {0, 3}));
    assert(board.round(3, {1, 3}));
    assert(board.won());
    assert(!board.start({"a", "a", "a", "b"}, 2, 5));
    assert(board.start({"a", "a"}, 2, 1));
    assert(board.round(1, {0, 1}));
    assert(!board.won() && board.failed());
    assert(board.start({"a", "b", "b", "a"}, 2, 5));
    assert(!board.won());
    assert(!board.round(0, {0, 3}));
    // Native ownership can change only after the original placing/removing animation ends.
    assert(reconcileCharge(true, true, false) == ChargeReconcile::wait);
    assert(reconcileCharge(true, false, false) == ChargeReconcile::stop);
    assert(reconcileCharge(false, false, false) == ChargeReconcile::stable);
    assert(reconcileCharge(false, true, true) == ChargeReconcile::wait);
    assert(reconcileCharge(false, false, true) == ChargeReconcile::start);
    CampaignLease lease;
    assert(lease.acquire("g", "phone", 5, 0));
    assert(!lease.acquire("h", "phone", 5, 1));
    assert(!lease.matches("g", "phone", 4));
    assert(lease.matches("g", "phone", 5));
    assert(!lease.expired(5, 9));
    assert(lease.expired(6, 9));
    assert(lease.expired(5, 31));
}
