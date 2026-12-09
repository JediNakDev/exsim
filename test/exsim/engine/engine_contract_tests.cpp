// Replace validation runs in a fixed order, and an accepted replace can cross.

#include <test/exsim/engine/engine_fixture.hpp>

using namespace engine_fixture;

TEST_CASE(engine_replace, validation_order_and_crossing) {
    EngineFixture fixture;
    auto check_unknown_order = [&](CommandType cmd, ClOrdId token, ClOrdId orig) {
        const Event& event = fixture.only_event();
        REQUIRE_EQ(event.type, EventType::Rejected);
        CHECK_EQ(event.rejected.cmd, cmd);
        CHECK_EQ(event.rejected.reason, RejectReason::UnknownOrder);
        CHECK_EQ(event.rejected.session, kAliceSession);
        CHECK_EQ(event.rejected.cl_ord_id, token);
        CHECK_EQ(event.rejected.orig_cl_ord_id, orig);
        CHECK_EQ(event.rejected.order_id, OrderId{0});
        CHECK_EQ(event.instrument, InstrumentId{0});
    };
    auto replace = [&](ClOrdId token, Price price, Quantity qty) -> const Event& {
        fixture.apply(ReplaceOrder{0, kAliceSession, 1, token, price, qty, false});
        return fixture.events[0];
    };
    replace(kMaxClOrdId + 1, 3, 0);
    check_unknown_order(CommandType::Replace, kMaxClOrdId + 1, 1);
    fixture.rest(limit_order(kAliceSession, 1, Side::BUY, 100, 10));
    fixture.rest(limit_order(kAliceSession, 2, Side::SELL, 200, 10));
    CHECK_EQ(replace(kMaxClOrdId + 1, 3, 0).rejected.reason, RejectReason::InvalidClOrdId);
    CHECK_EQ(replace(2, 3, 0).rejected.reason, RejectReason::DuplicateClOrdId);
    CHECK_EQ(replace(3, 3, 0).rejected.reason, RejectReason::InvalidQuantity);
    CHECK_EQ(replace(3, 3, 10).rejected.reason, RejectReason::InvalidPrice);
    fixture.apply(SetPhase{0, 1, Phase::Halted});
    CHECK_EQ(replace(3, 100, 10).rejected.reason, RejectReason::InstrumentHalted);
    fixture.apply(SetPhase{0, 1, Phase::Continuous});
    replace(3, 200, 15);
    REQUIRE_EQ(fixture.events.size(), std::size_t{3});
    CHECK_EQ(fixture.events[0].type, EventType::Replaced);
    CHECK_EQ(fixture.events[1].type, EventType::Fill);
    CHECK_EQ(fixture.events[2].rested.leaves_qty, Quantity{5});
    fixture.apply(CancelOrder{0, kAliceSession, 99, 77});
    check_unknown_order(CommandType::Cancel, 77, 99);
}

TEST_CASE(engine_replace, post_only_and_closed_reject_before_cancel) {
    EngineFixture fixture;
    NewOrder maker = with_tif(limit_order(kAliceSession, 1, Side::BUY, 100, 10), TimeInForce::GTC);
    maker.post_only = true;
    fixture.rest(maker);
    fixture.rest(limit_order(kBobSession, 1, Side::SELL, 200, 1));
    fixture.apply(ReplaceOrder{0, kAliceSession, 1, 2, 200, 10, false});
    CHECK_EQ(fixture.only_event().rejected.reason, RejectReason::PostOnlyWouldCross);
    fixture.apply(SetPhase{0, 1, Phase::Closed});
    fixture.apply(ReplaceOrder{0, kAliceSession, 1, 2, 100, 10, false});
    CHECK_EQ(fixture.only_event().rejected.reason, RejectReason::MarketClosed);
    CHECK_EQ(fixture.events[0].rejected.order_id, OrderId{1});
    CHECK_EQ(fixture.events[0].instrument, InstrumentId{1});
    fixture.apply(CancelOrder{0, kAliceSession, 1, 99});
    CHECK_EQ(fixture.events[0].canceled.request_cl_ord_id, ClOrdId{99});
}
