#include "server/admin/admin_command.hpp"
#include "test/framework/test.hpp"

using namespace exsim;
using namespace exsim::server;

namespace {
AdminCommand ok(std::string_view line) {
    AdminCommand c;
    std::string err;
    const bool parsed = parse_admin(line, c, err);
    if (!parsed) testfw::report_failure(__FILE__, __LINE__, std::string(line) + " -> " + err);
    return c;
}
bool bad(std::string_view line) {
    AdminCommand c;
    std::string err;
    const bool parsed = parse_admin(line, c, err);
    return !parsed && !err.empty();
}
}  // namespace

TEST_CASE(server_admin, simple_commands) {
    CHECK(ok("help").op == AdminOp::Help);
    CHECK(ok("  STATUS \r\n").op == AdminOp::Status);
    CHECK(ok("shutdown").op == AdminOp::Shutdown);
    auto p = ok("phase AAPL pre_close");
    CHECK(p.op == AdminOp::Phase);
    CHECK(p.symbol == "AAPL");
    CHECK(p.phase == Phase::PreClose);
    CHECK(ok("phase * Continuous").symbol == "*");
    auto b = ok("book MSFT");
    CHECK(b.op == AdminOp::Book);
    CHECK_EQ(b.count, 5u);
    const auto deep_book = ok("book MSFT 20");
    CHECK_EQ(deep_book.count, 20u);
}

TEST_CASE(server_admin, rejects_bad_input) {
    CHECK(bad(""));
    CHECK(bad("frobnicate"));
    CHECK(bad("help me"));
    CHECK(bad("phase AAPL"));
    CHECK(bad("phase AAPL open"));
    CHECK(bad("book"));
    CHECK(bad("book AAPL 0"));
    CHECK(bad("book AAPL x"));
    CHECK(bad("fault"));
    CHECK(bad("fault md drop"));
    CHECK(bad("fault md drop 0"));
    CHECK(bad("fault md drop -1"));
    CHECK(bad("fault md reorder 1 0"));
    CHECK(bad("fault md rate drop=2000000"));
    CHECK(bad("fault md rate bogus=1"));
    CHECK(bad("fault md rate drop"));
    CHECK(bad("fault md explode 1"));
    CHECK(bad("fault user ALICE"));
    CHECK(bad("fault user ALICE reject"));
    CHECK(bad("fault user ALICE nuke"));
    CHECK(bad("bots maybe"));
}

TEST_CASE(server_admin, numeric_limits_and_complete_tokens) {
    const auto maximum_count = ok("fault md drop 4294967295");
    CHECK_EQ(maximum_count.count, UINT32_MAX);
    const auto maximum_seed = ok("fault md rate seed=18446744073709551615");
    CHECK_EQ(maximum_seed.rate.seed, UINT64_MAX);
    const auto full_rate = ok("fault md rate drop=1000000 dup=0 reorder=0");
    CHECK_EQ(full_rate.rate.drop_ppm, 1'000'000u);
    const auto no_user_delay = ok("fault user TraderA delay 0");
    CHECK_EQ(no_user_delay.delay, 0u);
    CHECK_EQ(no_user_delay.user, "TraderA");
    for (const auto invalid :
         {"fault md drop 4294967296", "fault md drop 1x", "fault md drop +1", "fault md rate seed=18446744073709551616",
          "fault md rate delay=0", "fault md rate drop=", "fault md rate =1", "fault md rate seed=1 seed=2",
          "shutdown now", "book AAPL 1 2"}) {
        CHECK(bad(invalid));
    }
}
