// End of session and Logout between the gateway and the test OuchClient.

#include "test/exsim/gateway/ouch/ouch_test_harness.hpp"

using namespace exsim;
using namespace exsim::gateway::ouch;
using namespace exsim::gateway::ouch::testing;

TEST_CASE(end_of_session_and_logout) {
    TestExchange exchange;
    RecordingHandler handler;
    ClientLink<RecordingHandler> link(exchange, handler);
    REQUIRE(link.login("alice", "alicepw", 1));
    link.connection().end_session(exchange);
    link.pump();
    CHECK(link.client().state() == OuchClientState::SessionEnded);
    CHECK_EQ(handler.end_of_sessions, 1);

    link.drop_transport();
    REQUIRE(link.login("alice", "alicepw", link.client().next_expected_sequence()));
    REQUIRE(link.client().logout(exchange.now()));
    link.pump();
    CHECK(link.connection().close_reason() == OuchCloseReason::ClientLogout);
    CHECK(link.client().state() == OuchClientState::LoggedOut);
}
