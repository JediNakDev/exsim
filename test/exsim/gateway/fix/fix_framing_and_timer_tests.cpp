// Partial frames and the heartbeat / TestRequest / timeout timers on the
// injected clock.

#include "test/exsim/gateway/fix/fix_test_support.hpp"

#include <string>
#include <vector>

using namespace fix_test;

namespace {

using Tokens = std::vector<std::string>;
constexpr exsim::Timestamp kSecond = fix::kNanosecondsPerSecond;

std::string order(std::string_view client_order_id) {
    return new_order_fields(client_order_id, "1", 100, "150", "AAPL");
}

}  // namespace

TEST_CASE(partial_frames_wait_for_more_bytes) {
    FixTestExchange exchange;
    FixTestConnection client(exchange, "CLIENT2");
    client.logon(30, false, {});
    const std::string frame = client_message("D", 2, order("G2"), "CLIENT2");
    for (std::size_t split = 1; split < frame.size(); split += 7) {
        // Feeding a prefix consumes nothing; the remainder completes it.
        CHECK_EQ(client.feed(frame.substr(0, split)), std::size_t{0});
    }
    CHECK_EQ(client.feed(frame), frame.size());
    CHECK_EQ(engine_command_tokens(exchange, 2), (Tokens{"D:G2"}));
}

TEST_CASE(test_request_then_timeout_at_twice_the_interval) {
    FixTestExchange exchange;
    FixTestConnection client(exchange, "CLIENT2");
    client.logon(10, false, {});
    client.tick(10 * kSecond);
    CHECK_EQ(message_types(client.drain()), (Tokens{"0"}));
    client.tick(5 * kSecond);
    auto messages = client.drain();
    REQUIRE_EQ(messages.size(), std::size_t{1});
    CHECK_EQ(messages[0].pipes(),
             with_pipes(fix_frame("35=1|49=EXSIM|56=CLIENT2|34=3|52=20261103-09:30:15.000|112=TEST1|")));
    CHECK(client.connection().test_request_outstanding());
    // Unrelated traffic and a non-matching Heartbeat do not clear the probe.
    client.send("0", "");
    client.send("0", "112=OTHER|");
    CHECK(client.connection().test_request_outstanding());
    client.tick(5 * kSecond - 1);
    CHECK(!client.connection().wants_disconnect());
    client.tick(1);
    messages = client.drain();
    REQUIRE(!messages.empty());
    CHECK_EQ(messages.back().type(), std::string("5"));
    CHECK_EQ(messages.back().get(58), std::string("heartbeat timeout"));
    CHECK(client.connection().wants_disconnect());
}

TEST_CASE(inbound_traffic_postpones_test_request) {
    FixTestExchange exchange;
    FixTestConnection client(exchange, "CLIENT2");
    client.logon(10, false, {});
    client.tick(14 * kSecond);
    client.send("0", "");
    client.tick(14 * kSecond);
    for (const auto& message : client.drain()) {
        CHECK(message.type() != "1");
    }
    CHECK(!client.connection().test_request_outstanding());
}

TEST_CASE(zero_heartbeat_interval_disables_heartbeats) {
    FixTestExchange exchange;
    FixTestConnection client(exchange, "CLIENT2");
    client.logon(0, false, {});
    client.tick(3600 * kSecond);
    CHECK(client.drain().empty());
    CHECK(!client.connection().wants_disconnect());
}

// An early Heartbeat whose TestReqID answers the outstanding probe clears it.
TEST_CASE(early_heartbeat_answering_the_probe_clears_it) {
    FixTestExchange exchange;
    FixTestConnection client(exchange, "CLIENT2");
    client.logon(10, false, {});
    client.tick(15 * fix::kNanosecondsPerSecond);
    const auto messages = client.drain();
    const ParsedFixMessage* probe = first_of_type(messages, "1");
    REQUIRE(probe != nullptr);
    client.send_at("0", client.next_sequence + 3, "112=" + probe->get(112) + "|");
    CHECK(!client.connection().test_request_outstanding());
    client.tick(5 * fix::kNanosecondsPerSecond);
    CHECK(!client.connection().wants_disconnect());
}
