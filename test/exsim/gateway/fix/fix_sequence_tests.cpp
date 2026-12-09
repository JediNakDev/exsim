// Inbound MsgSeqNum handling (gateway mapping 3, session layer): gaps with
// trading messages, gap fills (in order, duplicate, overlapping, high),
// SequenceReset-Reset, too-low sequences, PossDup suppression, bounded hold
// queue overflow, early service of ResendRequest, CompID and structural errors.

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

TEST_CASE(gateway_fix_sequence, gap_fill_not_above_its_sequence_is_rejected) {
    FixTestExchange exchange;
    FixTestConnection client(exchange, "CLIENT2");
    client.logon(30, false, {});
    client.send_at("4", 2, "123=Y|36=2|");
    const auto messages = client.drain();
    REQUIRE_EQ(messages.size(), std::size_t{1});
    CHECK_EQ(
        messages[0].pipes(),
        with_pipes(exchange_message("3", 2, "45=2|371=36|372=4|373=5|58=NewSeqNo must exceed MsgSeqNum|", "CLIENT2")));
    CHECK_EQ(expected_inbound(exchange), 3u);
    CHECK(!client.connection().wants_disconnect());
}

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

TEST_CASE(gateway_fix_sequence, early_heartbeat_with_bad_sending_time_keeps_the_probe) {
    struct Case {
        const char* header;
        const char* reject_reason;  // SessionRejectReason(373) when the gap fills
    };
    for (const Case& test : {Case{"", "1"}, Case{"52=bad|", "6"}, Case{"52=20261103-09:30:00.000|43=Y|", "1"},
                             Case{"52=20261103-09:30:00.000|43=Y|122=20261103-09:31:00.000|", "10"}}) {
        FixTestExchange exchange;
        FixTestConnection client(exchange, "CLIENT2");
        client.logon(10, false, {});
        client.tick(15 * fix::kNanosecondsPerSecond);
        const auto messages = client.drain();
        const auto probe = std::find_if(messages.begin(), messages.end(),
                                        [](const ParsedFixMessage& message) { return message.type() == "1"; });
        REQUIRE(probe != messages.end());
        const std::uint64_t held = client.next_sequence + 3;
        client.feed(fix_frame("35=0|49=CLIENT2|56=EXSIM|34=" + std::to_string(held) + "|" + test.header +
                              "112=" + probe->get(112) + "|"));
        CHECK(client.connection().test_request_outstanding());
        client.drain();  // our ResendRequest for the gap
        for (std::uint64_t sequence = client.next_sequence; sequence < held; ++sequence) {
            client.send_at("0", sequence, "");
        }
        const auto replies = client.drain();
        const bool logout = std::string_view(test.reject_reason) == "10";
        REQUIRE_EQ(replies.size(), std::size_t{logout ? 2u : 1u});
        CHECK_EQ(replies[0].type(), std::string("3"));
        CHECK_EQ(replies[0].get(373), std::string(test.reject_reason));
        if (logout) CHECK_EQ(replies[1].type(), std::string("5"));
        CHECK(client.connection().test_request_outstanding());
    }
}

TEST_CASE(gateway_fix_sequence, comp_id_problem_rejects_and_logs_out) {
    FixTestExchange exchange;
    FixTestConnection client(exchange, "CLIENT2");
    client.logon(30, false, {});
    client.feed(client_message("0", 2, "", "CLIENT9"));
    const auto messages = client.drain();
    REQUIRE_EQ(messages.size(), std::size_t{2});
    CHECK_EQ(messages[0].pipes(),
             with_pipes(exchange_message("3", 2, "45=2|371=49|372=0|373=9|58=CompID problem|", "CLIENT2")));
    CHECK_EQ(messages[1].pipes(), with_pipes(exchange_message("5", 3, "58=CompID problem|", "CLIENT2")));
    CHECK(client.connection().wants_disconnect());
}

TEST_CASE(gateway_fix_sequence, parseable_semantic_errors_consume_sequence_and_reject) {
    FixTestExchange exchange;
    FixTestConnection client(exchange, "CLIENT2");
    client.logon(30, false, {});
    // Duplicate tag.
    client.send("0", "112=A|112=B|");
    // Unsupported MsgType.
    client.send("ZZ", "");
    // Missing required application field (Symbol).
    client.send("D", "11=X1|54=1|38=100|40=2|44=150|59=0|60=20261103-09:30:00.000|");
    // Disallowed value (Side 3).
    client.send("D", "11=X2|55=AAPL|54=3|38=100|40=2|44=150|59=0|60=20261103-09:30:00.000|");
    // Limit order without Price.
    client.send("D", "11=X3|55=AAPL|54=1|38=100|40=2|59=0|60=20261103-09:30:00.000|");
    // ResendRequest with BeginSeqNo 0 and with EndSeqNo below BeginSeqNo.
    client.send("2", "7=0|16=0|");
    client.send("2", "7=5|16=4|");
    // Bad SendingTime.
    client.feed(fix_frame("35=0|49=CLIENT2|56=EXSIM|34=" + std::to_string(client.next_sequence++) + "|52=yesterday|"));
    // Empty value.
    client.send("D", "11=|55=AAPL|54=1|38=100|40=2|44=150|59=0|60=20261103-09:30:00.000|");
    const auto messages = client.drain();
    REQUIRE_EQ(messages.size(), std::size_t{9});
    const char* expected[] = {
        "45=2|371=112|372=0|373=13|58=tag appears more than once|",
        "45=3|371=35|372=ZZ|373=11|58=invalid MsgType|",
        "45=4|371=55|372=D|373=1|58=required tag missing|",
        "45=5|371=54|372=D|373=5|58=value is incorrect for this tag|",
        "45=6|371=44|372=D|373=1|58=Price(44) required for OrdType 2|",
        "45=7|371=7|372=2|373=5|58=BeginSeqNo must be positive|",
        "45=8|371=16|372=2|373=5|58=EndSeqNo below BeginSeqNo|",
        "45=9|371=52|372=0|373=6|58=incorrect data format|",
        "45=10|371=11|372=D|373=4|58=tag specified without a value|",
    };
    for (std::size_t index = 0; index < messages.size(); ++index) {
        CHECK_EQ(messages[index].pipes(), with_pipes(exchange_message("3", 2 + index, expected[index], "CLIENT2")));
    }
    CHECK_EQ(expected_inbound(exchange), 11u);
    CHECK(engine_command_tokens(exchange, 2).empty());
    CHECK(!client.connection().wants_disconnect());
}

TEST_CASE(gateway_fix_sequence, unexpected_logon_while_active_logs_out) {
    FixTestExchange exchange;
    FixTestConnection client(exchange, "CLIENT2");
    client.logon(30, false, {});
    client.send("A", "98=0|108=30|141=Y|");
    const auto messages = client.drain();
    REQUIRE_EQ(messages.size(), std::size_t{1});
    CHECK_EQ(messages[0].pipes(), with_pipes(exchange_message("5", 2, "58=unexpected Logon|", "CLIENT2")));
    CHECK(client.connection().wants_disconnect());
    CHECK_EQ(exchange.user(2).session_day_state().next_outbound_seq(), 3u);  // no reset happened
}

TEST_CASE(gateway_fix_sequence, sequence_reset_validates_timestamps_before_sequence_change) {
    for (const auto mode : {"Y", "N"}) {
        for (const auto header :
             {"", "52=bad|", "52=20261103-09:30:00.000|43=Y|", "52=20261103-09:30:00.000|43=Y|122=bad|",
              "52=20261103-09:30:00.000|43=Y|122=20261103-09:31:00.000|"}) {
            FixTestExchange exchange;
            FixTestConnection client(exchange, "CLIENT2");
            client.logon(30, false, {});
            client.feed(fix_frame("35=4|49=CLIENT2|56=EXSIM|34=2|" + std::string(header) + "123=" + mode + "|36=50|"));
            const auto messages = client.drain();
            REQUIRE(!messages.empty());
            CHECK_EQ(messages[0].type(), std::string("3"));
            CHECK_EQ(expected_inbound(exchange), 2u);
        }
    }
}
