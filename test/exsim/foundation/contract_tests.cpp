#include <test/framework/test.hpp>
#include <engine/matching_engine.hpp>
#include <util/flat_hash_map.hpp>
#include <limits>
#include <memory>

TEST_CASE(foundation, zero_key_is_never_found) {
    exsim::util::FlatHashMap<int> map(8);
    CHECK(!map.contains(0));
    CHECK(map.insert(1, 7));
    CHECK(!map.contains(0));
    map.erase(1);
    CHECK(!map.contains(0));
}
TEST_CASE(foundation, bounded_events) {
    exsim::EventBuffer out(2);
    exsim::Event* const first = out.push(exsim::EventType::Fill, 3, 7);
    REQUIRE(first != nullptr);
    CHECK(first->type == exsim::EventType::Fill);
    CHECK_EQ(first->instrument, 3u);
    CHECK_EQ(first->ts, 7u);
    CHECK_EQ(first->fill.qty, 0u);
    CHECK(out.push(exsim::EventType::Rested, 0, 0) == first + 1);
    CHECK(out.push(exsim::EventType::Rested, 0, 0) == nullptr);
    CHECK_EQ(out.size(), 2u);
    CHECK_EQ(out.capacity(), 2u);
    CHECK_EQ(out.end() - out.begin(), 2);
    CHECK(!out.can_append(1));
    out.clear();
    CHECK_EQ(out.remaining(), out.capacity());
    CHECK(out.can_append(2));
    exsim::EventBuffer empty(0);
    CHECK(empty.push(exsim::EventType::Rested, 0, 0) == nullptr);
    CHECK_EQ(exsim::required_event_capacity({2, 10}), 28u);
    bool rejected = false;
    try {
        (void)exsim::required_event_capacity({65536, 10});
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    CHECK(rejected);
}
