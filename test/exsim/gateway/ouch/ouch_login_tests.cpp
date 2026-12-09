// SoupBinTCP login, logout and session-control behaviour of OuchConnection.

#include "ouch_test_harness.hpp"

using namespace exsim;
using namespace exsim::gateway::ouch;
using namespace exsim::gateway::ouch::testing;

namespace {

std::string login_accepted_golden(std::uint64_t sequence) {
    return Golden().alpha("EXSIM", 10).numeric(sequence, 20).soup('A');
}

std::string system_event_golden(Timestamp timestamp, char event) {
    return Golden().byte('S').u64(timestamp).byte(event).soup('S');
}

std::string login_rejected_golden(char reason) { return Golden().byte(reason).soup('J'); }

}  // namespace

TEST_CASE(gateway_ouch_login, accepted_login_writes_golden_login_accepted_then_start_of_day) {
    TestExchange exchange;
    RawSession session(exchange);
    REQUIRE(session.login("alice", "alicepw"));
    const std::vector<std::string> frames = session.take_frames();
    REQUIRE_EQ(frames.size(), 2u);
    CHECK(frames[0] == login_accepted_golden(1));
    CHECK(frames[1] == system_event_golden(kNineThirty, 'S'));
    CHECK(exchange.is_bound(1));
    CHECK(exchange.user_state(1).has_attached_connection());
    CHECK(exchange.user_state(1).start_of_day_sent());
    CHECK_EQ(session.connection().next_sequence_to_send(), 2u);
    CHECK(!session.connection().is_replaying());
}

TEST_CASE(gateway_ouch_login, second_concurrent_login_is_rejected_session_not_available) {
    TestExchange exchange;
    RawSession first(exchange);
    REQUIRE(first.login("alice", "alicepw"));
    first.take_frames();
    RawSession second(exchange);
    CHECK(!second.login("alice", "alicepw"));
    CHECK(second.take_frames().front() == login_rejected_golden('S'));
    // The first connection is untouched and still owns the session.
    CHECK(first.connection().state() == OuchConnectionState::LoggedIn);
    CHECK(exchange.is_bound(1));
    CHECK(exchange.user_state(1).attached_connection() == &first.connection());
    second.disconnect();
    CHECK(exchange.is_bound(1));
    CHECK_EQ(exchange.unbind_count(), 0u);
}

TEST_CASE(gateway_ouch_login, requested_session_must_match_the_current_session) {
    TestExchange exchange;
    {
        RawSession mismatched(exchange);
        CHECK(!mismatched.login("alice", "alicepw", 0, "OTHER"));
        CHECK(mismatched.take_frames().front() == login_rejected_golden('S'));
        CHECK(!exchange.is_bound(1));
    }
    {
        RawSession named(exchange);
        CHECK(named.login("alice", "alicepw", 0, "EXSIM"));
    }
    RawSession blank(exchange);
    CHECK(blank.login("alice", "alicepw", 0, ""));
}

TEST_CASE(gateway_ouch_login, session_settings_come_from_the_exchange_section) {
    server::ExchangeSection exchange_section;
    exchange_section.soup_session = "DAY1";
    exchange_section.heartbeat_interval_ms = 250;
    const OuchSessionSettings settings = OuchSessionSettings::from(exchange_section, 5000);
    CHECK(std::string_view(settings.soup_session.data(), 10) == "DAY1      ");
    CHECK_EQ(settings.server_heartbeat_interval_ns, Timestamp{250'000'000});
    CHECK_EQ(settings.client_idle_timeout_ns, Timestamp{5'000'000'000});

    server::EngineSection engine_section;
    engine_section.max_tokens_per_session = 77;
    engine_section.store_messages_per_session = 320;
    engine_section.store_bytes_per_session = 9000;
    const OuchUserStateLimits limits = OuchUserStateLimits::from(engine_section);
    CHECK_EQ(limits.max_tokens, 77u);
    CHECK_EQ(limits.store_messages, 320u);
    CHECK_EQ(limits.store_bytes, 9000u);
    CHECK_EQ(limits.store_reserve_messages, 20u);
}

TEST_CASE(gateway_ouch_login, login_request_golden_bytes_are_accepted) {
    TestExchange exchange;
    RawSession session(exchange);
    // Independent byte layout: username(6) password(10) session(10) sequence(20).
    session.send(Golden().alpha("alice", 6).alpha("alicepw", 10).alpha("", 10).numeric(0, 20).soup('L'));
    CHECK(session.connection().state() == OuchConnectionState::LoggedIn);
    CHECK(session.take_frames().front() == login_accepted_golden(1));
}
