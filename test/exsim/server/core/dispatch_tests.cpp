// ExchangeCore dispatch: each distinct session of a batch exactly once, in
// first-appearance order, with exactly its own events, before market data
// (on_events + flush per batch). A market data failure stops the feed and
// shows in `status`.

#include "md/itch_publisher.hpp"
#include "server/runtime/gateway_sessions.hpp"
#include "test/exsim/server/core/core_test_support.hpp"

#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

using namespace exsim;
using namespace exsim::server;
using namespace exsim::server::core_test;

namespace {

constexpr InstrumentId kAapl = 1;
constexpr InstrumentId kMsft = 2;

struct DiscardingPacketSink {
    void operator()(std::span<const char>) const noexcept {}
};

// The real ITCH publisher as MarketData: on_events and on_timer return its
// md::PublishStatus (the core ignores it), and state()/stop_reason() are exposed.
// Its packets go nowhere, so no send fails.
struct PublisherMarketData {
    explicit PublisherMarketData(Recorder&) : publisher(md::PublisherConfig{}, DiscardingPacketSink{}) {}

    md::PublishStatus on_events(std::span<const Event> batch) { return publisher.on_events(batch); }
    void flush() { publisher.flush(); }
    md::PublishStatus on_timer(Timestamp now) { return publisher.poll_heartbeat(now); }
    [[nodiscard]] md::PublisherState state() const noexcept { return publisher.state(); }
    [[nodiscard]] md::PublishStatus stop_reason() const noexcept { return publisher.stop_reason(); }
    [[nodiscard]] std::uint64_t send_failure_count() const noexcept { return 0; }

    md::MarketDataPublisher<DiscardingPacketSink> publisher;
};

static_assert(MarketDataPublisherState<PublisherMarketData>);

// The events of `batch` that concern `session`, in batch order, a Fill
// between two of its own orders once.
std::vector<Event> events_of_session(std::span<const Event> batch, SessionId session) {
    std::vector<Event> events;
    for (const Event& event : batch) {
        bool concerns_session = false;
        visit_event_sessions(event, [&](SessionId event_session) { concerns_session |= event_session == session; });
        if (concerns_session) events.push_back(event);
    }
    return events;
}

bool same_events(const std::vector<Event>& left, const std::vector<Event>& right) {
    return left.size() == right.size() &&
           (left.empty() || std::memcmp(left.data(), right.data(), left.size() * sizeof(Event)) == 0);
}

// Every session call of batch `index` was given exactly its session's events.
bool calls_got_exactly_their_events(const Recorder& recorder, std::size_t index) {
    for (const SessionCall& call : recorder.session_calls) {
        if (call.batch_number != index) continue;
        if (!same_events(call.events, events_of_session(recorder.batch(index), call.session))) return false;
    }
    return true;
}

// A gateway stand-in for GatewaySessions: one recording user per
// configured user of `protocol`.
template <Protocol protocol>
struct RecordingGateway {
    struct User {
        SessionId session = 0;
        std::vector<Event> events;
        std::size_t dispatch_calls = 0;

        [[nodiscard]] SessionId session_id() const noexcept { return session; }
        template <class Events, class Core>
        void on_events(const Events& session_events, Core&) {
            ++dispatch_calls;
            events.insert(events.end(), session_events.begin(), session_events.end());
        }
    };
    struct UserDirectory {
        std::vector<std::unique_ptr<User>> user_list;
        [[nodiscard]] std::span<const std::unique_ptr<User>> users() const noexcept { return user_list; }
        [[nodiscard]] User* find(SessionId session) const noexcept {
            for (const auto& user : user_list) {
                if (user->session == session) return user.get();
            }
            return nullptr;
        }
    };

    static std::unique_ptr<UserDirectory> make_user_directory(const ServerConfig& config) {
        auto directory = std::make_unique<UserDirectory>();
        for (const UserConfig& user : config.users) {
            if (user.protocol != protocol) continue;
            directory->user_list.push_back(std::make_unique<User>());
            directory->user_list.back()->session = user.session_id;
        }
        return directory;
    }
    template <class Core>
    static void on_shutdown(UserDirectory&, Timestamp, Core&) noexcept {}
};

using OuchRecordingGateway = RecordingGateway<Protocol::Ouch42>;
using FixRecordingGateway = RecordingGateway<Protocol::Fix44>;
using TwoGatewaySessions = runtime::GatewaySessions<OuchRecordingGateway, FixRecordingGateway>;

}  // namespace

TEST_CASE(sweep_across_three_sessions_dispatches_each_once) {
    RecordingHarness h(parse_test_config());
    REQUIRE_EQ(h.core.submit(limit_order(1, 1, kAapl, Side::SELL, 1'500'000, 60)), SubmitResult::Applied);
    REQUIRE_EQ(h.core.submit(limit_order(3, 1, kAapl, Side::SELL, 1'500'100, 50)), SubmitResult::Applied);
    REQUIRE_EQ(h.core.submit(limit_order(1, 2, kAapl, Side::SELL, 1'500'100, 10)), SubmitResult::Applied);
    REQUIRE_EQ(h.core.submit(limit_order(2, 1, kAapl, Side::BUY, 1'500'100, 200)), SubmitResult::Applied);
    const std::size_t sweep = h.recorder.batch_count() - 1;
    std::size_t fills = 0;
    for (const Event& e : h.recorder.batch(sweep)) fills += e.type == EventType::Fill ? 1 : 0;
    CHECK_EQ(fills, 3u);  // ALICE, CAROL, ALICE again: ALICE still dispatched once
    CHECK(h.recorder.sessions_of_batch(sweep) == (std::vector<SessionId>{2, 1, 3}));
    CHECK(calls_got_exactly_their_events(h.recorder, sweep));
}

TEST_CASE(empty_batch_is_not_dispatched) {
    RecordingHarness h(parse_test_config());
    SetPhase same{};
    same.instrument = kAapl;
    same.phase = Phase::Continuous;  // already continuous: no events
    CHECK_EQ(h.core.submit(Command{same}), SubmitResult::Applied);
    CHECK_EQ(h.recorder.batch_count(), 0u);
    CHECK_EQ(h.recorder.flushes, 0u);
    CHECK(h.recorder.session_calls.empty());
    CHECK_EQ(h.core.counters().commands_applied, 1u);
}

TEST_CASE(rejection_reaches_requesting_session) {
    RecordingHarness h(parse_test_config());
    CancelOrder unknown{};
    unknown.session = 2;
    unknown.orig_cl_ord_id = 42;
    unknown.cl_ord_id = 43;
    CHECK_EQ(h.core.submit(Command{unknown}), SubmitResult::Applied);
    REQUIRE_EQ(h.recorder.batch_count(), 1u);
    CHECK(h.recorder.batch(0)[0].type == EventType::Rejected);
    CHECK(h.recorder.sessions_of_batch(0) == std::vector<SessionId>{2});
    // A SetPhase rejection carries session 0: market data only.
    SetPhase bad{};
    bad.instrument = 9;
    bad.phase = Phase::Halted;
    CHECK_EQ(h.core.submit(Command{bad}), SubmitResult::Applied);
    REQUIRE_EQ(h.recorder.batch_count(), 2u);
    CHECK(h.recorder.sessions_of_batch(1).empty());
}

TEST_CASE(output_capacity_failure_applies_nothing_and_core_recovers) {
    ServerConfig config = parse_test_config();
    config.journal_path = temp_journal_path("capacity");
    RecordingHarness h(config, CoreOptions{4});
    const std::size_t capacity = h.core.event_buffer_capacity();
    REQUIRE(capacity >= 4u);
    REQUIRE(capacity < 64u);
    // Engines may use different proven preflight bounds. Reach the tiny
    // buffer's limit without baking one engine's headroom into this core test.
    ClOrdId refused_token = 0;
    for (ClOrdId token = 1; token <= capacity + 1; ++token) {
        const auto live_before = h.core.engine().live_order_count();
        const auto batches_before = h.recorder.batch_count();
        const auto journaled_before = h.core.counters().journal_records;
        const auto timestamp_before = h.core.last_command_timestamp();
        h.clock.day += kSecond;
        const auto result =
            h.core.submit(limit_order(1, token, kAapl, Side::BUY, 1'000'000 + static_cast<Price>(token) * 100, 1));
        if (result == SubmitResult::Applied) continue;
        REQUIRE_EQ(result, SubmitResult::OutputCapacityExceeded);
        CHECK_EQ(h.core.engine().live_order_count(), live_before);
        CHECK_EQ(h.recorder.batch_count(), batches_before);
        CHECK_EQ(h.core.counters().journal_records, journaled_before);
        CHECK_EQ(h.core.last_command_timestamp(), timestamp_before);
        refused_token = token;
        break;
    }
    REQUIRE(refused_token > 1);
    CHECK_EQ(h.core.counters().output_capacity_failures, 1u);

    // A cancel needs one slot; afterwards the refused order fits and gets
    // the next OrderId: the failed attempt consumed nothing.
    CancelOrder cancel{};
    cancel.session = 1;
    cancel.orig_cl_ord_id = refused_token - 1;
    REQUIRE_EQ(h.core.submit(Command{cancel}), SubmitResult::Applied);
    REQUIRE_EQ(h.core.submit(limit_order(1, refused_token, kAapl, Side::BUY,
                                         1'000'000 + static_cast<Price>(refused_token) * 100, 1)),
               SubmitResult::Applied);
    const auto batch = h.recorder.batch(h.recorder.batch_count() - 1);
    REQUIRE(batch[0].type == EventType::Accepted);
    CHECK_EQ(batch[0].accepted.order_id, static_cast<OrderId>(refused_token));
    ::unlink(config.journal_path.c_str());
}

TEST_CASE(two_leg_fill_reaches_aggressor_then_resting_session_once) {
    RecordingHarness h(parse_test_config());
    REQUIRE_EQ(h.core.submit(limit_order(1, 1, kAapl, Side::SELL, 1'500'000, 100)), SubmitResult::Applied);
    REQUIRE_EQ(h.recorder.batch_count(), 1u);
    CHECK(h.recorder.sessions_of_batch(0) == std::vector<SessionId>{1});

    REQUIRE_EQ(h.core.submit(limit_order(2, 1, kAapl, Side::BUY, 1'500'000, 40)), SubmitResult::Applied);
    REQUIRE_EQ(h.recorder.batch_count(), 2u);
    const auto batch = h.recorder.batch(1);
    REQUIRE_EQ(batch.size(), 2u);
    CHECK(batch[0].type == EventType::Accepted);
    CHECK(batch[1].type == EventType::Fill);
    CHECK(h.recorder.sessions_of_batch(1) == (std::vector<SessionId>{2, 1}));
    CHECK(calls_got_exactly_their_events(h.recorder, 1));
    CHECK_EQ(h.recorder.flushes, 2u);
    CHECK_EQ(h.core.counters().session_dispatches, 3u);
}

// A publisher failure stops the feed, and `status` shows the publisher state
// and the reason it stopped.
TEST_CASE(market_data_publisher_failures_are_visible) {
    HarnessWith<PublisherMarketData> h(parse_test_config());
    md::MarketDataPublisher<DiscardingPacketSink>& publisher = h.market_data.publisher;
    REQUIRE(publisher.add_instrument(kAapl, *h.core.instrument(kAapl)) == md::PublishStatus::Ok);  // MSFT left out
    REQUIRE(publisher.start_session(h.clock.day) == md::PublishStatus::Ok);

    REQUIRE_EQ(h.core.submit(limit_order(1, 1, kAapl, Side::BUY, 1'000'000, 10)), SubmitResult::Applied);
    std::string reply = h.admin("status");
    CHECK(contains(reply, "md state=live stop_reason=none send_failures=0\n"));

    // An event for an instrument the publisher does not know stops the feed.
    REQUIRE_EQ(h.core.submit(limit_order(1, 2, kMsft, Side::BUY, 1'000'000, 10)), SubmitResult::Applied);
    CHECK(publisher.state() == md::PublisherState::Stopped);

    // Matching goes on; the stop reason stays the first failure.
    REQUIRE_EQ(h.core.submit(limit_order(1, 3, kAapl, Side::BUY, 1'000'000, 10)), SubmitResult::Applied);
    h.clock.day += kSecond;
    h.core.timer(h.clock.day);
    reply = h.admin("status");
    CHECK(contains(reply, "md state=stopped stop_reason=unknown_instrument send_failures=0\n"));
}
