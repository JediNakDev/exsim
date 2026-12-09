// FixClient against a real FixConnection in memory: Logon golden, typed
// callbacks, heartbeats and TestRequests in both directions, gap recovery on
// both sides, reconnect, refused Logon, Logout.

#include "test/exsim/gateway/fix/fix_test_support.hpp"

#include <string>
#include <vector>

using namespace fix_test;

namespace {

using Strings = std::vector<std::string>;

std::string possdup_suffix(const fix::FixInboundMessageInfo& info) { return info.possible_duplicate ? ":dup" : ""; }

struct RecordingHandler {
    Strings events;

    void on_logon(const fix::FixInboundMessageInfo& info) { events.push_back("A:" + std::to_string(info.sequence)); }
    void on_execution_report(const fix44::ExecutionReport& report, const fix::FixInboundMessageInfo& info) {
        events.push_back("8:" + std::to_string(info.sequence) + ":" + std::string(report.client_order_id.view()) + ":" +
                         std::string(1, report.execution_type) + ":" + std::to_string(report.leaves_quantity) +
                         possdup_suffix(info));
    }
    void on_order_cancel_reject(const fix44::OrderCancelReject& reject, const fix::FixInboundMessageInfo& info) {
        events.push_back("9:" + std::to_string(info.sequence) + ":" + std::string(reject.client_order_id.view()) + ":" +
                         std::string(1, reject.response_to) + ":" + std::to_string(reject.reason));
    }
    void on_order_mass_cancel_report(const fix44::OrderMassCancelReport& report,
                                     const fix::FixInboundMessageInfo& info) {
        events.push_back("r:" + std::to_string(info.sequence) + ":" + std::string(report.client_order_id.view()) + ":" +
                         std::string(1, report.response) + ":" + std::to_string(report.total_affected_orders));
    }
    void on_session_reject(const fix44::Reject& reject, const fix::FixInboundMessageInfo& info) {
        events.push_back("3:" + std::to_string(info.sequence) + ":" + std::to_string(reject.reference_tag) + ":" +
                         std::to_string(reject.reason));
    }
    void on_business_message_reject(const fix44::BusinessMessageReject& reject,
                                    const fix::FixInboundMessageInfo& info) {
        events.push_back("j:" + std::to_string(info.sequence) + ":" + std::string(reject.reference_type.view()) + ":" +
                         std::to_string(reject.reason));
    }
    void on_logout(std::string_view) { events.push_back("5"); }
};

using Wire = FixClientWire<RecordingHandler>;

struct ConnectedClient {
    FixTestExchange exchange;
    RecordingHandler handler;
    Wire wire{exchange, handler, client_settings("CLIENT1", "secret1")};
    ConnectedClient() {
        wire.connect(false);
        wire.pump();
    }
};

}  // namespace

TEST_CASE(gateway_fix_client, typed_callbacks_for_every_application_message) {
    ConnectedClient connected;
    auto& client = connected.wire.client();
    const auto now = connected.exchange.fix_time();
    CHECK(client.send_new_order_single(make_new_order_single("B1", exsim::Side::BUY, 100, 150 * kDollar), now));
    CHECK(client.send_order_cancel_replace_request(
        make_replace_request("B1", "B1R", exsim::Side::BUY, 80, 150 * kDollar), now));
    CHECK(client.send_order_cancel_request(make_cancel_request("NOPE", "C1", exsim::Side::BUY), now));
    CHECK(client.send_new_order_single(make_new_order_single("B2", exsim::Side::BUY, 10, 149 * kDollar), now));
    CHECK(client.send_order_mass_cancel_request(make_mass_cancel_request("MC1"), now));
    // Empty Symbol: the exchange answers with a session Reject (373=4).
    CHECK(client.send_new_order_single(make_new_order_single("B3", exsim::Side::BUY, 10, 149 * kDollar, ""), now));
    connected.wire.pump();
    CHECK_EQ(connected.handler.events, (Strings{"A:1", "8:2:B1:0:100", "8:3:B1R:5:80", "9:4:C1:1:1", "8:5:B2:0:10",
                                                "8:6:MC1:4:0", "8:7:MC1:4:0", "r:8:MC1:7:2", "3:9:55:4"}));
    CHECK_EQ(engine_command_tokens(connected.exchange, 1), (Strings{"D:B1", "G:B1R", "D:B2", "q:MC1"}));
}

TEST_CASE(gateway_fix_client, client_recovers_dropped_exchange_messages) {
    ConnectedClient connected;
    auto& client = connected.wire.client();
    connected.exchange.drop_next_outbound_messages(1, 1);
    const auto now = connected.exchange.fix_time();
    CHECK(client.send_new_order_single(make_new_order_single("B1", exsim::Side::BUY, 100, 150 * kDollar), now));
    CHECK(client.send_new_order_single(make_new_order_single("B2", exsim::Side::BUY, 100, 150 * kDollar), now));
    connected.wire.pump();
    // ER 2 was stored but not sent; ER 3 revealed the gap; the client asked
    // for 2.. and delivered 2 (PossDup) then the held 3, each once.
    CHECK_EQ(connected.handler.events, (Strings{"A:1", "8:2:B1:0:100:dup", "8:3:B2:0:100"}));
    CHECK_EQ(client.counters().resend_requests_sent, 1u);
    CHECK_EQ(client.counters().duplicates_suppressed, 1u);  // ER 3 resent as PossDup
    CHECK(!client.resend_request_outstanding());
}

TEST_CASE(gateway_fix_client, reconnect_continues_sequences_and_recovers) {
    ConnectedClient connected;
    auto& client = connected.wire.client();
    CHECK(client.send_new_order_single(make_new_order_single("B1", exsim::Side::BUY, 100, 150 * kDollar),
                                       connected.exchange.fix_time()));
    connected.wire.pump();
    connected.wire.disconnect();  // cancel-on-disconnect stores ER 3 for the client
    CHECK(!client.active());
    connected.wire.connect(false);
    CHECK_EQ(connected.wire.client_to_exchange().bytes().find("34=3\001") != std::string_view::npos, true);
    connected.wire.pump();
    CHECK(client.active());
    CHECK_EQ(connected.handler.events, (Strings{"A:1", "8:2:B1:0:100", "A:4", "8:3:B1:4:0:dup"}));
    CHECK_EQ(client.session_day_state().expected_inbound_seq(), 5u);
}

TEST_CASE(gateway_fix_client, logon_golden_and_handshake) {
    FixTestExchange exchange;
    RecordingHandler handler;
    Wire wire(exchange, handler, client_settings("CLIENT1", "secret1"));
    wire.connect(false);
    CHECK_EQ(with_pipes(wire.client_to_exchange().bytes()),
             with_pipes(fix_frame("35=A|49=CLIENT1|56=EXSIM|34=1|52=20261103-09:30:00.000|98=0|108=30|554=secret1|")));
    wire.pump();
    CHECK(wire.client().active());
    CHECK(wire.connection().phase() == fix::FixConnectionPhase::Active);
    CHECK_EQ(handler.events, (Strings{"A:1"}));
    CHECK_EQ(wire.client().session_day_state().expected_inbound_seq(), 2u);
    CHECK_EQ(wire.client().session_day_state().next_outbound_seq(), 2u);
}

TEST_CASE(gateway_fix_client, reset_logon_golden) {
    FixTestExchange exchange;
    RecordingHandler handler;
    Wire wire(exchange, handler, client_settings("CLIENT2", {}, 10));
    wire.connect(true);
    CHECK_EQ(with_pipes(wire.client_to_exchange().bytes()),
             with_pipes(fix_frame("35=A|49=CLIENT2|56=EXSIM|34=1|52=20261103-09:30:00.000|98=0|108=10|141=Y|")));
    wire.pump();
    CHECK(wire.client().active());
}
