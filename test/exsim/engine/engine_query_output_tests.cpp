// Engine queries (depth, level orders, order and instrument lookup) and the
// bounded EventBuffer the engine writes its output to.

#include "test/exsim/engine/engine_fixture.hpp"
#include "test/exsim/engine/live_orders.hpp"

#include <cstdio>
#include <limits>
#include <stdexcept>

using namespace engine_fixture;

TEST_CASE(depth_and_level_orders_in_priority_order_with_truncation) {
    EngineFixture fixture;
    fixture.apply(limit_order(kAliceSession, 1, Side::BUY, 90, 5));
    fixture.apply(limit_order(kAliceSession, 2, Side::BUY, 100, 6));
    fixture.apply(limit_order(kAliceSession, 3, Side::BUY, 80, 7));
    fixture.apply(limit_order(kBobSession, 1, Side::BUY, 100, 1));
    fixture.apply(limit_order(kBobSession, 2, Side::SELL, 130, 2));
    fixture.apply(limit_order(kBobSession, 3, Side::SELL, 120, 3));

    LevelInfo levels[3];
    REQUIRE_EQ(fixture.engine.depth(1, Side::BUY, levels, 3), std::size_t{3});
    CHECK_EQ(levels[0].price, Price{100});
    CHECK_EQ(levels[0].qty, std::uint64_t{7});
    CHECK_EQ(levels[0].order_count, 2u);
    CHECK_EQ(levels[1].price, Price{90});
    CHECK_EQ(levels[2].price, Price{80});
    REQUIRE_EQ(fixture.engine.depth(1, Side::BUY, levels, 2), std::size_t{2});
    CHECK_EQ(levels[1].price, Price{90});
    CHECK_EQ(fixture.engine.depth(1, Side::BUY, levels, 0), std::size_t{0});
    REQUIRE_EQ(fixture.engine.depth(1, Side::SELL, levels, 3), std::size_t{2});
    CHECK_EQ(levels[0].price, Price{120});
    CHECK_EQ(levels[1].price, Price{130});
    CHECK_EQ(fixture.engine.depth(2, Side::BUY, levels, 3), std::size_t{0});
    CHECK_EQ(fixture.engine.depth(0, Side::BUY, levels, 3), std::size_t{0});

    OrderId ids[2] = {0, 0};
    CHECK_EQ(exsim::testsupport::level_orders(fixture.engine, 1, Side::BUY, 100, ids, 2), std::size_t{2});
    CHECK_EQ(ids[0], OrderId{2});
    CHECK_EQ(ids[1], OrderId{4});
    CHECK_EQ(exsim::testsupport::level_orders(fixture.engine, 1, Side::BUY, 100, ids, 1), std::size_t{1});
    CHECK_EQ(exsim::testsupport::level_orders(fixture.engine, 1, Side::SELL, 100, ids, 2), std::size_t{0});
    CHECK_EQ(exsim::testsupport::level_orders(fixture.engine, 1, Side::BUY, 110, ids, 2),
             std::size_t{0});  // empty level
    CHECK_EQ(exsim::testsupport::level_orders(fixture.engine, 1, Side::BUY, 95, ids, 2), std::size_t{0});  // off grid
    CHECK_EQ(exsim::testsupport::level_orders(fixture.engine, 1, Side::BUY, 5000, ids, 2),
             std::size_t{0});  // out of band
    CHECK_EQ(exsim::testsupport::level_orders(fixture.engine, 1, Side::BUY, -10, ids, 2), std::size_t{0});
    CHECK_EQ(exsim::testsupport::level_orders(fixture.engine, 3, Side::BUY, 100, ids, 2), std::size_t{0});
    CHECK_EQ(exsim::testsupport::level_orders(fixture.engine, 0, Side::BUY, 100, ids, 2), std::size_t{0});
    CHECK_EQ(exsim::testsupport::level_orders(fixture.engine, 1, static_cast<Side>(2), 100, ids, 2), std::size_t{0});
    CHECK_EQ(exsim::testsupport::level_orders(fixture.engine, 1, Side::BUY, std::numeric_limits<Price>::max(), ids, 2),
             std::size_t{0});
    CHECK_EQ(exsim::testsupport::level_orders(fixture.engine, 1, Side::BUY, std::numeric_limits<Price>::min(), ids, 2),
             std::size_t{0});

    CHECK_EQ(*fixture.engine.best_bid(1), Price{100});
    CHECK_EQ(*fixture.engine.best_ask(1), Price{120});
    CHECK(!fixture.engine.best_bid(2).has_value());
    CHECK(!fixture.engine.best_ask(0).has_value());
    CHECK(!fixture.engine.last_trade_price(2).has_value());
}

TEST_CASE(find_order_by_order_id_and_by_session_token) {
    EngineFixture fixture(Phase::Continuous, 2);
    CHECK(testsupport::live_orders(fixture.engine).empty());
    fixture.apply(limit_order(kAliceSession, 1, Side::BUY, 100, 5, 2));   // 1
    fixture.apply(limit_order(kBobSession, 1, Side::SELL, 150, 5, 1));    // 2
    fixture.apply(limit_order(kAliceSession, 2, Side::SELL, 160, 5, 2));  // 3
    fixture.apply(ReplaceOrder{4, kAliceSession, 1, 9, 90, 5, false});    // 1 becomes 4 with token 9

    std::vector<OrderId> visited;
    for (const OrderInfo& order : testsupport::live_orders(fixture.engine)) visited.push_back(order.order_id);
    CHECK_EQ(visited, (std::vector<OrderId>{2, 3, 4}));

    const auto replaced = fixture.engine.find_order(OrderId{4});
    REQUIRE(replaced.has_value());
    CHECK_EQ(replaced->cl_ord_id, ClOrdId{9});
    CHECK_EQ(replaced->instrument, InstrumentId{2});
    CHECK_EQ(replaced->price, Price{90});
    CHECK(!fixture.engine.find_order(OrderId{1}).has_value());
    CHECK(!fixture.engine.find_order(OrderId{0}).has_value());
    CHECK(!fixture.engine.find_order(OrderId{999}).has_value());
    CHECK(!fixture.engine.find_order(kAliceSession, 1).has_value());
    CHECK(!fixture.engine.find_order(SessionId{0}, 9).has_value());
    CHECK(!fixture.engine.find_order(kAliceSession, 0).has_value());
    CHECK(!fixture.engine.find_order(kAliceSession, kMaxClOrdId + 1).has_value());
    CHECK_EQ(fixture.engine.find_order(kBobSession, 1)->order_id, OrderId{2});
    CHECK_EQ(fixture.engine.live_order_count(), std::size_t{3});
    check_book_invariants(fixture.engine);
}

TEST_CASE(find_instrument_by_symbol_after_many_instruments) {
    MatchingEngine engine(EngineConfig{41, 8});  // room for one more, so only the symbol can reject
    char symbol[16] = {};
    for (int i = 0; i < 40; ++i) {
        std::snprintf(symbol, sizeof(symbol), "S%02d", i);
        REQUIRE_EQ(engine.add_instrument(small_instrument_config(symbol)), static_cast<InstrumentId>(i + 1));
    }
    CHECK_EQ(engine.add_instrument(small_instrument_config("S07")), InstrumentId{0});  // symbol taken
    for (int i = 0; i < 40; ++i) {
        std::snprintf(symbol, sizeof(symbol), "S%02d", i);
        CHECK_EQ(engine.find_instrument(Symbol(symbol)), static_cast<InstrumentId>(i + 1));
    }
    CHECK_EQ(engine.find_instrument(Symbol("S40")), InstrumentId{0});
    CHECK_EQ(engine.find_instrument(Symbol("")), InstrumentId{0});

    // Eight NUL bytes are the symbol map's empty key: never listed, never found.
    InstrumentConfig nul_symbol_config = small_instrument_config("");
    nul_symbol_config.symbol.chars.fill('\0');
    CHECK_EQ(engine.add_instrument(nul_symbol_config), InstrumentId{0});
    CHECK_EQ(engine.find_instrument(nul_symbol_config.symbol), InstrumentId{0});
    CHECK_EQ(engine.instrument_count(), std::size_t{40});
    CHECK_EQ(engine.add_instrument(small_instrument_config("S40")), InstrumentId{41});
}

TEST_CASE(event_buffer_is_bounded) {
    EventBuffer out(2);
    Event* const first = out.push(EventType::Fill, 3, 7);
    REQUIRE(first != nullptr);
    CHECK(first->type == EventType::Fill);
    CHECK_EQ(first->instrument, 3u);
    CHECK_EQ(first->ts, 7u);
    CHECK_EQ(first->fill.qty, 0u);
    CHECK(out.push(EventType::Rested, 0, 0) == first + 1);
    CHECK(out.push(EventType::Rested, 0, 0) == nullptr);
    CHECK_EQ(out.size(), 2u);
    CHECK_EQ(out.capacity(), 2u);
    CHECK_EQ(out.end() - out.begin(), 2);
    CHECK(!out.can_append(1));
    out.clear();
    CHECK_EQ(out.remaining(), out.capacity());
    CHECK(out.can_append(2));
    EventBuffer empty(0);
    CHECK(empty.push(EventType::Rested, 0, 0) == nullptr);
    CHECK_EQ(required_event_capacity({2, 10}), 28u);
    bool rejected = false;
    try {
        (void)required_event_capacity({65536, 10});
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    CHECK(rejected);
}
