// Inbound MsgSeqNum handling (gateway mapping 3, session layer):
// SequenceReset-Reset and bounded hold queue overflow.

#include "test/exsim/gateway/fix/fix_test_support.hpp"

#include <algorithm>
#include <string>
#include <vector>

using namespace fix_test;

namespace {

using Tokens = std::vector<std::string>;

std::string order(std::string_view client_order_id) {
    return new_order_fields(client_order_id, "1", 100, "150", "AAPL");
}

std::uint64_t expected_inbound(FixTestExchange& exchange) {
    return exchange.user(2).session_day_state().expected_inbound_seq();
}

}  // namespace

TEST_CASE(gateway_fix_sequence, sequence_reset_reset_mode) {
    FixTestExchange exchange;
    FixTestConnection client(exchange, "CLIENT2");
    client.logon(30, false, {});
    client.send_at("0", 2, "");
    client.send_at("0", 3, "");
    // Decreasing NewSeqNo: rejected, expected unchanged. MsgSeqNum is ignored.
    client.send_at("4", 99, "123=N|36=2|");
    auto messages = client.drain();
    REQUIRE_EQ(messages.size(), std::size_t{1});
    CHECK_EQ(messages[0].pipes(),
             with_pipes(
                 exchange_message("3", 2, "45=99|371=36|372=4|373=5|58=attempt to lower sequence number|", "CLIENT2")));
    CHECK_EQ(expected_inbound(exchange), 4u);
    // Equal: no effect. Increasing: advances without application delivery.
    client.send_at("4", 1, "123=N|36=4|");
    CHECK_EQ(expected_inbound(exchange), 4u);
    client.send_at("4", 1, "123=N|36=20|");
    CHECK_EQ(expected_inbound(exchange), 20u);
    CHECK(client.drain().empty());
    CHECK(!client.connection().wants_disconnect());
}

TEST_CASE(gateway_fix_sequence, bounded_hold_overflow_discards_and_recovers_in_order) {
    FixTestExchange exchange;
    fix::FixSessionSettings settings;
    settings.held_inbound_message_slots = 2;
    FixTestConnection client(exchange, "CLIENT2", settings);
    client.logon(30, false, {});
    for (std::uint64_t sequence = 3; sequence <= 6; ++sequence) {
        client.send_at("D", sequence, order("B" + std::to_string(sequence)));
    }
    CHECK_EQ(client.connection().held_message_count(), std::size_t{2});
    CHECK_EQ(client.connection().counters().held_messages_discarded, 2u);
    CHECK(engine_command_tokens(exchange, 2).empty());

    client.send_at("D", 2, order("B2"));
    // 5 and 6 were discarded: never applied early, recovery still pending.
    CHECK_EQ(engine_command_tokens(exchange, 2), (Tokens{"D:B2", "D:B3", "D:B4"}));
    CHECK_EQ(expected_inbound(exchange), 5u);
    CHECK(client.connection().resend_request_outstanding());
    client.drain();

    // Progress was made since the request: the retry timer waits another period.
    client.tick(2 * fix::kNanosecondsPerSecond);
    CHECK(client.drain().empty());
    client.tick(2 * fix::kNanosecondsPerSecond);
    auto messages = client.drain();
    REQUIRE_EQ(messages.size(), std::size_t{1});
    CHECK_EQ(messages[0].type(), std::string("2"));
    CHECK_EQ(messages[0].get(7), std::string("5"));
    CHECK_EQ(messages[0].get(16), std::string("0"));

    client.send_at("D", 5, order("B5"), true);
    client.send_at("D", 6, order("B6"), true);
    CHECK_EQ(engine_command_tokens(exchange, 2), (Tokens{"D:B2", "D:B3", "D:B4", "D:B5", "D:B6"}));
    CHECK(!client.connection().resend_request_outstanding());
}
