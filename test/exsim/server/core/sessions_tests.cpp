// ExchangeCore as the gateway Context: authentication, at most one live
// binding per session, unbind with and without cancel-on-disconnect, and
// commands submitted from inside a dispatch (deferred, never re-entered).

#include "test/exsim/server/core/core_test_support.hpp"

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

}  // namespace

TEST_CASE(server_core_sessions, authenticate_checks_name_password_and_protocol) {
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

TEST_CASE(server_core_sessions, one_live_binding_per_session) {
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

TEST_CASE(server_core_sessions, unbind_keeps_orders_without_cancel_on_disconnect) {
    RecordingHarness h(parse_test_config());
    REQUIRE(h.core.bind(3, 7));
    REQUIRE_EQ(h.core.submit(limit_order(3, 1, kAapl, Side::BUY, 1'000'000, 10)), SubmitResult::Applied);
    const std::size_t before = h.recorder.batch_count();
    h.core.unbind(3, 7);
    CHECK(!h.core.is_bound(3));
    CHECK_EQ(h.recorder.batch_count(), before);
    CHECK_EQ(h.core.engine().live_order_count(), 1u);
}
