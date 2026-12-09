// ExchangeCore as the gateway Context: authentication, at most one live
// binding per session, unbind with and without cancel-on-disconnect, and
// commands submitted from inside a dispatch (deferred, never re-entered).

#include "test/exsim/server/core/core_test_support.hpp"

#include <optional>
#include <string>
#include <vector>

using namespace exsim;
using namespace exsim::server;
using namespace exsim::server::core_test;

namespace {

constexpr InstrumentId kAapl = 1;

const char* const kPasswordlessUser = R"(
[user OPEN]
session_id = 9
owner = 9
)";

// Tries to bind session 2 from inside the first dispatch.
struct BindingSessions {
    bool attempted = false;
    bool bind_result = true;
    template <typename Core>
    void on_events(SessionId, const SessionEvents&, Core& core) {
        if (attempted) return;
        attempted = true;
        bind_result = core.bind(2, 99);
    }
};

}  // namespace

TEST_CASE(authenticate_checks_name_password_and_protocol) {
    RecordingHarness h(parse_test_config(kPasswordlessUser));
    const UserConfig* alice = h.core.authenticate("ALICE", "alice", Protocol::Ouch42);
    REQUIRE(alice != nullptr);
    CHECK_EQ(alice->session_id, 1);
    CHECK(h.core.authenticate("ALICE", "wrong", Protocol::Ouch42) == nullptr);
    CHECK(h.core.authenticate("ALICE", "alice", Protocol::Fix44) == nullptr);
    CHECK(h.core.authenticate("alice", "alice", Protocol::Ouch42) == nullptr);  // names are exact
    CHECK(h.core.authenticate("NOBODY", "x", Protocol::Ouch42) == nullptr);
    const UserConfig* carol = h.core.authenticate("CAROL", "carol", Protocol::Fix44);
    REQUIRE(carol != nullptr);
    CHECK_EQ(carol->session_id, 3);
    // An empty configured password accepts any password.
    const UserConfig* open = h.core.authenticate("OPEN", "anything", Protocol::Ouch42);
    REQUIRE(open != nullptr);
    CHECK_EQ(open->session_id, 9);
    CHECK(h.core.user(9) == open);
    CHECK(h.core.user(55) == nullptr);
}

TEST_CASE(one_live_binding_per_session) {
    RecordingHarness h(parse_test_config());
    CHECK(!h.core.is_bound(1));
    CHECK(h.core.bind(1, 77));
    CHECK(h.core.is_bound(1));
    REQUIRE(h.core.connection(1).has_value());
    CHECK_EQ(*h.core.connection(1), 77u);
    CHECK(!h.core.bind(1, 78));  // second login for the same session
    CHECK_EQ(*h.core.connection(1), 77u);
    CHECK(h.core.bind(2, 79));
    CHECK_EQ(h.core.bound_connection_count(), 2u);
    CHECK(!h.core.bind(55, 80));  // no such user
    CHECK(!h.core.bind(0, 81));
    CHECK_EQ(h.core.bound_connection_count(), 2u);

    h.core.unbind(1, 77);
    CHECK(!h.core.is_bound(1));
    CHECK(!h.core.connection(1).has_value());
    CHECK_EQ(h.core.bound_connection_count(), 1u);
    CHECK(h.core.bind(1, 78));
    CHECK_EQ(*h.core.connection(1), 78u);
}

TEST_CASE(unbind_keeps_orders_without_cancel_on_disconnect) {
    RecordingHarness h(parse_test_config());
    REQUIRE(h.core.bind(3, 7));
    REQUIRE_EQ(h.core.submit(limit_order(3, 1, kAapl, Side::BUY, 1'000'000, 10)), SubmitResult::Applied);
    const std::size_t before = h.recorder.batch_count();
    h.core.unbind(3, 7);
    CHECK(!h.core.is_bound(3));
    CHECK_EQ(h.recorder.batch_count(), before);
    CHECK_EQ(h.core.engine().live_order_count(), 1u);
}

// The deferred ring keeps one slot per user for the cancel-on-disconnect
// MassCancel, so a dispatch that fills every ordinary slot cannot push it out.
TEST_CASE(unbind_during_full_deferred_queue_keeps_cancel_on_disconnect) {
    ServerConfig config = parse_test_config();
    const std::size_t deferred_capacity = config.users.size() + kDeferredCommandSlack;
    RecordingHarness h(config);
    REQUIRE(h.core.bind(1, 7));
    REQUIRE(h.core.bind(2, 8));
    REQUIRE_EQ(h.core.submit(limit_order(1, 1, kAapl, Side::SELL, 1'500'000, 100)), SubmitResult::Applied);
    REQUIRE_EQ(h.core.submit(limit_order(1, 2, kAapl, Side::SELL, 2'000'000, 10)), SubmitResult::Applied);

    // The fill batch is dispatched to BOB (buy leg) first, then ALICE.
    CancelOrder cancel_unknown{};
    cancel_unknown.session = 2;
    cancel_unknown.orig_cl_ord_id = 999;
    h.sessions.storm_when_dispatching_to = 2;
    h.sessions.storm_commands = deferred_capacity;
    h.sessions.storm_command = Command{cancel_unknown};
    h.sessions.unbind_when_dispatching_to = 1;
    h.sessions.unbind_target = 1;
    REQUIRE_EQ(h.core.submit(limit_order(2, 1, kAapl, Side::BUY, 1'500'000, 40)), SubmitResult::Applied);

    CHECK(!h.core.is_bound(1));
    // ALICE has cancel_on_disconnect: none of her orders may survive the unbind.
    CHECK_EQ(h.core.engine().live_order_count(), 0u);
    CHECK_EQ(h.core.counters().deferred_queue_overflows, 0u);

    // One more ordinary command than the ordinary slots is still refused.
    h.sessions.storm_when_dispatching_to = 2;
    h.sessions.storm_commands = deferred_capacity + 1;
    h.sessions.storm_results.clear();
    REQUIRE_EQ(h.core.submit(limit_order(2, 2, kAapl, Side::BUY, 1'000'000, 1)), SubmitResult::Applied);
    CHECK_EQ(h.sessions.storm_results.back(), SubmitResult::DeferredQueueFull);
    CHECK_EQ(h.core.counters().deferred_queue_overflows, 1u);
}

// Logins come from inbound data, never from a dispatch callback, so at most
// one unbind MassCancel per user can be queued.
TEST_CASE(bind_is_refused_during_dispatch) {
    Recorder recorder;
    FakeClock clock;
    BindingSessions sessions;
    MinimalMarketData market_data{recorder};
    const ServerConfig config = parse_test_config();
    ExchangeCore<BindingSessions, MinimalMarketData, FakeClock> core(config, sessions, market_data, clock);
    REQUIRE_EQ(core.submit(limit_order(1, 1, kAapl, Side::BUY, 1'000'000, 10)), SubmitResult::Applied);
    CHECK(sessions.attempted);
    CHECK(!sessions.bind_result);
    CHECK(!core.is_bound(2));
    CHECK(core.bind(2, 99));  // outside dispatch it works
}

// unbind is connection-aware: a release from an older connection after a
// newer login bound the session neither unbinds the newer connection nor
// cancels its orders.
TEST_CASE(stale_unbind_keeps_the_newer_binding_and_its_orders) {
    RecordingHarness h(parse_test_config());
    REQUIRE(h.core.bind(1, 11));
    REQUIRE_EQ(h.core.submit(limit_order(1, 1, kAapl, Side::BUY, 1'000'000, 10)), SubmitResult::Applied);
    h.core.unbind(1, 11);  // connection 11 closed: cancel-on-disconnect
    REQUIRE_EQ(h.core.engine().live_order_count(), 0u);

    REQUIRE(h.core.bind(1, 12));  // the user logs in again
    REQUIRE_EQ(h.core.submit(limit_order(1, 2, kAapl, Side::BUY, 1'000'000, 10)), SubmitResult::Applied);
    const std::size_t batches_before = h.recorder.batch_count();

    h.core.unbind(1, 11);  // connection 11's disconnect handler runs late
    CHECK(h.core.is_bound(1));
    CHECK(h.core.connection(1) == std::optional<ConnectionId>(12));
    CHECK_EQ(h.core.bound_connection_count(), 1u);
    CHECK_EQ(h.core.engine().live_order_count(), 1u);
    CHECK_EQ(h.recorder.batch_count(), batches_before);  // no MassCancel

    h.core.unbind(1, 12);
    CHECK(!h.core.is_bound(1));
    CHECK_EQ(h.core.engine().live_order_count(), 0u);
}
