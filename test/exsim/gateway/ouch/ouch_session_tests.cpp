// Session behaviour: replay, heartbeats, idle timeout, framing split at any
// byte, cancel-on-disconnect, store-full and send-buffer-full policies,
// fault hooks and the trading-day lifecycle.

#include "test/exsim/gateway/ouch/ouch_test_harness.hpp"

#include <random>
#include <string>
#include <string_view>
#include <vector>

using namespace exsim;
using namespace exsim::gateway::ouch;
using namespace exsim::gateway::ouch::testing;

namespace {

constexpr Price kHundredDollars = 1'000'000;
constexpr Price kTick = 100;

std::string login_accepted_golden(std::uint64_t sequence) {
    return Golden().alpha("EXSIM", 10).numeric(sequence, 20).soup('A');
}

std::vector<std::string> stored_frames(const TestUserState& user_state, std::uint64_t first_sequence = 1) {
    std::vector<std::string> frames;
    for (std::uint64_t sequence = first_sequence; sequence <= user_state.store().last_seq(); ++sequence) {
        const gateway::SequencedStore::Message message = user_state.store().get(sequence);
        frames.emplace_back(message.bytes.data(), message.bytes.size());
    }
    return frames;
}

const ReceivedMessage* find_accepted(const RecordingHandler& handler, std::string_view token) {
    for (const ReceivedMessage& message : handler.messages) {
        if (message.type == 'A' && token_text(message.accepted.token) == token) return &message;
    }
    return nullptr;
}

std::size_t count_accepted(const RecordingHandler& handler, std::string_view token) {
    std::size_t count = 0;
    for (const ReceivedMessage& message : handler.messages) {
        count += message.type == 'A' && token_text(message.accepted.token) == token ? 1 : 0;
    }
    return count;
}

}  // namespace

TEST_CASE(replay_pauses_on_a_full_sink_and_resumes_in_order) {
    TestExchange exchange;
    RawSession alice(exchange);
    REQUIRE(alice.login("alice", "alicepw"));
    {
        RawSession bob(exchange);
        REQUIRE(bob.login("bob", "bobpw"));
        for (int index = 0; index < 40; ++index) {
            bob.send_message(
                enter_order("ASK" + std::to_string(index), 'S', 10, "AAPL", kHundredDollars + index * kTick));
        }
    }
    const std::uint64_t stored_before_replay = exchange.user_state(2).store().last_seq();
    REQUIRE_EQ(stored_before_replay, 41u);

    RawSession bob(exchange, 400);  // room for the Login Accepted and a few messages only
    REQUIRE(bob.login("bob", "bobpw", 1));
    CHECK(bob.connection().is_replaying());
    CHECK(bob.connection().state() == OuchConnectionState::LoggedIn);

    // A live message while the replay is paused is queued behind it, not dropped.
    alice.send_message(enter_order("BID1", 'B', 10, "AAPL", kHundredDollars));
    CHECK(bob.connection().state() == OuchConnectionState::LoggedIn);

    std::vector<std::string> received = bob.take_frames();
    REQUIRE(!received.empty());
    CHECK(received[0] == login_accepted_golden(1));
    received.erase(received.begin());
    int resumptions = 0;
    while (bob.connection().is_replaying() && resumptions < 100) {
        ++resumptions;
        exchange.advance(2 * kOneSecond);
        bob.send(control_frame<'R'>());  // the client stays active
        // Sink still full: the timer neither heartbeats nor closes mid-replay.
        bob.timer();
        CHECK(bob.connection().state() == OuchConnectionState::LoggedIn);
        std::vector<std::string> drained = bob.take_frames();
        // Alternate the two resumption paths.
        if (resumptions % 2 == 0) {
            bob.connection().on_writable(exchange);
        } else {
            bob.timer();
        }
        for (std::string& frame : bob.take_frames()) drained.push_back(std::move(frame));
        for (std::string& frame : drained) {
            CHECK_EQ(frame_type(frame), 'S');
            received.push_back(std::move(frame));
        }
    }
    CHECK_GT(resumptions, 3);
    CHECK(!bob.connection().is_replaying());
    CHECK(received == stored_frames(exchange.user_state(2)));
    CHECK_EQ(sequenced_types(received).back(), 'E');
}

TEST_CASE(live_output_that_does_not_fit_closes_with_send_buffer_full) {
    TestExchange exchange;
    RawSession bob(exchange, 200);
    REQUIRE(bob.login("bob", "bobpw"));                                       // 33 + 13 bytes
    bob.send_message(enter_order("ASK1", 'S', 10, "AAPL", kHundredDollars));  // + 69
    bob.send_message(enter_order("ASK2", 'S', 10, "AAPL", kHundredDollars));  // + 69 = 184
    CHECK(bob.connection().state() == OuchConnectionState::LoggedIn);
    bob.send_message(enter_order("ASK3", 'S', 10, "AAPL", kHundredDollars));  // does not fit
    CHECK(bob.connection().close_reason() == OuchCloseReason::SendBufferFull);
    CHECK(!bob.connection().flush_before_close());
    CHECK(!exchange.is_bound(2));
    CHECK_EQ(exchange.user_state(2).store().last_seq(), 4u);
    CHECK(exchange.find_live_order(2, padded_token("ASK3")).has_value());  // bob: no cancel-on-disconnect

    RawSession recovered(exchange);
    REQUIRE(recovered.login("bob", "bobpw", 4));
    const std::vector<std::string> frames = recovered.take_frames();
    REQUIRE_EQ(frames.size(), 2u);
    CHECK_EQ(token_text(decode_ouch<ouch42::OrderAccepted>(frames[1]).token), "ASK3");
}

TEST_CASE(frames_split_at_arbitrary_boundaries_give_identical_output) {
    std::string script = login_frame("alice", "alicepw", "", 0);
    script += unsequenced_frame(enter_order("BID1", 'B', 100, "AAPL", kHundredDollars));
    script += unsequenced_frame(enter_order("ASK1", 'S', 40, "AAPL", kHundredDollars));  // self-trade, both legs
    script += control_frame<'R'>();
    script += Golden().alpha("debug", 5).soup('+');
    script += unsequenced_frame(replace_order("BID1", "BID2", 90, kHundredDollars - kTick));
    script += unsequenced_frame(cancel_order("BID2", 70));
    script += unsequenced_frame(enter_order("BAD1", 'B', 100, "ZZZZ", kHundredDollars));
    script += Golden().byte('M').alpha("BID2", 14).byte('B').u32(5).soup('U');
    script += unsequenced_frame(enter_order("IOC1", 'S', 500, "AAPL", kHundredDollars - kTick, 0));

    auto run = [&](const std::vector<std::size_t>& chunk_ends) {
        TestExchange exchange;
        RawSession session(exchange);
        std::size_t begin = 0;
        for (const std::size_t end : chunk_ends) {
            session.send(std::string_view(script).substr(begin, end - begin));
            begin = end;
        }
        return std::string(session.connection().sink().view());
    };

    const std::string whole_output = run({script.size()});
    const std::vector<std::string> frames = split_frames(whole_output);
    CHECK_EQ(frame_type(frames.front()), 'A');
    // IOC1 executes against alice's own BID2: both legs, buy first, then the IOC remainder.
    CHECK_EQ(sequenced_types(frames), "SAAEEUCJJAEEC");

    for (std::size_t chunk_size = 1; chunk_size <= 60; ++chunk_size) {
        std::vector<std::size_t> chunk_ends;
        for (std::size_t end = chunk_size; end < script.size(); end += chunk_size) chunk_ends.push_back(end);
        chunk_ends.push_back(script.size());
        CHECK(run(chunk_ends) == whole_output);
    }
    std::mt19937 random(20261103);
    for (int iteration = 0; iteration < 100; ++iteration) {
        std::vector<std::size_t> chunk_ends;
        for (std::size_t end = 0;;) {
            end += 1 + random() % 70;
            if (end >= script.size()) break;
            chunk_ends.push_back(end);
        }
        chunk_ends.push_back(script.size());
        CHECK(run(chunk_ends) == whole_output);
    }
}

TEST_CASE(store_admission_reserve_closes_instead_of_storing) {
    TestExchangeConfig config = TestExchangeConfig::standard();
    config.limits.store_messages = 8;
    config.limits.store_reserve_messages = 3;
    TestExchange exchange(config);
    RawSession bob(exchange);            // no cancel-on-disconnect
    REQUIRE(bob.login("bob", "bobpw"));  // 1: S
    for (int index = 1; index <= 4; ++index) {
        bob.send_message(enter_order("BID" + std::to_string(index), 'B', 10, "AAPL", kHundredDollars));
    }
    CHECK_EQ(bob.take_types(), "SAAAA");  // 5 stored, 3 free: at the reserve
    // A new order at the reserve stores nothing (no J): the connection closes.
    bob.send_message(enter_order("BID5", 'B', 10, "AAPL", kHundredDollars));
    CHECK(bob.take_frames().empty());
    CHECK(bob.connection().close_reason() == OuchCloseReason::StoreReserveReached);
    CHECK(bob.connection().flush_before_close());
    CHECK_EQ(exchange.user_state(2).store().last_seq(), 5u);
    CHECK_EQ(exchange.user_state(2).statistics().requests_refused_at_store_reserve, 1u);
    CHECK_EQ(exchange.user_state(2).find_cl_ord_id(padded_token("BID5")), 0u);  // not interned: may be sent later
    bob.disconnect();

    // Normal reconnect; a replace at the reserve closes the same way.
    RawSession again(exchange);
    REQUIRE(again.login("bob", "bobpw", 6));
    CHECK(again.take_frames().size() == 1u);  // Login Accepted only
    again.send_message(replace_order("BID1", "BID1R", 20, kHundredDollars));
    CHECK(again.take_frames().empty());
    CHECK(again.connection().close_reason() == OuchCloseReason::StoreReserveReached);
    CHECK_EQ(exchange.user_state(2).statistics().requests_refused_at_store_reserve, 2u);
    CHECK_EQ(exchange.submitted_command_count(), 4u);
    again.disconnect();

    // Cancels of live orders use the reserve.
    RawSession bob_third(exchange);
    REQUIRE(bob_third.login("bob", "bobpw", 6));
    bob_third.take_frames();
    for (const char* token : {"BID1", "BID2", "BID3"}) bob_third.send_message(cancel_order(token, 0));
    CHECK_EQ(bob_third.take_types(), "CCC");  // messages 6 to 8: the store is now full
    CHECK(bob_third.connection().state() == OuchConnectionState::LoggedIn);

    // Hard overflow: the report is lost, the session ends for the day.
    bob_third.send_message(cancel_order("BID4", 0));
    const std::vector<std::string> frames = bob_third.take_frames();
    REQUIRE_EQ(frames.size(), 1u);
    CHECK(frames[0] == control_frame<'Z'>());
    CHECK(bob_third.connection().close_reason() == OuchCloseReason::StoreFull);
    CHECK(bob_third.connection().flush_before_close());
    CHECK(exchange.user_state(2).store_overflowed());
    CHECK_EQ(exchange.user_state(2).statistics().messages_lost_to_store_overflow, 1u);
    CHECK_EQ(exchange.engine().live_order_count(), 0u);

    RawSession after_overflow(exchange);
    CHECK(!after_overflow.login("bob", "bobpw", 1));
    CHECK(after_overflow.take_frames().front() == Golden().byte('S').soup('J'));

    // Next trading day: statistics are per day too.
    after_overflow.disconnect();
    bob_third.disconnect();
    exchange.user_state(2).reset_for_new_trading_day();
    CHECK_EQ(exchange.user_state(2).statistics().requests_refused_at_store_reserve, 0u);
    CHECK_EQ(exchange.user_state(2).statistics().messages_lost_to_store_overflow, 0u);
    RawSession next_day(exchange);
    CHECK(next_day.login("bob", "bobpw", 1));
    CHECK_EQ(next_day.take_types(), "S");
}

TEST_CASE(store_admission_counts_bytes_too) {
    TestExchangeConfig config = TestExchangeConfig::standard();
    config.limits.store_messages = 1000;
    config.limits.store_bytes = 4 * kMaxFramedOutboundBytes;  // 332 bytes
    config.limits.store_reserve_messages = 2;
    TestExchange exchange(config);
    RawSession alice(exchange);
    REQUIRE(alice.login("alice", "alicepw"));                                   // S: 13 bytes, 319 free
    alice.send_message(enter_order("BID1", 'B', 10, "AAPL", kHundredDollars));  // 250 free afterwards
    alice.send_message(enter_order("BID2", 'B', 10, "AAPL", kHundredDollars));  // admitted (250 / 83 = 3)
    alice.send_message(enter_order("BID3", 'B', 10, "AAPL", kHundredDollars));  // 181 / 83 = 2: refused
    CHECK_EQ(alice.take_types(), "SAA");
    CHECK(alice.connection().close_reason() == OuchCloseReason::StoreReserveReached);
}

// A drop_out cut never writes past a gap: clearing the fault mid-cut closes
// the connection at the next message instead of sending it.
TEST_CASE(drop_out_cleared_mid_cut_still_closes) {
    TestExchange exchange;
    RawSession bob(exchange);
    REQUIRE(bob.login("bob", "bobpw"));  // 1: S
    bob.take_frames();
    exchange.drop_next_outbound_messages(2, 2);
    bob.send_message(enter_order("BID1", 'B', 10, "AAPL", kHundredDollars));  // 2: dropped
    CHECK(bob.connection().state() == OuchConnectionState::LoggedIn);
    exchange.drop_next_outbound_messages(2, 0);                               // `fault user BOB off`
    bob.send_message(enter_order("BID2", 'B', 10, "AAPL", kHundredDollars));  // 3: not written
    CHECK(bob.take_frames().empty());
    CHECK(bob.connection().close_reason() == OuchCloseReason::FaultDropOut);
    bob.disconnect();

    RawSession recovered(exchange);
    REQUIRE(recovered.login("bob", "bobpw", 2));  // the client saw message 1
    CHECK_EQ(recovered.take_types(), "AA");
}

// End of Session during a cut would tell the client not to reconnect while
// it is missing messages: the cut closes the connection without it.
TEST_CASE(end_session_during_a_drop_out_cut_sends_no_end_of_session) {
    TestExchange exchange;
    RawSession bob(exchange);
    REQUIRE(bob.login("bob", "bobpw"));
    bob.take_frames();
    exchange.drop_next_outbound_messages(2, 3);
    bob.send_message(enter_order("BID1", 'B', 10, "AAPL", kHundredDollars));  // dropped, two left
    bob.connection().end_session(exchange);
    CHECK(bob.take_frames().empty());  // no 'Z'
    CHECK(bob.connection().close_reason() == OuchCloseReason::FaultDropOut);
}

TEST_CASE(trading_day_lifecycle) {
    TestExchange exchange;
    {
        RawSession alice(exchange);
        REQUIRE(alice.login("alice", "alicepw"));
        alice.send_message(enter_order("BID1", 'B', 100, "AAPL", kHundredDollars));
        alice.take_frames();
        exchange.set_phase(0, Phase::Closed);
        std::vector<std::string> frames = alice.take_frames();
        REQUIRE_EQ(frames.size(), 1u);
        CHECK_EQ(decode_ouch<ouch42::OrderCanceled>(frames[0]).reason, 'E');
        exchange.advance(kOneSecond);
        exchange.user_states().on_shutdown(exchange.now(), exchange);  // System Event 'E' for every OUCH user
        alice.connection().end_session(exchange);
        frames = alice.take_frames();
        REQUIRE_EQ(frames.size(), 2u);
        CHECK(frames[0] == Golden().byte('S').u64(kNineThirty + kOneSecond).byte('E').soup('S'));
        CHECK(frames[1] == control_frame<'Z'>());
    }
    CHECK_EQ(exchange.user_state(2).store().last_seq(), 1u);  // bob never logged in: just the stored 'E'
    exchange.user_states().reset_for_new_trading_day();
    CHECK_EQ(exchange.user_state(1).store().last_seq(), 0u);
    CHECK_EQ(exchange.user_state(2).store().last_seq(), 0u);
    exchange.set_phase(0, Phase::Continuous);
    RawSession alice(exchange);
    REQUIRE(alice.login("alice", "alicepw", 1));
    alice.send_message(enter_order("BID1", 'B', 100, "AAPL", kHundredDollars));  // the token is new again
    const std::vector<std::string> frames = alice.take_frames();
    CHECK(frames[0] == login_accepted_golden(1));
    CHECK_EQ(sequenced_types(frames), "SA");
}

TEST_CASE(shutdown_paused_replay_does_not_claim_end_of_session) {
    TestExchange exchange;
    {
        RawSession bob(exchange);
        REQUIRE(bob.login("bob", "bobpw"));
        for (int i = 0; i < 10; ++i)
            bob.send_message(enter_order("ASK" + std::to_string(i), 'S', 10, "AAPL", kHundredDollars));
    }
    RawSession bob(exchange, 400);
    REQUIRE(bob.login("bob", "bobpw", 1));
    REQUIRE(bob.connection().is_replaying());
    // Leave exactly enough space for Z, but not the next stored report.
    auto& sink = bob.connection().sink();
    const auto padding = sink.capacity() - sink.view().size() - 3;
    REQUIRE(sink.prepare(padding) != nullptr);
    sink.commit(padding);
    const auto before = sink.view().size();
    bob.connection().end_session(exchange);
    CHECK(bob.connection().close_requested());
    CHECK_EQ(sink.view().size(), before);
}

// SoupBinTCP Sequenced Data packets carry no sequence number: the client
// numbers them by counting, so a gap in a live stream can
// never be detected. `fault user X drop_out n` is therefore a transport cut:
// the n messages are stored but not written, nothing after them is written,
// and the connection closes after the n-th. A client reconnecting with its
// own count + 1 receives every dropped message once, correctly numbered.
TEST_CASE(drop_out_is_a_transport_cut_recovered_from_the_clients_own_count) {
    TestExchange exchange;
    RecordingHandler handler;
    ClientLink<RecordingHandler> bob(exchange, handler);  // no cancel-on-disconnect
    REQUIRE(bob.login("bob", "bobpw", 1));                // 1: S

    REQUIRE(bob.client().enter_order(enter_order("ASK1", 'S', 10, "AAPL", kHundredDollars), exchange.now()));
    bob.pump();  // 2: A ASK1
    exchange.drop_next_outbound_messages(2, 2);
    REQUIRE(bob.client().enter_order(enter_order("ASK2", 'S', 10, "AAPL", kHundredDollars), exchange.now()));
    bob.pump();                                                        // 3: A ASK2, stored, not transmitted
    CHECK(bob.connection().state() == OuchConnectionState::LoggedIn);  // one drop left
    REQUIRE(bob.client().enter_order(enter_order("ASK3", 'S', 10, "AAPL", kHundredDollars), exchange.now()));
    bob.pump();  // 4: A ASK3, stored, not transmitted; the link is cut

    CHECK(bob.connection().close_reason() == OuchCloseReason::FaultDropOut);
    CHECK(find_accepted(handler, "ASK2") == nullptr);
    CHECK(find_accepted(handler, "ASK3") == nullptr);
    CHECK_EQ(bob.client().next_expected_sequence(), 3u);  // no message was mislabelled
    CHECK_EQ(exchange.user_state(2).statistics().outbound_messages_dropped_by_fault, 2u);

    // Documented recovery: reconnect asking for the client's next expected sequence.
    bob.drop_transport();
    REQUIRE(bob.login("bob", "bobpw", bob.client().next_expected_sequence()));
    const ReceivedMessage* ask2 = find_accepted(handler, "ASK2");
    const ReceivedMessage* ask3 = find_accepted(handler, "ASK3");
    REQUIRE(ask2 != nullptr);
    REQUIRE(ask3 != nullptr);
    CHECK_EQ(ask2->sequence, 3u);
    CHECK_EQ(ask3->sequence, 4u);
    CHECK_EQ(count_accepted(handler, "ASK1"), 1u);
    CHECK_EQ(count_accepted(handler, "ASK2"), 1u);
    CHECK_EQ(count_accepted(handler, "ASK3"), 1u);
    CHECK_EQ(bob.client().next_expected_sequence(), exchange.user_state(2).store().next_seq());
    CHECK(handler.sequence_mismatches.empty());
}
