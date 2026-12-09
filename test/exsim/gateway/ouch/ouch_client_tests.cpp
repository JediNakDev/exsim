// OuchClient: wire bytes it sends, login and recovery with a requested
// sequence number, heartbeats, server-silence detection and typed callbacks.

#include "ouch_test_harness.hpp"

using namespace exsim;
using namespace exsim::gateway::ouch;
using namespace exsim::gateway::ouch::testing;

namespace {

constexpr Price kHundredDollars = 1'000'000;

using RecordingClient = OuchClient<MemoryByteSink, RecordingHandler>;

std::span<const char> bytes_of(const std::string& text) { return {text.data(), text.size()}; }

}  // namespace

TEST_CASE(gateway_ouch_client, end_of_session_and_logout) {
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

TEST_CASE(gateway_ouch_client, sends_golden_bytes_for_every_request) {
    RecordingHandler handler;
    RecordingClient client(MemoryByteSink(4096), handler);
    CHECK(!client.enter_order(enter_order("T1", 'B', 100, "AAPL", kHundredDollars), 0));  // not logged in
    CHECK(client.transport().size() == 0);

    REQUIRE(client.login({"alice", "alicepw", "EXSIM"}, 7, 0));
    CHECK(client.transport().view() ==
          Golden().alpha("alice", 6).alpha("alicepw", 10).alpha("EXSIM", 10).numeric(7, 20).soup('L'));
    CHECK(client.state() == OuchClientState::AwaitingLoginResponse);
    CHECK(!client.login({"alice", "alicepw", ""}, 7, 0));  // one login at a time
    client.transport().clear();

    client.on_data(bytes_of(Golden().alpha("EXSIM", 10).numeric(7, 20).soup('A')), 0);
    REQUIRE(client.state() == OuchClientState::LoggedIn);
    CHECK_EQ(client.next_expected_sequence(), 7u);

    REQUIRE(client.enter_order(enter_order("T1", 'B', 100, "AAPL", kHundredDollars, 99998, 'P'), 0));
    CHECK(client.transport().view() == Golden()
                                           .byte('O')
                                           .alpha("T1", 14)
                                           .byte('B')
                                           .u32(100)
                                           .alpha("AAPL", 8)
                                           .u32(kHundredDollars)
                                           .u32(99998)
                                           .alpha("FRM1", 4)
                                           .byte('P')
                                           .byte('A')
                                           .byte('N')
                                           .u32(0)
                                           .byte('N')
                                           .byte(' ')
                                           .soup('U'));
    client.transport().clear();

    REQUIRE(client.replace_order(replace_order("T1", "T2", 150, kHundredDollars - 100), 0));
    CHECK(client.transport().view() == Golden()
                                           .byte('U')
                                           .alpha("T1", 14)
                                           .alpha("T2", 14)
                                           .u32(150)
                                           .u32(kHundredDollars - 100)
                                           .u32(99999)
                                           .byte('Y')
                                           .byte('N')
                                           .u32(0)
                                           .soup('U'));
    client.transport().clear();

    REQUIRE(client.cancel_order(cancel_order("T2", 25), 0));
    CHECK(client.transport().view() == Golden().byte('X').alpha("T2", 14).u32(25).soup('U'));
    client.transport().clear();

    ouch42::ModifyOrder modify;
    modify.token = token14("T2");
    modify.side = 'S';
    modify.shares = 10;
    REQUIRE(client.modify_order(modify, 0));
    CHECK(client.transport().view() == Golden().byte('M').alpha("T2", 14).byte('S').u32(10).soup('U'));
    client.transport().clear();

    REQUIRE(client.send_heartbeat(0));
    CHECK(client.transport().view() == control_frame<'R'>());
    client.transport().clear();

    REQUIRE(client.logout(0));
    CHECK(client.transport().view() == control_frame<'O'>());
    CHECK(client.state() == OuchClientState::LoggedOut);
    CHECK(!client.enter_order(enter_order("T3", 'B', 1, "AAPL", kHundredDollars), 0));
}
