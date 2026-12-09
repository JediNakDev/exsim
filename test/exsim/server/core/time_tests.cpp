// ExchangeCore time handling: strictly increasing command timestamps whatever
// the clock does, a monotonic now(), the trading-day window and the
// end-of-day shutdown the timer triggers.

#include "test/exsim/server/core/core_test_support.hpp"

#include <string>
#include <vector>

using namespace exsim;
using namespace exsim::server;
using namespace exsim::server::core_test;

namespace {

constexpr InstrumentId kAapl = 1;
constexpr Timestamp kHour = 3600 * kSecond;
constexpr Timestamp kDayStart = 9 * kHour + 30 * 60 * kSecond;  // 09:30
constexpr Timestamp kDayEnd = 16 * kHour;                       // 16:00

const char* const kTradingDay = R"(
[exchange]
trading_day_start = 09:30
trading_day_end = 16:00
)";

}  // namespace

TEST_CASE(server_core_time, admin_phase_outside_the_trading_day_reports_the_reason) {
    RecordingHarness h(parse_test_config(kTradingDay));
    h.clock.day = kDayStart - kSecond;
    std::string reply;
    CoreAdmin(h.core).execute_line("phase AAPL halted", reply);
    CHECK_EQ(reply, std::string("ERR phase not applied: outside trading day\n"));
    CHECK(h.core.engine().phase(kAapl) == Phase::Continuous);
}

TEST_CASE(server_core_time, timer_at_the_day_end_closes_everything_inside_the_day) {
    RecordingHarness h(parse_test_config(kTradingDay));
    h.clock.day = kDayStart + kSecond;
    REQUIRE_EQ(h.core.submit(limit_order(1, 1, kAapl, Side::BUY, 1'000'000, 10)), SubmitResult::Applied);
    h.core.timer(kDayEnd - 1);
    CHECK(!h.core.shutdown_requested());

    h.clock.day = kDayEnd + 5 * kSecond;
    h.core.timer(kDayEnd + 5 * kSecond);
    CHECK(h.core.shutdown_requested());
    const auto closing = h.recorder.batch(h.recorder.batch_count() - 1);
    std::size_t phase_changes = 0;
    for (const Event& event : closing) {
        CHECK_EQ(event.ts, kDayEnd - 1);  // clamped to the last nanosecond of the day
        phase_changes += event.type == EventType::PhaseChanged ? 1 : 0;
    }
    CHECK_EQ(phase_changes, 2u);
    CHECK(h.core.engine().phase(kAapl) == Phase::Closed);
    CHECK(h.core.engine().phase(2) == Phase::Closed);
    CHECK_EQ(h.recorder.sessions_shutdown_calls, 1u);
    CHECK_EQ(h.recorder.market_data_shutdown_calls, 1u);

    // Idempotent; later commands are refused as after shutdown, which wins
    // over the trading-day check.
    h.core.timer(kDayEnd + 6 * kSecond);
    CHECK_EQ(h.recorder.sessions_shutdown_calls, 1u);
    CHECK_EQ(h.core.submit(limit_order(1, 2, kAapl, Side::BUY, 1'000'000, 10)), SubmitResult::ExchangeShutDown);
    CHECK_EQ(h.core.counters().commands_after_shutdown, 1u);
}

TEST_CASE(server_core_time, submit_after_admin_shutdown_is_refused_and_not_journaled) {
    RecordingHarness h(parse_test_config());
    h.clock.day = kDayStart + kSecond;
    REQUIRE_EQ(h.core.submit(limit_order(1, 1, kAapl, Side::BUY, 1'000'000, 10)), SubmitResult::Applied);
    h.core.shutdown();
    REQUIRE(h.core.shutdown_requested());
    const std::size_t batches_before = h.recorder.batch_count();
    h.clock.day += kSecond;
    CHECK_EQ(h.core.submit(limit_order(1, 2, kAapl, Side::BUY, 1'000'000, 10)), SubmitResult::ExchangeShutDown);
    CHECK_EQ(h.recorder.batch_count(), batches_before);
    CHECK_EQ(h.core.counters().commands_after_shutdown, 1u);
    CHECK_EQ(server::to_string(SubmitResult::ExchangeShutDown), std::string_view("exchange shut down"));
}
