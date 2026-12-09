// Admin command parsing: every command with its arguments, and the usage error
// an operator mistake gets.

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

TEST_CASE(simple_commands) {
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

TEST_CASE(rejects_bad_input) {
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
