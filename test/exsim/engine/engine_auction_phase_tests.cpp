// MassCancel, SetPhase and end-of-day expiry, auction uncross and
// indicative, and the rules for which commands each phase accepts.

#include <test/exsim/engine/engine_fixture.hpp>

#include <limits>

using namespace engine_fixture;

namespace {

struct UncrossOutcome {
    Price price;
    std::uint64_t matched_qty;
};

// Rests the orders in PreOpen, checks the indicative, then opens.
UncrossOutcome open_auction(EngineFixture& fixture) {
    const AuctionIndicative indicative = fixture.engine.auction_indicative(1);
    fixture.apply(SetPhase{500, 1, Phase::Continuous});
    REQUIRE(fixture.events.size() >= 2);
    const Event& summary = fixture.events[fixture.events.size() - 2];
    REQUIRE_EQ(summary.type, EventType::AuctionSummary);
    CHECK(indicative.crossed);
    CHECK_EQ(indicative.price, summary.auction_summary.price);
    CHECK_EQ(indicative.paired_qty, summary.auction_summary.matched_qty);
    return UncrossOutcome{summary.auction_summary.price, summary.auction_summary.matched_qty};
}

}  // namespace

TEST_CASE(engine_auction, volume_tie_broken_by_smallest_imbalance_before_distance) {
    EngineFixture fixture(Phase::PreOpen);
    fixture.apply(limit_order(kAliceSession, 1, Side::BUY, 110, 10));
    fixture.apply(limit_order(kAliceSession, 2, Side::BUY, 100, 5));
    fixture.apply(limit_order(kBobSession, 1, Side::SELL, 100, 10));
    // V(100) = V(110) = 10; |I(100)| = 5, |I(110)| = 0. Reference 100 loses.
    const AuctionIndicative indicative = fixture.engine.auction_indicative(1);
    CHECK_EQ(indicative.imbalance_qty, std::uint64_t{0});
    CHECK_EQ(indicative.imbalance_side, Aggressor::None);
    const UncrossOutcome outcome = open_auction(fixture);
    CHECK_EQ(outcome.price, Price{110});
    CHECK_EQ(outcome.matched_qty, std::uint64_t{10});
}

TEST_CASE(engine_auction, non_crossed_indicative_reports_total_side_imbalance) {
    EngineFixture fixture(Phase::PreOpen);
    AuctionIndicative empty = fixture.engine.auction_indicative(1);
    CHECK(!empty.crossed);
    CHECK_EQ(empty.imbalance_qty, std::uint64_t{0});
    CHECK_EQ(empty.imbalance_side, Aggressor::None);
    fixture.apply(limit_order(kAliceSession, 1, Side::BUY, 90, 7));
    fixture.apply(limit_order(kAliceSession, 2, Side::BUY, 80, 2));
    fixture.apply(limit_order(kBobSession, 1, Side::SELL, 110, 3));
    AuctionIndicative indicative = fixture.engine.auction_indicative(1);
    CHECK(!indicative.crossed);
    CHECK_EQ(indicative.price, Price{0});
    CHECK_EQ(indicative.paired_qty, std::uint64_t{0});
    CHECK_EQ(indicative.imbalance_qty, std::uint64_t{6});
    CHECK_EQ(indicative.imbalance_side, Aggressor::Buy);
    fixture.apply(limit_order(kBobSession, 2, Side::SELL, 120, 10));
    indicative = fixture.engine.auction_indicative(1);
    CHECK_EQ(indicative.imbalance_qty, std::uint64_t{4});
    CHECK_EQ(indicative.imbalance_side, Aggressor::Sell);
    CHECK(!fixture.engine.auction_indicative(9).crossed);

    // Opening a non-crossed book emits only PhaseChanged and consumes no match id.
    fixture.apply(SetPhase{1, 1, Phase::Continuous});
    REQUIRE_EQ(fixture.events.size(), std::size_t{1});
    CHECK_EQ(fixture.events[0].type, EventType::PhaseChanged);
    fixture.apply(limit_order(kCarolSession, 1, Side::BUY, 110, 1));
    CHECK_EQ(fixture.events[1].fill.match_id, MatchId{1});
}

TEST_CASE(engine_mass_cancel, instrument_filter_disconnect_reason_and_every_phase) {
    for (Phase phase : {Phase::Continuous, Phase::PreOpen, Phase::Halted, Phase::PreClose, Phase::Closed}) {
        EngineFixture fixture(Phase::PreOpen, 2);
        fixture.apply(with_tif(limit_order(kAliceSession, 1, Side::BUY, 100, 5, 1), TimeInForce::GTC));
        fixture.apply(with_tif(limit_order(kAliceSession, 2, Side::BUY, 100, 5, 2), TimeInForce::GTC));
        fixture.apply(with_tif(limit_order(kAliceSession, 3, Side::SELL, 110, 5, 2), TimeInForce::GTC));
        fixture.apply(SetPhase{1, 0, phase});
        fixture.apply(MassCancel{2, kAliceSession, 2, 9, true});
        REQUIRE_EQ(fixture.events.size(), std::size_t{3});
        CHECK_EQ(fixture.events[0].canceled.order_id, OrderId{2});
        CHECK_EQ(fixture.events[0].canceled.reason, CancelReason::CancelOnDisconnect);
        CHECK_EQ(fixture.events[1].canceled.order_id, OrderId{3});
        CHECK_EQ(fixture.events[2].instrument, InstrumentId{2});
        CHECK_EQ(fixture.events[2].mass_cancel_done.canceled_count, 2u);
        CHECK_EQ(fixture.events[2].mass_cancel_done.reason, CancelReason::CancelOnDisconnect);
        CHECK(fixture.engine.find_order(OrderId{1}).has_value());

        // Unknown instrument and empty session: only MassCancelDone.
        fixture.apply(MassCancel{3, kAliceSession, 9, 10, false});
        CHECK_EQ(fixture.only_event().instrument, InstrumentId{9});
        CHECK_EQ(fixture.only_event().mass_cancel_done.canceled_count, 0u);
        fixture.apply(MassCancel{4, kCarolSession, 0, 11, false});
        CHECK_EQ(fixture.only_event().mass_cancel_done.canceled_count, 0u);
        CHECK_EQ(fixture.only_event().mass_cancel_done.session, kCarolSession);
    }
}

// Prices sit below the reference (100), so the uncross takes the top of the crossed range.
TEST_CASE(engine_auction, halted_cross_summary_ids_and_expiration) {
    for (Phase target : {Phase::Continuous, Phase::Closed}) {
        EngineFixture fixture(Phase::PreOpen);
        fixture.rest(limit_order(kAliceSession, 1, Side::BUY, 50, 15));
        fixture.rest(limit_order(kAliceSession, 2, Side::SELL, 30, 10));
        fixture.apply(with_tif(limit_order(kAliceSession, 3, Side::BUY, 20, 7), TimeInForce::GTC));
        fixture.apply(SetPhase{0, 1, Phase::Halted});
        CHECK(!fixture.engine.last_trade_price(1));
        const auto indicative = fixture.engine.auction_indicative(1);
        CHECK(indicative.crossed);
        CHECK_EQ(indicative.price, Price{50});
        CHECK_EQ(indicative.paired_qty, Quantity{10});
        fixture.apply(SetPhase{0, 1, target});
        REQUIRE(fixture.events.size() >= 3);
        REQUIRE_EQ(fixture.events[0].type, EventType::Fill);
        const auto& fill = fixture.events[0].fill;
        CHECK_EQ(fill.price, Price{50});
        CHECK_EQ(fill.qty, Quantity{10});
        CHECK_EQ(fill.aggressor, Aggressor::None);
        CHECK_EQ(fill.buy.order_id, OrderId{1});
        CHECK_EQ(fill.buy.leaves_qty, Quantity{5});
        CHECK_EQ(fill.buy.cum_qty, Quantity{10});
        CHECK_EQ(fill.sell.order_id, OrderId{2});
        CHECK_EQ(fill.sell.leaves_qty, Quantity{0});
        CHECK_EQ(fill.sell.cum_qty, Quantity{10});
        CHECK_EQ(fixture.events[1].type, EventType::AuctionSummary);
        CHECK_EQ(fixture.events[1].auction_summary.match_id, 2u);
        CHECK_EQ(fixture.events[1].auction_summary.matched_qty, 10u);
        if (target == Phase::Closed) {
            CHECK_EQ(fixture.events[2].canceled.reason, CancelReason::EndOfDay);
            CHECK_EQ(fixture.events[2].canceled.canceled_qty, Quantity{5});
            CHECK_EQ(fixture.engine.live_order_count(), std::size_t{1});
        }
        CHECK_EQ(fixture.events[fixture.events.size() - 1].type, EventType::PhaseChanged);
        CHECK_EQ(fixture.engine.last_trade_price(1).value(), Price{50});
        CHECK(!fixture.engine.best_ask(1));
    }
}
