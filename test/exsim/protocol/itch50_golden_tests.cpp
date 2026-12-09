#include "../../framework/test.hpp"
#include <protocol/itch50.hpp>
#include "test/exsim/protocol/golden_bytes.hpp"
using namespace exsim::protocol::itch50;
TEST_CASE(proto_itch50_golden, SystemEvent) {
    std::mt19937 rng(123);
    char gold[12];
    SystemEvent m;
    check_framing<SystemEvent, 12>('S');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'S';
        gold[11] = "OSQMEC"[run % 6];
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.stock_locate), read_be(gold + 1, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.tracking_number), read_be(gold + 3, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 5, 6));
        CHECK_EQ(m.event, gold[11]);
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_itch50_golden, StockDirectory) {
    std::mt19937 rng(123);
    char gold[39];
    StockDirectory m;
    check_framing<StockDirectory, 39>('R');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'R';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.stock_locate), read_be(gold + 1, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.tracking_number), read_be(gold + 3, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 5, 6));
        for (unsigned i = 0; i < 8; ++i) CHECK_EQ(m.stock.chars[i], gold[11 + i]);
        CHECK_EQ(m.market_category, gold[19]);
        CHECK_EQ(m.financial_status, gold[20]);
        CHECK_EQ(static_cast<std::uint64_t>(m.round_lot_size), read_be(gold + 21, 4));
        CHECK_EQ(m.round_lots_only, gold[25]);
        CHECK_EQ(m.issue_classification, gold[26]);
        for (unsigned i = 0; i < 2; ++i) CHECK_EQ(m.issue_subtype[i], gold[27 + i]);
        CHECK_EQ(m.authenticity, gold[29]);
        CHECK_EQ(m.short_sale_threshold, gold[30]);
        CHECK_EQ(m.ipo_flag, gold[31]);
        CHECK_EQ(m.luld_tier, gold[32]);
        CHECK_EQ(m.etp_flag, gold[33]);
        CHECK_EQ(static_cast<std::uint64_t>(m.etp_leverage), read_be(gold + 34, 4));
        CHECK_EQ(m.inverse_indicator, gold[38]);
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_itch50_golden, StockTradingAction) {
    std::mt19937 rng(123);
    char gold[25];
    StockTradingAction m;
    check_framing<StockTradingAction, 25>('H');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'H';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.stock_locate), read_be(gold + 1, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.tracking_number), read_be(gold + 3, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 5, 6));
        for (unsigned i = 0; i < 8; ++i) CHECK_EQ(m.stock.chars[i], gold[11 + i]);
        CHECK_EQ(m.trading_state, gold[19]);
        CHECK_EQ(m.reserved, gold[20]);
        for (unsigned i = 0; i < 4; ++i) CHECK_EQ(m.reason[i], gold[21 + i]);
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_itch50_golden, AddOrder) {
    std::mt19937 rng(123);
    char gold[36];
    AddOrder m;
    check_framing<AddOrder, 36>('A');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'A';
        gold[19] = run % 2 ? 'B' : 'S';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.stock_locate), read_be(gold + 1, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.tracking_number), read_be(gold + 3, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 5, 6));
        CHECK_EQ(static_cast<std::uint64_t>(m.order_reference), read_be(gold + 11, 8));
        CHECK_EQ(m.side, gold[19] == 'B' ? exsim::Side::BUY : exsim::Side::SELL);
        CHECK_EQ(static_cast<std::uint64_t>(m.shares), read_be(gold + 20, 4));
        for (unsigned i = 0; i < 8; ++i) CHECK_EQ(m.stock.chars[i], gold[24 + i]);
        CHECK_EQ(static_cast<std::uint64_t>(m.price), read_be(gold + 32, 4));
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_itch50_golden, AddOrderMPID) {
    std::mt19937 rng(123);
    char gold[40];
    AddOrderMPID m;
    check_framing<AddOrderMPID, 40>('F');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'F';
        gold[19] = run % 2 ? 'B' : 'S';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.stock_locate), read_be(gold + 1, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.tracking_number), read_be(gold + 3, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 5, 6));
        CHECK_EQ(static_cast<std::uint64_t>(m.order_reference), read_be(gold + 11, 8));
        CHECK_EQ(m.side, gold[19] == 'B' ? exsim::Side::BUY : exsim::Side::SELL);
        CHECK_EQ(static_cast<std::uint64_t>(m.shares), read_be(gold + 20, 4));
        for (unsigned i = 0; i < 8; ++i) CHECK_EQ(m.stock.chars[i], gold[24 + i]);
        CHECK_EQ(static_cast<std::uint64_t>(m.price), read_be(gold + 32, 4));
        for (unsigned i = 0; i < 4; ++i) CHECK_EQ(m.attribution[i], gold[36 + i]);
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_itch50_golden, OrderExecuted) {
    std::mt19937 rng(123);
    char gold[31];
    OrderExecuted m;
    check_framing<OrderExecuted, 31>('E');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'E';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.stock_locate), read_be(gold + 1, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.tracking_number), read_be(gold + 3, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 5, 6));
        CHECK_EQ(static_cast<std::uint64_t>(m.order_reference), read_be(gold + 11, 8));
        CHECK_EQ(static_cast<std::uint64_t>(m.shares), read_be(gold + 19, 4));
        CHECK_EQ(static_cast<std::uint64_t>(m.match_number), read_be(gold + 23, 8));
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_itch50_golden, OrderExecutedWithPrice) {
    std::mt19937 rng(123);
    char gold[36];
    OrderExecutedWithPrice m;
    check_framing<OrderExecutedWithPrice, 36>('C');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'C';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.stock_locate), read_be(gold + 1, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.tracking_number), read_be(gold + 3, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 5, 6));
        CHECK_EQ(static_cast<std::uint64_t>(m.order_reference), read_be(gold + 11, 8));
        CHECK_EQ(static_cast<std::uint64_t>(m.shares), read_be(gold + 19, 4));
        CHECK_EQ(static_cast<std::uint64_t>(m.match_number), read_be(gold + 23, 8));
        CHECK_EQ(m.printable, gold[31]);
        CHECK_EQ(static_cast<std::uint64_t>(m.price), read_be(gold + 32, 4));
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_itch50_golden, OrderCancel) {
    std::mt19937 rng(123);
    char gold[23];
    OrderCancel m;
    check_framing<OrderCancel, 23>('X');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'X';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.stock_locate), read_be(gold + 1, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.tracking_number), read_be(gold + 3, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 5, 6));
        CHECK_EQ(static_cast<std::uint64_t>(m.order_reference), read_be(gold + 11, 8));
        CHECK_EQ(static_cast<std::uint64_t>(m.shares), read_be(gold + 19, 4));
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_itch50_golden, OrderDelete) {
    std::mt19937 rng(123);
    char gold[19];
    OrderDelete m;
    check_framing<OrderDelete, 19>('D');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'D';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.stock_locate), read_be(gold + 1, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.tracking_number), read_be(gold + 3, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 5, 6));
        CHECK_EQ(static_cast<std::uint64_t>(m.order_reference), read_be(gold + 11, 8));
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_itch50_golden, OrderReplace) {
    std::mt19937 rng(123);
    char gold[35];
    OrderReplace m;
    check_framing<OrderReplace, 35>('U');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'U';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.stock_locate), read_be(gold + 1, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.tracking_number), read_be(gold + 3, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 5, 6));
        CHECK_EQ(static_cast<std::uint64_t>(m.original_reference), read_be(gold + 11, 8));
        CHECK_EQ(static_cast<std::uint64_t>(m.new_reference), read_be(gold + 19, 8));
        CHECK_EQ(static_cast<std::uint64_t>(m.shares), read_be(gold + 27, 4));
        CHECK_EQ(static_cast<std::uint64_t>(m.price), read_be(gold + 31, 4));
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_itch50_golden, Trade) {
    std::mt19937 rng(123);
    char gold[44];
    Trade m;
    check_framing<Trade, 44>('P');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'P';
        gold[19] = run % 2 ? 'B' : 'S';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.stock_locate), read_be(gold + 1, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.tracking_number), read_be(gold + 3, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 5, 6));
        CHECK_EQ(static_cast<std::uint64_t>(m.order_reference), read_be(gold + 11, 8));
        CHECK_EQ(m.side, gold[19] == 'B' ? exsim::Side::BUY : exsim::Side::SELL);
        CHECK_EQ(static_cast<std::uint64_t>(m.shares), read_be(gold + 20, 4));
        for (unsigned i = 0; i < 8; ++i) CHECK_EQ(m.stock.chars[i], gold[24 + i]);
        CHECK_EQ(static_cast<std::uint64_t>(m.price), read_be(gold + 32, 4));
        CHECK_EQ(static_cast<std::uint64_t>(m.match_number), read_be(gold + 36, 8));
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_itch50_golden, CrossTrade) {
    std::mt19937 rng(123);
    char gold[40];
    CrossTrade m;
    check_framing<CrossTrade, 40>('Q');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'Q';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.stock_locate), read_be(gold + 1, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.tracking_number), read_be(gold + 3, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 5, 6));
        CHECK_EQ(static_cast<std::uint64_t>(m.shares), read_be(gold + 11, 8));
        for (unsigned i = 0; i < 8; ++i) CHECK_EQ(m.stock.chars[i], gold[19 + i]);
        CHECK_EQ(static_cast<std::uint64_t>(m.price), read_be(gold + 27, 4));
        CHECK_EQ(static_cast<std::uint64_t>(m.match_number), read_be(gold + 31, 8));
        CHECK_EQ(m.cross_type, gold[39]);
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_itch50_golden, NetOrderImbalance) {
    std::mt19937 rng(123);
    char gold[50];
    NetOrderImbalance m;
    check_framing<NetOrderImbalance, 50>('I');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'I';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.stock_locate), read_be(gold + 1, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.tracking_number), read_be(gold + 3, 2));
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 5, 6));
        CHECK_EQ(static_cast<std::uint64_t>(m.paired_shares), read_be(gold + 11, 8));
        CHECK_EQ(static_cast<std::uint64_t>(m.imbalance_shares), read_be(gold + 19, 8));
        CHECK_EQ(m.imbalance_direction, gold[27]);
        for (unsigned i = 0; i < 8; ++i) CHECK_EQ(m.stock.chars[i], gold[28 + i]);
        CHECK_EQ(static_cast<std::uint64_t>(m.far_price), read_be(gold + 36, 4));
        CHECK_EQ(static_cast<std::uint64_t>(m.near_price), read_be(gold + 40, 4));
        CHECK_EQ(static_cast<std::uint64_t>(m.current_reference_price), read_be(gold + 44, 4));
        CHECK_EQ(m.cross_type, gold[48]);
        CHECK_EQ(m.price_variation, gold[49]);
        check_reencode(m, gold);
    }
}
