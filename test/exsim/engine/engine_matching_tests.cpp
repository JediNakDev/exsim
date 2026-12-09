// NewOrder acceptance, the FOK pre-check, resting, continuous matching with
// STP, disposition of the remainder, and the events each NewOrder emits.

#include <test/exsim/engine/engine_fixture.hpp>

using namespace engine_fixture;

namespace {

std::vector<EventType> event_types(const EventBuffer& events) {
    std::vector<EventType> types;
    for (const Event& event : events) types.push_back(event.type);
    return types;
}

}  // namespace

TEST_CASE(engine_matching, accepted_and_rested_echo_every_field) {
    EngineFixture fixture;
    NewOrder command = with_owner(limit_order(kAliceSession, 42, Side::SELL, 130, 25), kAliceFirm, StpMode::CancelBoth);
    command.tif = TimeInForce::GTC;
    command.ts = 987654321;
    fixture.apply(command);
    REQUIRE_EQ(fixture.events.size(), std::size_t{2});
    const Event& accepted = fixture.events[0];
    REQUIRE_EQ(accepted.type, EventType::Accepted);
    CHECK_EQ(accepted.instrument, InstrumentId{1});
    CHECK_EQ(accepted.ts, Timestamp{987654321});
    CHECK_EQ(accepted.accepted.order_id, OrderId{1});
    CHECK_EQ(accepted.accepted.cl_ord_id, ClOrdId{42});
    CHECK_EQ(accepted.accepted.session, kAliceSession);
    CHECK_EQ(accepted.accepted.owner, kAliceFirm);
    CHECK_EQ(accepted.accepted.side, Side::SELL);
    CHECK_EQ(accepted.accepted.ord_type, OrdType::Limit);
    CHECK_EQ(accepted.accepted.tif, TimeInForce::GTC);
    CHECK_EQ(accepted.accepted.stp, StpMode::CancelBoth);
    CHECK_EQ(accepted.accepted.post_only, false);
    CHECK_EQ(accepted.accepted.price, Price{130});
    CHECK_EQ(accepted.accepted.qty, Quantity{25});

    const Event& rested = fixture.events[1];
    REQUIRE_EQ(rested.type, EventType::Rested);
    CHECK_EQ(rested.ts, Timestamp{987654321});
    CHECK_EQ(rested.rested.order_id, OrderId{1});
    CHECK_EQ(rested.rested.cl_ord_id, ClOrdId{42});
    CHECK_EQ(rested.rested.session, kAliceSession);
    CHECK_EQ(rested.rested.side, Side::SELL);
    CHECK_EQ(rested.rested.price, Price{130});
    CHECK_EQ(rested.rested.leaves_qty, Quantity{25});

    const auto stored = fixture.engine.find_order(kAliceSession, 42);
    REQUIRE(stored.has_value());
    CHECK_EQ(stored->order_id, OrderId{1});
    CHECK_EQ(stored->instrument, InstrumentId{1});
    CHECK_EQ(stored->owner, kAliceFirm);
    CHECK_EQ(stored->tif, TimeInForce::GTC);
    CHECK_EQ(stored->stp, StpMode::CancelBoth);
    CHECK_EQ(stored->qty, Quantity{25});
    CHECK_EQ(stored->leaves_qty, Quantity{25});
    CHECK_EQ(stored->cum_qty, Quantity{0});
}

TEST_CASE(engine_order_types, fok_exact_liquidity_fills_completely) {
    EngineFixture fixture;
    fixture.rest(limit_order(kAliceSession, 1, Side::SELL, 100, 10));
    fixture.rest(limit_order(kAliceSession, 2, Side::SELL, 110, 10));
    fixture.apply(with_tif(limit_order(kBobSession, 1, Side::BUY, 110, 20), TimeInForce::FOK));
    CHECK_EQ(event_types(fixture.events),
             (std::vector<EventType>{EventType::Accepted, EventType::Fill, EventType::Fill}));
    CHECK_EQ(fixture.engine.live_order_count(), std::size_t{0});
}

TEST_CASE(engine_order_types, fok_market_order_uses_the_whole_opposite_side) {
    EngineFixture fixture;
    fixture.rest(limit_order(kAliceSession, 1, Side::BUY, 100, 10));
    fixture.rest(limit_order(kAliceSession, 2, Side::BUY, 10, 10));
    NewOrder fok_market = with_tif(market_order(kBobSession, 1, Side::SELL, 21), TimeInForce::FOK);
    fixture.apply(fok_market);
    CHECK_EQ(event_types(fixture.events), (std::vector<EventType>{EventType::Accepted, EventType::Canceled}));
    CHECK_EQ(fixture.events[1].canceled.reason, CancelReason::FillOrKill);

    fok_market.cl_ord_id = 2;
    fok_market.qty = 20;
    fixture.apply(fok_market);
    CHECK_EQ(event_types(fixture.events),
             (std::vector<EventType>{EventType::Accepted, EventType::Fill, EventType::Fill}));
}

// FOK pre-check: CancelResting skips self-matches while counting.
TEST_CASE(engine_order_types, fok_cancel_resting_skips_own_liquidity) {
    EngineFixture fixture;
    const OrderId own = fixture.rest(with_owner(limit_order(kAliceSession, 1, Side::SELL, 100, 50), kAliceFirm));
    const OrderId other = fixture.rest(with_owner(limit_order(kBobSession, 1, Side::SELL, 100, 10), kBobFirm));
    NewOrder fok =
        with_tif(with_owner(limit_order(kCarolSession, 1, Side::BUY, 100, 11), kAliceFirm, StpMode::CancelResting),
                 TimeInForce::FOK);
    fixture.apply(fok);  // only 10 non-self shares available
    CHECK_EQ(event_types(fixture.events), (std::vector<EventType>{EventType::Accepted, EventType::Canceled}));
    CHECK_EQ(fixture.events[1].canceled.reason, CancelReason::FillOrKill);
    CHECK_EQ(fixture.engine.live_order_count(), std::size_t{2});

    fok.cl_ord_id = 2;
    fok.qty = 10;
    fixture.apply(fok);  // passes; matching cancels the own resting order, then fills
    REQUIRE_EQ(event_types(fixture.events),
               (std::vector<EventType>{EventType::Accepted, EventType::Canceled, EventType::Fill}));
    const auto& canceled = fixture.events[1].canceled;
    CHECK_EQ(canceled.order_id, own);
    CHECK_EQ(canceled.cl_ord_id, ClOrdId{1});
    CHECK_EQ(canceled.request_cl_ord_id, ClOrdId{0});
    CHECK_EQ(canceled.side, Side::SELL);
    CHECK_EQ(canceled.price, Price{100});
    CHECK_EQ(canceled.canceled_qty, Quantity{50});
    CHECK_EQ(canceled.cum_qty, Quantity{0});
    CHECK_EQ(canceled.reason, CancelReason::SelfTradePrevention);
    CHECK(canceled.was_resting);
    const auto& fill = fixture.events[2].fill;
    CHECK_EQ(fill.price, Price{100});
    CHECK_EQ(fill.qty, Quantity{10});
    CHECK_EQ(fill.aggressor, Aggressor::Buy);
    CHECK_EQ(fill.buy.order_id, OrderId{4});
    CHECK_EQ(fill.buy.leaves_qty, Quantity{0});
    CHECK_EQ(fill.buy.cum_qty, Quantity{10});
    CHECK_EQ(fill.sell.order_id, other);
    CHECK_EQ(fill.sell.leaves_qty, Quantity{0});
    CHECK_EQ(fill.sell.cum_qty, Quantity{10});
    CHECK_EQ(fixture.engine.live_order_count(), std::size_t{0});
}

TEST_CASE(engine_matching, ioc_remainder_is_canceled) {
    EngineFixture fixture;
    fixture.apply(limit_order(kBobSession, 1, Side::SELL, 110, 3));
    NewOrder ioc = with_tif(limit_order(kAliceSession, 7, Side::BUY, 120, 10), TimeInForce::IOC);
    fixture.apply(ioc);
    REQUIRE_EQ(fixture.events.size(), std::size_t{3});
    CHECK_EQ(fixture.events[1].type, EventType::Fill);
    const Event& canceled = fixture.events[2];
    REQUIRE_EQ(canceled.type, EventType::Canceled);
    CHECK_EQ(canceled.ts, ioc.ts);
    CHECK_EQ(canceled.canceled.order_id, OrderId{2});
    CHECK_EQ(canceled.canceled.cl_ord_id, ClOrdId{7});
    CHECK_EQ(canceled.canceled.request_cl_ord_id, ClOrdId{0});
    CHECK_EQ(canceled.canceled.session, kAliceSession);
    CHECK_EQ(canceled.canceled.side, Side::BUY);
    CHECK_EQ(canceled.canceled.price, Price{120});
    CHECK_EQ(canceled.canceled.canceled_qty, Quantity{7});
    CHECK_EQ(canceled.canceled.cum_qty, Quantity{3});
    CHECK_EQ(canceled.canceled.reason, CancelReason::ImmediateOrCancel);
    CHECK_EQ(canceled.canceled.was_resting, false);
    CHECK_EQ(canceled.canceled.leaves_qty, Quantity{0});
    CHECK_EQ(fixture.engine.live_order_count(), std::size_t{0});

    // An IOC with nothing to match: Accepted then Canceled for the full qty.
    fixture.apply(with_tif(limit_order(kAliceSession, 8, Side::SELL, 200, 4), TimeInForce::IOC));
    REQUIRE_EQ(fixture.events.size(), std::size_t{2});
    CHECK_EQ(fixture.events[1].canceled.canceled_qty, Quantity{4});
    CHECK_EQ(fixture.events[1].canceled.cum_qty, Quantity{0});
}
