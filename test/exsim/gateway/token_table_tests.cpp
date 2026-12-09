// TokenTable: client order tokens interned in first-seen order, and the
// refusals a full table or a bad token get.

#include "gateway/token_table.hpp"
#include "test/framework/test.hpp"

#include <random>
#include <string>
#include <unordered_map>

using exsim::gateway::TokenTable;
using Status = TokenTable::InternStatus;

TEST_CASE(interns_in_first_seen_order) {
    TokenTable t(8);
    auto a = t.intern("ORDER0000001  ");
    auto b = t.intern("ORDER0000002  ");
    CHECK(a.status == Status::Inserted);
    CHECK(b.status == Status::Inserted);
    CHECK_EQ(a.id, 1u);
    CHECK_EQ(b.id, 2u);
    auto again = t.intern("ORDER0000001  ");
    CHECK(again.status == Status::Existing);
    CHECK_EQ(again.id, 1u);
    CHECK_EQ(t.size(), 2u);
    CHECK(t.token(1) == "ORDER0000001  ");
    CHECK(t.token(2) == "ORDER0000002  ");
    CHECK(t.token(3).empty());
    CHECK(t.token(0).empty());
}

TEST_CASE(rejects_invalid_and_full) {
    TokenTable t(2);
    CHECK(t.intern("").status == Status::Invalid);
    CHECK(t.intern(std::string(21, 'x')).status == Status::Invalid);
    CHECK(t.intern(std::string(20, 'x')).status == Status::Inserted);
    CHECK(t.intern("b").status == Status::Inserted);
    auto full = t.intern("c");
    CHECK(full.status == Status::Full);
    CHECK_EQ(full.id, 0u);
    CHECK(t.intern("b").status == Status::Existing);  // lookups still work when full
    CHECK_EQ(t.find(""), 0u);
}
