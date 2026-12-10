// Config files as operators write them: every key and spelling is parsed,
// and each mistake an operator can make is refused with a message that says
// what is wrong and on which line.

#include "common/price_text.hpp"
#include "md/itch_publisher.hpp"
#include "server/config.hpp"
#include "test/framework/test.hpp"

#include <cstdint>
#include <string>

using namespace exsim;
using namespace exsim::server;

namespace {
const char* kMinimal = R"(
[market_data]
port = 16000

[instrument AAPL]
tick_size = 0.01
min_price = 0.01
max_price = 1000
reference_price = 150.25

[user ALICE]
password = pw
session_id = 1
)";
}

TEST_CASE(rejects_invalid_profile_without_truncating) {
    const std::string prefix = R"(
[market_data]
protocol = mdp3
port = 19001
snapshot_port = 19002
instrument_port = 19003
replay_username = CME
replay_password = secret
)";
    const std::string instrument = R"(
[instrument ES]
cme_security_id = 800001
min_price = 1
max_price = 100
reference_price = 10
)";
    for (const auto extra : {"book_depth=11\n", "channel_id=32768\n", "market_segment_id=255\n",
                             "snapshot_port=19001\n", "max_payload=1399\n", "replay_password=\n"}) {
        ServerConfig config;
        std::string error;
        CHECK(!parse_config(prefix + extra + instrument, config, error));
    }
    for (const auto extra : {"cme_security_id=2147483647\n", "cme_security_id=0\n",
                             "cme_symbol=123456789012345678901\n", "tick_size=0.00001\n"}) {
        ServerConfig config;
        std::string error;
        CHECK(!parse_config(prefix + instrument + extra, config, error));
    }
    ServerConfig config;
    std::string error;
    CHECK(!parse_config(prefix + instrument + "[instrument NQ]\ncme_security_id=800001\n", config, error));
}

// OUCH 4.2 Price(4) is unsigned 32-bit: an OUCH user could not be told about a
// fill printed above 429,496.7295, so such an instrument is refused at load.
TEST_CASE(ouch_user_limits_max_price_to_the_ouch_price_field) {
    const std::string config_text =
        "[market_data]\nprotocol = mdp3\nport = 19001\nsnapshot_port = 19002\ninstrument_port = 19003\n"
        "replay_username = CME\nreplay_password = secret\n"
        "[instrument ES]\ncme_security_id = 800001\ntick_size = 1\nmin_price = 1\nmax_price = 600000\n"
        "reference_price = 150\n"
        "[user ALICE]\nprotocol = fix44\nsession_id = 1\n";
    ServerConfig config;
    std::string error;
    REQUIRE(parse_config(config_text, config, error));
    CHECK(!parse_config(config_text + "[user BOB]\nprotocol = ouch42\nsession_id = 2\n", config, error));
    CHECK(error.find("OUCH") != std::string::npos);
}

TEST_CASE(rejects_keys_of_the_other_market_data_protocol) {
    const std::string mdp =
        "[market_data]\nprotocol = mdp3\nport = 19001\nsnapshot_port = 19002\ninstrument_port = 19003\n"
        "replay_username = CME\nreplay_password = secret\nmarket_segment_id = 2\n";
    const std::string instrument_and_user =
        "[instrument ES]\ncme_security_id = 800001\nmin_price = 1\nmax_price = 100\nreference_price = 10\n"
        "[user ALICE]\nsession_id = 1\n";
    ServerConfig config;
    std::string error;
    REQUIRE(parse_config(mdp + instrument_and_user, config, error));
    for (const auto itch_key : {"retransmit_buffer = 16\n", "noii_interval_ms = 5\n"}) {
        CHECK(!parse_config(mdp + itch_key + instrument_and_user, config, error));
        CHECK(error.find("ignored by the selected protocol") != std::string::npos);
    }
    for (const auto mdp_key :
         {"channel_id = 7\n", "book_depth = 5\n", "snapshot_port = 19002\n", "replay_password = x\n"}) {
        CHECK(!parse_config(std::string(kMinimal) + "[market_data]\nport = 19001\n" + mdp_key, config, error));
        CHECK(error.find("ignored by the selected protocol") != std::string::npos);
    }
    CHECK(parse_config(
        std::string(kMinimal) + "[market_data]\nport = 19001\nretransmit_buffer = 16\nmarket_segment_id = 2\n", config,
        error));
}

TEST_CASE(current_schema_fixture_and_missing_credentials) {
    ServerConfig config;
    std::string error;
    REQUIRE(load_config("config/examples/cme.conf", config, error));
    REQUIRE_EQ(config.users.back().protocol, Protocol::Ilink3);
    CHECK_EQ(config.users.back().ilink_party_id, 1001u);
    CHECK_EQ(config.users.back().ilink_session, "AAA");
    auto text = std::string(kMinimal);
    const auto instrument = text.find("[instrument AAPL]\n") + std::string_view("[instrument AAPL]\n").size();
    text.insert(instrument, "cme_security_id=800001\n");
    text += "\n[user ILINK]\nprotocol=ilink3\nsession_id=2\n";
    CHECK(!parse_config(text, config, error));
    CHECK(error.find("iLink user requires") != std::string::npos);
}

TEST_CASE(prices) {
    Price p = 0;
    CHECK(parse_price("150.25", p));
    CHECK_EQ(p, 1'502'500);
    CHECK(parse_price("0.0001", p));
    CHECK_EQ(p, 1);
    CHECK(parse_price("7", p));
    CHECK_EQ(p, 70'000);
    CHECK(parse_price("-1.5", p));
    CHECK_EQ(p, -15'000);
    CHECK(parse_price(".5", p));
    CHECK_EQ(p, 5'000);
    CHECK(!parse_price("1.00001", p));
    CHECK(!parse_price("1.", p));
    CHECK(!parse_price("", p));
    CHECK(!parse_price("-", p));
    CHECK(!parse_price("1e3", p));
    CHECK(!parse_price("99999999999999999999", p));
    CHECK(!parse_price("922337203685478", p));  // * 10^4 overflows int64
    CHECK(format_price(1'502'500, 0) == "150.25");
    CHECK(format_price(70'000, 0) == "7");
    CHECK(format_price(1, 0) == "0.0001");
    CHECK(format_price(-15'000, 0) == "-1.5");
    CHECK(format_price(0, 0) == "0");
}

TEST_CASE(errors_carry_line_numbers) {
    auto error_of = [](const std::string& text) {
        ServerConfig cfg;
        std::string err;
        CHECK(!parse_config(text, cfg, err));
        return err;
    };
    CHECK(error_of("tick_size = 1\n").rfind("1: ", 0) == 0);
    CHECK(error_of("\n[bogus]\n").rfind("2: unknown section", 0) == 0);
    CHECK(error_of("[instrument X]\nfoo = 1\n").rfind("2: unknown key", 0) == 0);
    CHECK(error_of("[instrument X]\ntick_size = abc\n").rfind("2: invalid value", 0) == 0);
    CHECK(error_of("[instrument TOOLONGSYM]\n").rfind("1: ", 0) == 0);
    CHECK(error_of("[exchange\n").rfind("1: unterminated", 0) == 0);
}

TEST_CASE(semantic_validation) {
    auto fails = [](const std::string& extra) {
        ServerConfig cfg;
        std::string err;
        return !parse_config(std::string(kMinimal) + extra, cfg, err);
    };
    CHECK(fails("[user ALICE]\nsession_id = 2\n"));        // duplicate user
    CHECK(fails("[user BOB]\nsession_id = 1\n"));          // duplicate session
    CHECK(fails("[user BOB]\npassword = x\n"));            // missing session_id
    CHECK(fails("[user TOOLONGNAME]\nsession_id = 5\n"));  // OUCH username > 6
    CHECK(!fails("[user TOOLONGNAME]\nsession_id = 5\nprotocol = fix44\n"));
    CHECK(fails("[instrument AAPL]\n"));                       // duplicate instrument
    CHECK(fails("[instrument B]\nmin_price = 0.015\n"));       // off-tick band
    CHECK(fails("[instrument B]\nreference_price = 2000\n"));  // outside default band
    const auto error_of = [](const std::string& extra) {
        ServerConfig cfg;
        std::string err;
        CHECK(!parse_config(std::string(kMinimal) + extra, cfg, err));
        return err;
    };
    CHECK_EQ(error_of("[instrument B]\nmin_price = 10\nmax_price = 5\nreference_price = 7\n"),
             std::string("0: instrument B: need 0 < min_price <= max_price"));
    CHECK_EQ(error_of("[instrument B]\nlot_size = 100\nmax_order_qty = 10\n"),
             std::string("0: instrument B: max_order_qty < lot_size"));
    CHECK_EQ(error_of("[engine]\nmax_instruments = 1\n[instrument B]\n"),
             std::string("0: more instruments than engine.max_instruments"));
    CHECK_EQ(error_of("[user BOB]\nsession_id = 2\nstp = cancel_newest\n"),
             std::string("16: invalid value 'cancel_newest' for 'stp'"));
    {
        ServerConfig cfg;
        std::string err;
        CHECK(!parse_config("[user A]\nsession_id = 1\n", cfg, err));  // no instruments
    }
}

namespace {
ServerConfig parse_ok(const std::string& text) {
    ServerConfig cfg;
    std::string err;
    const bool ok = parse_config(text, cfg, err);
    if (!ok) testfw::report_failure(__FILE__, __LINE__, err);
    REQUIRE(ok);
    return cfg;
}

}  // namespace

TEST_CASE(trading_day_admin_socket_and_journal_keys) {
    ServerConfig cfg = parse_ok(std::string(kMinimal) + R"(
[exchange]
admin_socket = run/admin.sock
trading_day_start = 09:30
trading_day_end = 16:00:00.5

[journal]
path = /tmp/x.journal
on_failure = continue
flush_interval_ms = 0
)");
    CHECK_EQ(cfg.exchange.trading_day_start_ns, (9 * 3600 + 30 * 60) * 1'000'000'000ull);
    CHECK_EQ(cfg.exchange.trading_day_end_ns, 16 * 3600 * 1'000'000'000ull + 500'000'000ull);
    CHECK_EQ(cfg.exchange.admin_socket, "run/admin.sock");
    CHECK(parse_ok(kMinimal).exchange.admin_socket.empty());
    CHECK(cfg.journal_failure_policy == JournalFailurePolicy::Continue);
    CHECK_EQ(cfg.journal_flush_interval_ms, 0u);

    const auto fails = [](const std::string& extra) {
        ServerConfig parsed;
        std::string err;
        return !parse_config(std::string(kMinimal) + extra, parsed, err);
    };
    CHECK(fails("[exchange]\ntrading_day_start = 16:00\ntrading_day_end = 09:30\n"));
    {
        // A day that crosses midnight is rejected at startup with a message
        // that says so; the trading day must lie within one calendar day.
        ServerConfig parsed;
        std::string err;
        CHECK(!parse_config(std::string(kMinimal) + "[exchange]\ntrading_day_start = 22:00\ntrading_day_end = 02:00\n",
                            parsed, err));
        CHECK(err.find("cross midnight") != std::string::npos);
        CHECK(err.find("22:00:00") != std::string::npos);
    }
    CHECK(fails("[exchange]\ntrading_day_start = 10:00\ntrading_day_end = 10:00\n"));
    CHECK(fails("[exchange]\ntrading_day_end = 24:01\n"));
    CHECK(fails("[exchange]\ntrading_day_start = 9h\n"));
    CHECK(fails("[journal]\non_failure = retry\n"));
    CHECK(fails("[journal]\nflush_interval_ms = soon\n"));
}

// A comment starts at `#` or `;` only at the start of a line or after a space
// or tab, so both characters can appear inside a value.
TEST_CASE(comment_characters_inside_a_value_are_kept) {
    const ServerConfig cfg = parse_ok(std::string(kMinimal) +
                                      "[exchange]\nadmin_socket = run;1/s.sock\n"
                                      "[user BOB]\npassword = pa#ss\nsession_id = 2 ; second user\n"
                                      "[market_data]\nport = 36000 # comment\n");
    CHECK_EQ(cfg.exchange.admin_socket, "run;1/s.sock");
    CHECK_EQ(cfg.users[1].password, "pa#ss");
    CHECK_EQ(cfg.users[1].session_id, 2u);
    CHECK_EQ(cfg.market_data.port, 36000);
}

TEST_CASE(day_times_parse_and_format) {
    Timestamp ns = 0;
    CHECK(parse_day_time("00:00", ns));
    CHECK_EQ(ns, 0u);
    CHECK(parse_day_time("09:30:15", ns));
    CHECK_EQ(ns, (9 * 3600 + 30 * 60 + 15) * 1'000'000'000ull);
    CHECK(parse_day_time("23:59:59.999999999", ns));
    CHECK_EQ(ns, common::kNanosecondsPerDay - 1);
    CHECK(parse_day_time("24:00", ns));
    CHECK_EQ(ns, common::kNanosecondsPerDay);
    CHECK(!parse_day_time("24:00:01", ns));
    CHECK(!parse_day_time("12:60", ns));
    CHECK(!parse_day_time("12:00:60", ns));
    CHECK(!parse_day_time("12:00:00.1234567890", ns));
    CHECK(!parse_day_time("9:30", ns));
    CHECK(!parse_day_time("", ns));
    CHECK(format_day_time(0) == "00:00:00");
    CHECK(format_day_time(common::kNanosecondsPerDay) == "24:00:00");
    CHECK(format_day_time((9 * 3600 + 30 * 60) * 1'000'000'000ull + 250'000'000ull) == "09:30:00.25");
    CHECK(format_day_time(common::kNanosecondsPerDay - 1) == "23:59:59.999999999");
}

// A config with no user or no feed destination would start an exchange no one
// can trade on or watch. 0.0.0.0 stays legal for remote traders.
TEST_CASE(requires_a_user_and_a_feed_port) {
    ServerConfig cfg;
    std::string err;
    std::string text(kMinimal);
    CHECK(!parse_config(text.substr(0, text.find("[user ALICE]")), cfg, err));
    CHECK_EQ(err, "0: no [user] sections");
    CHECK(!parse_config(text + "[market_data]\nport = 0\n", cfg, err));
    CHECK_EQ(err, "0: market_data.port must be nonzero");
    CHECK(parse_config(text + "[exchange]\nbind_address = 0.0.0.0\n", cfg, err));
}

// The publisher needs room for its largest ITCH message in one packet, so the
// parser must reject anything the publisher would refuse.
TEST_CASE(max_payload_matches_the_publisher_minimum) {
    auto parses = [](std::uint32_t max_payload) {
        ServerConfig cfg;
        std::string err;
        return parse_config(
            std::string(kMinimal) + "[market_data]\nmax_payload = " + std::to_string(max_payload) + "\n", cfg, err);
    };
    CHECK(!parses(64));
    CHECK(!parses(static_cast<std::uint32_t>(md::kMinimumMaxPayload) - 1));
    CHECK(parses(static_cast<std::uint32_t>(md::kMinimumMaxPayload)));
    CHECK(parses(static_cast<std::uint32_t>(md::kMaximumMaxPayload)));
    CHECK(!parses(static_cast<std::uint32_t>(md::kMaximumMaxPayload) + 1));

    ServerConfig cfg;
    std::string err;
    REQUIRE(parse_config(std::string(kMinimal) + "[market_data]\nmax_payload = 72\n", cfg, err));
    md::PublisherConfig publisher_config;
    publisher_config.session = cfg.market_data.session;
    publisher_config.max_payload = cfg.market_data.max_payload;
    CHECK(md::validate_publisher_config(publisher_config) == md::PublishStatus::Ok);
}

// FIX usernames and passwords are at most 64 characters, the gateway's field size.
TEST_CASE(fix_credentials_must_fit_gateway_fields) {
    const std::string without_users = std::string(kMinimal).substr(0, std::string(kMinimal).find("[user"));
    for (const auto username_length : {64u, 65u}) {
        for (const auto password_length : {64u, 65u}) {
            ServerConfig config;
            std::string error;
            const std::string text = without_users + "[user " + std::string(username_length, 'U') +
                                     "]\nprotocol=fix44\nsession_id=1\npassword=" + std::string(password_length, 'P') +
                                     "\n";
            CHECK_EQ(parse_config(text, config, error), username_length == 64 && password_length == 64);
            if (username_length > 64 || password_length > 64) CHECK(error.find("FIX") != std::string::npos);
        }
    }
}

// Every spelling the parser accepts for a user's protocol, stp and
// cancel_on_disconnect and an instrument's initial_phase, in any case.
TEST_CASE(choice_keys_accept_every_spelling) {
    const auto user = [](const std::string& line) { return parse_ok(std::string(kMinimal) + line + "\n").users[0]; };
    CHECK(user("protocol = ouch42").protocol == Protocol::Ouch42);
    CHECK(user("protocol = OUCH").protocol == Protocol::Ouch42);
    CHECK(user("protocol = fix44").protocol == Protocol::Fix44);
    CHECK(user("protocol = fix").protocol == Protocol::Fix44);
    CHECK(user("stp = none").stp == StpMode::None);
    CHECK(user("stp = cancel_resting").stp == StpMode::CancelResting);
    CHECK(user("stp = Cancel_Aggressor").stp == StpMode::CancelAggressor);
    CHECK(user("stp = cancel_both").stp == StpMode::CancelBoth);
    for (const std::string text : {"true", "yes", "1", "ON"}) {
        CHECK(user("cancel_on_disconnect = " + text).cancel_on_disconnect);
    }
    for (const std::string text : {"false", "no", "0", "off"}) {
        CHECK(!user("cancel_on_disconnect = " + text).cancel_on_disconnect);
    }
    const auto phase = [](const std::string& value) {
        const ServerConfig cfg = parse_ok(std::string(kMinimal) + "[instrument B]\ninitial_phase = " + value + "\n");
        return cfg.instruments[1].initial_phase;
    };
    CHECK(phase("closed") == Phase::Closed);
    CHECK(phase("pre_open") == Phase::PreOpen);
    CHECK(phase("continuous") == Phase::Continuous);
    CHECK(phase("HALTED") == Phase::Halted);
    CHECK(phase("pre_close") == Phase::PreClose);
}

TEST_CASE(load_reports_a_missing_file) {
    ServerConfig config;
    std::string error;
    CHECK(!load_config("config/examples/missing.conf", config, error));
    CHECK_EQ(error, std::string("cannot open config/examples/missing.conf"));
}
