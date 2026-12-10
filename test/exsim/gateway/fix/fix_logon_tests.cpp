// FIX Logon acceptance and refusal, the sequence checks on Logon, Logout, and
// how a connection releases its session.

#include "test/exsim/gateway/fix/fix_test_support.hpp"

#include <string>
#include <vector>

using namespace fix_test;
using exsim::gateway::fix::FixConnectionPhase;

TEST_CASE(accepted_logon_golden_response) {
    FixTestExchange exchange;
    FixTestConnection connection(exchange, "CLIENT1");
    connection.send("A", "98=0|108=30|554=secret1|");
    const std::string output(connection.sink().bytes());
    CHECK_EQ(with_pipes(output), with_pipes(exchange_message("A", 1, "98=0|108=30|")));
    // Literal frame with BodyLength and CheckSum computed by hand (python).
    CHECK_EQ(with_pipes(output),
             std::string("8=FIX.4.4|9=67|35=A|49=EXSIM|56=CLIENT1|34=1|52=20261103-09:30:00.000|98=0|108=30|10=100|"));
    CHECK(connection.connection().phase() == FixConnectionPhase::Active);
    CHECK(!connection.connection().wants_disconnect());
    CHECK(exchange.is_bound(1));
    CHECK_EQ(exchange.user(1).session_day_state().expected_inbound_seq(), 2u);
    CHECK_EQ(exchange.user(1).session_day_state().next_outbound_seq(), 2u);
    CHECK_EQ(connection.connection().heartbeat_interval_ns(), 30 * fix::kNanosecondsPerSecond);
}

namespace {

// Feeds one Logon that the connection must refuse: it closes without a reply.
void check_logon_refused(FixTestExchange& exchange, std::string_view sender, std::string_view body,
                         std::string_view target = "EXSIM") {
    FixTestConnection connection(exchange, std::string(sender));
    connection.feed(fix_frame("35=A|49=" + std::string(sender) + "|56=" + std::string(target) +
                              "|34=1|52=" + std::string(kStartTimestamp) + "|" + std::string(body)));
    CHECK(connection.connection().wants_disconnect());
    CHECK(connection.connection().user() == nullptr);
    CHECK_EQ(with_pipes(connection.sink().bytes()), std::string());
}

}  // namespace

// A refused Logon gets no Logout. The session has no MsgSeqNum to give it, and
// QuickFIX counts a Logout's MsgSeqNum, so a Logout with 34=1 made it reject the
// next Logon reply (also 34=1) as "MsgSeqNum too low".
TEST_CASE(refusals_close_without_reply) {
    FixTestExchange exchange;
    check_logon_refused(exchange, "CLIENT1", "98=0|108=30|554=wrong|");
    check_logon_refused(exchange, "CLIENT1", "98=0|108=30|");
    check_logon_refused(exchange, "NOBODY", "98=0|108=30|");
    check_logon_refused(exchange, "OUCH01", "98=0|108=30|");
    check_logon_refused(exchange, "CLIENT2", "98=0|108=30|", "OTHER");
    check_logon_refused(exchange, "CLIENT2", "98=1|108=30|");
    check_logon_refused(exchange, "CLIENT2", "98=0|108=301|");
    check_logon_refused(exchange, "CLIENT2", "98=0|");
    check_logon_refused(exchange, "CLIENT2", "98=0|108=x|");
    // Nothing was bound and no day state was touched.
    CHECK(!exchange.is_bound(1));
    CHECK(!exchange.is_bound(2));
    CHECK_EQ(exchange.user(1).session_day_state().next_outbound_seq(), 1u);
    CHECK_EQ(exchange.user(2).session_day_state().expected_inbound_seq(), 1u);
}

TEST_CASE(second_login_refused_while_first_is_bound) {
    FixTestExchange exchange;
    FixTestConnection first(exchange, "CLIENT2");
    first.logon(30, false, {});
    check_logon_refused(exchange, "CLIENT2", "98=0|108=30|");
    CHECK(exchange.is_bound(2));
    CHECK(!first.connection().wants_disconnect());
    // The refused attempt did not consume the first connection's sequence numbers.
    CHECK_EQ(exchange.user(2).session_day_state().expected_inbound_seq(), 2u);
    CHECK_EQ(exchange.user(2).session_day_state().next_outbound_seq(), 2u);
}

TEST_CASE(relogon_with_low_sequence_is_logged_out) {
    FixTestExchange exchange;
    FixTestConnection connection(exchange, "CLIENT2");
    connection.logon(30, false, {});
    connection.send("0", "");
    connection.reconnect();
    CHECK(!exchange.is_bound(2));
    connection.send_at("A", 2, "98=0|108=30|");
    const auto messages = connection.drain();
    REQUIRE_EQ(messages.size(), std::size_t{1});
    CHECK_EQ(messages[0].pipes(),
             with_pipes(exchange_message("5", 2, "58=MsgSeqNum too low, expecting 3 but received 2|", "CLIENT2")));
    CHECK(connection.connection().wants_disconnect());
}

TEST_CASE(logon_with_high_sequence_requests_resend) {
    FixTestExchange exchange;
    FixTestConnection connection(exchange, "CLIENT2");
    connection.send_at("A", 4, "98=0|108=30|");
    auto messages = connection.drain();
    REQUIRE_EQ(messages.size(), std::size_t{2});
    CHECK_EQ(messages[0].type(), std::string("A"));
    CHECK_EQ(messages[1].pipes(), with_pipes(exchange_message("2", 2, "7=1|16=0|", "CLIENT2")));
    CHECK(connection.connection().resend_request_outstanding());
    // The client fills 1..3 (its Logon at 4 was already processed).
    connection.send_at("4", 1, "123=Y|36=4|", true);
    CHECK_EQ(exchange.user(2).session_day_state().expected_inbound_seq(), 5u);
    CHECK(!connection.connection().resend_request_outstanding());
    connection.send_at("0", 5, "");
    CHECK_EQ(exchange.user(2).session_day_state().expected_inbound_seq(), 6u);
    CHECK(connection.drain().empty());
}

// The server can release a session before its connection is torn down, and a
// newer login can bind it meanwhile. The old connection's late disconnect then
// leaves the newer one bound, with its output and without cancel-on-disconnect.
TEST_CASE(stale_connection_disconnect_keeps_the_newer_login) {
    FixTestExchange exchange;
    FixTestConnection stale(exchange, "CLIENT2");
    stale.logon(30, false, {});
    const auto cancels_on_disconnect = [&] {
        std::size_t count = 0;
        for (const auto& command : exchange.submitted_commands) {
            count += command.type == exsim::CommandType::MassCancel && command.mass_cancel.session == 2 &&
                     command.mass_cancel.cancel_on_disconnect;
        }
        return count;
    };

    exchange.unbind(2, stale.connection().connection_id());  // `disconnect` from the admin socket
    REQUIRE(!exchange.is_bound(2));

    FixTestConnection live(exchange, "CLIENT2");
    live.next_sequence = stale.next_sequence;
    live.logon(30, false, {});
    REQUIRE(exchange.is_bound(2));
    live.send("D", new_order_fields("LIVE1", "1", 100, "150"));
    REQUIRE_EQ(message_types(live.drain()), (std::vector<std::string>{"8"}));
    const std::size_t cancels_before = cancels_on_disconnect();

    stale.disconnect();

    CHECK(exchange.is_bound(2));
    CHECK_EQ(cancels_on_disconnect(), cancels_before);
    live.send("D", new_order_fields("LIVE2", "1", 100, "150"));
    CHECK_EQ(message_types(live.drain()), (std::vector<std::string>{"8"}));
    CHECK(exchange.user(2).session_day_state().has_sink());
}

// Restarting a bound connection releases its session, so the user can log on again.
TEST_CASE(restarting_a_bound_connection_releases_its_session) {
    FixTestExchange exchange;
    FixTestConnection client(exchange, "CLIENT2");
    client.logon(30, false, {});
    TestByteSink other_sink;
    client.connection().start(other_sink, 77, exchange);
    CHECK(!exchange.is_bound(2));
}

// A Logout that arrives while ours is outstanding is not answered again.
TEST_CASE(logout_reply_is_not_doubled) {
    FixTestExchange exchange;
    FixTestConnection client(exchange, "CLIENT2");
    client.logon(30, false, {});
    REQUIRE(client.connection().begin_logout("bye", exchange));
    REQUIRE_EQ(message_types(client.drain()), (std::vector<std::string>{"5"}));
    client.send("5", "");
    CHECK(client.drain().empty());
    CHECK(client.connection().wants_disconnect());
}

// A client that sends Logon again on a live session is logged out with the
// reason and disconnected.
TEST_CASE(second_logon_on_a_live_session_is_logged_out) {
    FixTestExchange exchange;
    FixTestConnection client(exchange, "CLIENT2");
    client.logon(30, false, {});
    client.send("A", "98=0|108=30|");
    const auto messages = client.drain();
    REQUIRE_EQ(message_types(messages), (std::vector<std::string>{"5"}));
    CHECK_EQ(messages.front().get(58), std::string("unexpected Logon"));
    CHECK(client.connection().wants_disconnect());
}
