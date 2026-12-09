// Identifiers, instruments, the phases that accept new orders, the order of
// NewOrder validation and the engine configuration bounds.

#include <test/exsim/engine/engine_fixture.hpp>

#include <limits>
#include <stdexcept>

using namespace engine_fixture;

namespace {

void check_new_order_rejection(const EngineFixture& fixture, const NewOrder& command, RejectReason reason) {
    const Event& event = fixture.only_event();
    REQUIRE_EQ(event.type, EventType::Rejected);
    CHECK_EQ(event.instrument, command.instrument);
    CHECK_EQ(event.ts, command.ts);
    CHECK_EQ(event.rejected.cmd, CommandType::NewOrder);
    CHECK_EQ(event.rejected.reason, reason);
    CHECK_EQ(event.rejected.session, command.session);
    CHECK_EQ(event.rejected.cl_ord_id, command.cl_ord_id);
    CHECK_EQ(event.rejected.orig_cl_ord_id, ClOrdId{0});
    CHECK_EQ(event.rejected.order_id, OrderId{0});
}

}  // namespace

TEST_CASE(engine_validation, quantity_rules_with_lot_size) {
    EngineFixture fixture;
    InstrumentConfig lots = small_instrument_config("LOTS");
    lots.lot_size = 5;
    lots.max_order_qty = 50;
    const InstrumentId lots_id = fixture.engine.add_instrument(lots);
    REQUIRE_EQ(lots_id, InstrumentId{2});
    ClOrdId token = 1;
    for (Quantity invalid_qty :
         {Quantity{0}, Quantity{3}, Quantity{51}, Quantity{55}, std::numeric_limits<Quantity>::max()}) {
        NewOrder command = limit_order(kAliceSession, token++, Side::BUY, 100, invalid_qty, lots_id);
        fixture.apply(command);
        check_new_order_rejection(fixture, command, RejectReason::InvalidQuantity);
    }
    for (Quantity valid_qty : {Quantity{5}, Quantity{50}}) {
        fixture.apply(limit_order(kAliceSession, token++, Side::BUY, 100, valid_qty, lots_id));
        CHECK_EQ(fixture.events[1].type, EventType::Rested);
    }
}

TEST_CASE(engine_instruments, add_instrument_rejects_each_invalid_rule) {
    MatchingEngine engine(EngineConfig{8, 8});
    const InstrumentConfig valid = small_instrument_config("VALID");
    auto variant = [&](auto mutate) {
        InstrumentConfig config = valid;
        config.symbol = Symbol("OTHER");
        mutate(config);
        return config;
    };
    const InstrumentConfig invalid_configs[] = {
        variant([](InstrumentConfig& c) { c.tick_size = 0; }),
        variant([](InstrumentConfig& c) { c.tick_size = -10; }),
        variant([](InstrumentConfig& c) { c.lot_size = 0; }),
        variant([](InstrumentConfig& c) { c.max_order_qty = 0; }),
        variant([](InstrumentConfig& c) {
            c.lot_size = 10;
            c.max_order_qty = 9;
        }),
        variant([](InstrumentConfig& c) { c.min_price = 0; }),
        variant([](InstrumentConfig& c) { c.min_price = -10; }),
        variant([](InstrumentConfig& c) { c.max_price = 0; }),
        variant([](InstrumentConfig& c) {
            c.min_price = 200;
            c.max_price = 100;
        }),
        variant([](InstrumentConfig& c) { c.min_price = 15; }),
        variant([](InstrumentConfig& c) { c.max_price = 205; }),
        variant([](InstrumentConfig& c) { c.reference_price = 0; }),
        variant([](InstrumentConfig& c) { c.reference_price = 210; }),
        variant([](InstrumentConfig& c) { c.reference_price = 105; }),
        variant([](InstrumentConfig& c) { c.initial_phase = static_cast<Phase>(5); }),
        // Price ladders are capped at 2^24 ticks per side.
        variant([](InstrumentConfig& c) {
            c.tick_size = 1;
            c.min_price = 1;
            c.max_price = (1 << 24) + 1;
            c.reference_price = 1;
        }),
    };
    for (const InstrumentConfig& config : invalid_configs) {
        CHECK_EQ(engine.add_instrument(config), InstrumentId{0});
    }
    CHECK_EQ(engine.instrument_count(), std::size_t{0});

    REQUIRE_EQ(engine.add_instrument(valid), InstrumentId{1});
    CHECK_EQ(engine.add_instrument(valid), InstrumentId{0});  // duplicate symbol
    const InstrumentConfig second_instrument = variant([](InstrumentConfig& c) { c.reference_price = 200; });
    CHECK_EQ(engine.add_instrument(second_instrument), InstrumentId{2});
    CHECK_EQ(engine.instrument_count(), std::size_t{2});
    CHECK_EQ(engine.find_instrument(Symbol("VALID")), InstrumentId{1});
    CHECK_EQ(engine.find_instrument(Symbol("OTHER")), InstrumentId{2});
    CHECK_EQ(engine.find_instrument(Symbol("NONE")), InstrumentId{0});
    REQUIRE(engine.instrument(1) != nullptr);
    CHECK_EQ(engine.instrument(1)->reference_price, Price{100});
    CHECK(engine.instrument(0) == nullptr);
    CHECK(engine.instrument(3) == nullptr);
}

TEST_CASE(engine_instruments, max_instruments_limit_and_initial_phase) {
    MatchingEngine engine(EngineConfig{2, 8});
    CHECK_EQ(engine.add_instrument(small_instrument_config("A", Phase::PreOpen)), InstrumentId{1});
    CHECK_EQ(engine.add_instrument(small_instrument_config("B", Phase::Halted)), InstrumentId{2});
    CHECK_EQ(engine.add_instrument(small_instrument_config("C")), InstrumentId{0});
    CHECK_EQ(engine.phase(1), Phase::PreOpen);
    CHECK_EQ(engine.phase(2), Phase::Halted);
    CHECK_EQ(engine.phase(3), Phase::Closed);  // unknown instrument reads as Closed
    CHECK(!engine.last_trade_price(1).has_value());
}

TEST_CASE(engine_admission, post_only_cross_beats_capacity) {
    EngineFixture fixture(Phase::Continuous, 1, EngineConfig{4, 1});
    fixture.rest(limit_order(kAliceSession, 1, Side::SELL, 100, 10));
    NewOrder crossing = limit_order(kBobSession, 1, Side::BUY, 100, 10);
    crossing.post_only = true;
    fixture.apply(crossing);
    check_new_order_rejection(fixture, crossing, RejectReason::PostOnlyWouldCross);
    NewOrder passive = limit_order(kBobSession, 2, Side::BUY, 90, 10);
    fixture.apply(passive);
    check_new_order_rejection(fixture, passive, RejectReason::CapacityExceeded);
}

// The level check runs before matching, so a full-size order must fit a level.
TEST_CASE(engine_instrument, refuses_an_order_cap_above_max_level_qty) {
    MatchingEngine engine(EngineConfig{4, 64, 100});
    InstrumentConfig config = small_instrument_config("WIDE");
    config.max_order_qty = 101;
    CHECK_EQ(engine.add_instrument(config), InstrumentId{0});
    config.max_order_qty = 100;
    CHECK_EQ(engine.add_instrument(config), InstrumentId{1});
}

// A feed that publishes level totals in a narrow field sets max_level_qty; an
// order that would rest past it is refused instead of reaching the feed.
TEST_CASE(engine_capacity, rejects_an_order_that_would_rest_past_max_level_qty) {
    EngineFixture fixture(Phase::Continuous, 1, EngineConfig{4, 64, 1000});
    auto check_replace_rejected = [&](ClOrdId token, ClOrdId orig, OrderId order_id) {
        const Event& event = fixture.only_event();
        REQUIRE_EQ(event.type, EventType::Rejected);
        CHECK_EQ(event.rejected.cmd, CommandType::Replace);
        CHECK_EQ(event.rejected.reason, RejectReason::CapacityExceeded);
        CHECK_EQ(event.rejected.session, kAliceSession);
        CHECK_EQ(event.rejected.cl_ord_id, token);
        CHECK_EQ(event.rejected.orig_cl_ord_id, orig);
        CHECK_EQ(event.rejected.order_id, order_id);
        CHECK_EQ(event.instrument, InstrumentId{1});
    };
    fixture.rest(limit_order(kAliceSession, 1, Side::BUY, 100, 600));
    NewOrder over = limit_order(kAliceSession, 2, Side::BUY, 100, 401);
    fixture.apply(over);
    check_new_order_rejection(fixture, over, RejectReason::CapacityExceeded);
    const OrderId filler = fixture.rest(limit_order(kAliceSession, 2, Side::BUY, 100, 400));
    const OrderId other_price = fixture.rest(limit_order(kAliceSession, 3, Side::BUY, 90, 1000));
    CHECK_EQ(fixture.engine.live_order_count(), std::size_t{3});

    // An IOC cannot rest, so the level does not limit it.
    fixture.apply(with_tif(limit_order(kAliceSession, 4, Side::BUY, 100, 401), TimeInForce::IOC));
    REQUIRE_EQ(fixture.events.size(), std::size_t{2});
    CHECK(fixture.events[0].type == EventType::Accepted);
    CHECK(fixture.events[1].type == EventType::Canceled);

    // A replace that loses priority must fit the target level without its own old leaves.
    fixture.apply(ReplaceOrder{50, kAliceSession, 2, 5, 100, 401, false});
    check_replace_rejected(5, 2, filler);
    fixture.apply(ReplaceOrder{60, kAliceSession, 3, 6, 100, 1, false});
    check_replace_rejected(6, 3, other_price);
    fixture.apply(ReplaceOrder{70, kAliceSession, 2, 7, 100, 300, false});
    REQUIRE_EQ(fixture.only_event().type, EventType::Replaced);
    CHECK(fixture.events[0].replaced.priority_kept);
    fixture.apply(ReplaceOrder{80, kAliceSession, 7, 8, 100, 400, false});  // 600 + 400 fills the level exactly
    REQUIRE_EQ(fixture.events.size(), std::size_t{2});
    CHECK(fixture.events[0].type == EventType::Replaced);
    CHECK(!fixture.events[0].replaced.priority_kept);
    CHECK(fixture.events[1].type == EventType::Rested);
    CHECK_EQ(fixture.engine.live_order_count(), std::size_t{3});
}

TEST_CASE(engine_capacity, invalid_engine_configs_throw) {
    for (auto config : {EngineConfig{1, 0}, EngineConfig{0, 1}, EngineConfig{65536, 1},
                        EngineConfig{1, std::size_t{UINT32_MAX} + 1}}) {
        bool threw = false;
        try {
            MatchingEngine engine(config);
        } catch (const std::invalid_argument&) {
            threw = true;
        }
        CHECK(threw);
    }
}
