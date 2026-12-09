#include "../../framework/test.hpp"
#include "test/exsim/protocol/ouch42_client_codec.hpp"
#include "test/exsim/protocol/golden_bytes.hpp"
using namespace exsim::protocol::ouch42;
TEST_CASE(proto_ouch42_golden, EnterOrder) {
    std::mt19937 rng(123);
    char gold[49];
    EnterOrder m;
    check_framing<EnterOrder, 49>('O');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'O';
        gold[15] = "BSTE"[run % 4];
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        for (unsigned i = 0; i < 14; ++i) CHECK_EQ(m.token[i], gold[1 + i]);
        CHECK_EQ(m.side, gold[15]);
        CHECK_EQ(static_cast<std::uint64_t>(m.shares), read_be(gold + 16, 4));
        for (unsigned i = 0; i < 8; ++i) CHECK_EQ(m.stock.chars[i], gold[20 + i]);
        CHECK_EQ(static_cast<std::uint64_t>(m.price), read_be(gold + 28, 4));
        CHECK_EQ(static_cast<std::uint64_t>(m.time_in_force), read_be(gold + 32, 4));
        for (unsigned i = 0; i < 4; ++i) CHECK_EQ(m.firm[i], gold[36 + i]);
        CHECK_EQ(m.display, gold[40]);
        CHECK_EQ(m.capacity, gold[41]);
        CHECK_EQ(m.ise, gold[42]);
        CHECK_EQ(static_cast<std::uint64_t>(m.minimum_quantity), read_be(gold + 43, 4));
        CHECK_EQ(m.cross_type, gold[47]);
        CHECK_EQ(m.customer_type, gold[48]);
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_ouch42_golden, ReplaceOrder) {
    std::mt19937 rng(123);
    char gold[47];
    ReplaceOrder m;
    check_framing<ReplaceOrder, 47>('U');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'U';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        for (unsigned i = 0; i < 14; ++i) CHECK_EQ(m.existing_token[i], gold[1 + i]);
        for (unsigned i = 0; i < 14; ++i) CHECK_EQ(m.replacement_token[i], gold[15 + i]);
        CHECK_EQ(static_cast<std::uint64_t>(m.shares), read_be(gold + 29, 4));
        CHECK_EQ(static_cast<std::uint64_t>(m.price), read_be(gold + 33, 4));
        CHECK_EQ(static_cast<std::uint64_t>(m.time_in_force), read_be(gold + 37, 4));
        CHECK_EQ(m.display, gold[41]);
        CHECK_EQ(m.ise, gold[42]);
        CHECK_EQ(static_cast<std::uint64_t>(m.minimum_quantity), read_be(gold + 43, 4));
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_ouch42_golden, CancelOrder) {
    std::mt19937 rng(123);
    char gold[19];
    CancelOrder m;
    check_framing<CancelOrder, 19>('X');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'X';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        for (unsigned i = 0; i < 14; ++i) CHECK_EQ(m.token[i], gold[1 + i]);
        CHECK_EQ(static_cast<std::uint64_t>(m.shares), read_be(gold + 15, 4));
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_ouch42_golden, ModifyOrder) {
    std::mt19937 rng(123);
    char gold[20];
    ModifyOrder m;
    check_framing<ModifyOrder, 20>('M');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'M';
        gold[15] = "BSTE"[run % 4];
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        for (unsigned i = 0; i < 14; ++i) CHECK_EQ(m.token[i], gold[1 + i]);
        CHECK_EQ(m.side, gold[15]);
        CHECK_EQ(static_cast<std::uint64_t>(m.shares), read_be(gold + 16, 4));
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_ouch42_golden, SystemEvent) {
    std::mt19937 rng(123);
    char gold[10];
    SystemEvent m;
    check_framing<SystemEvent, 10>('S');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'S';
        gold[9] = "SE"[run % 2];
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 1, 8));
        CHECK_EQ(m.event, gold[9]);
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_ouch42_golden, OrderAccepted) {
    std::mt19937 rng(123);
    char gold[66];
    OrderAccepted m;
    check_framing<OrderAccepted, 66>('A');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'A';
        gold[64] = "LD"[run % 2];
        gold[23] = "BSTE"[run % 4];
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 1, 8));
        for (unsigned i = 0; i < 14; ++i) CHECK_EQ(m.token[i], gold[9 + i]);
        CHECK_EQ(m.side, gold[23]);
        CHECK_EQ(static_cast<std::uint64_t>(m.shares), read_be(gold + 24, 4));
        for (unsigned i = 0; i < 8; ++i) CHECK_EQ(m.stock.chars[i], gold[28 + i]);
        CHECK_EQ(static_cast<std::uint64_t>(m.price), read_be(gold + 36, 4));
        CHECK_EQ(static_cast<std::uint64_t>(m.time_in_force), read_be(gold + 40, 4));
        for (unsigned i = 0; i < 4; ++i) CHECK_EQ(m.firm[i], gold[44 + i]);
        CHECK_EQ(m.display, gold[48]);
        CHECK_EQ(static_cast<std::uint64_t>(m.order_reference), read_be(gold + 49, 8));
        CHECK_EQ(m.capacity, gold[57]);
        CHECK_EQ(m.ise, gold[58]);
        CHECK_EQ(static_cast<std::uint64_t>(m.minimum_quantity), read_be(gold + 59, 4));
        CHECK_EQ(m.cross_type, gold[63]);
        CHECK_EQ(m.order_state, gold[64]);
        CHECK_EQ(m.bbo_weight, gold[65]);
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_ouch42_golden, OrderCanceled) {
    std::mt19937 rng(123);
    char gold[28];
    OrderCanceled m;
    check_framing<OrderCanceled, 28>('C');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'C';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 1, 8));
        for (unsigned i = 0; i < 14; ++i) CHECK_EQ(m.token[i], gold[9 + i]);
        CHECK_EQ(static_cast<std::uint64_t>(m.shares), read_be(gold + 23, 4));
        CHECK_EQ(m.reason, gold[27]);
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_ouch42_golden, OrderExecuted) {
    std::mt19937 rng(123);
    char gold[40];
    OrderExecuted m;
    check_framing<OrderExecuted, 40>('E');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'E';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 1, 8));
        for (unsigned i = 0; i < 14; ++i) CHECK_EQ(m.token[i], gold[9 + i]);
        CHECK_EQ(static_cast<std::uint64_t>(m.shares), read_be(gold + 23, 4));
        CHECK_EQ(static_cast<std::uint64_t>(m.price), read_be(gold + 27, 4));
        CHECK_EQ(m.liquidity, gold[31]);
        CHECK_EQ(static_cast<std::uint64_t>(m.match_number), read_be(gold + 32, 8));
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_ouch42_golden, OrderRejected) {
    std::mt19937 rng(123);
    char gold[24];
    OrderRejected m;
    check_framing<OrderRejected, 24>('J');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'J';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 1, 8));
        for (unsigned i = 0; i < 14; ++i) CHECK_EQ(m.token[i], gold[9 + i]);
        CHECK_EQ(m.reason, gold[23]);
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_ouch42_golden, CancelPending) {
    std::mt19937 rng(123);
    char gold[23];
    CancelPending m;
    check_framing<CancelPending, 23>('P');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'P';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 1, 8));
        for (unsigned i = 0; i < 14; ++i) CHECK_EQ(m.token[i], gold[9 + i]);
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_ouch42_golden, CancelReject) {
    std::mt19937 rng(123);
    char gold[23];
    CancelReject m;
    check_framing<CancelReject, 23>('I');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'I';
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 1, 8));
        for (unsigned i = 0; i < 14; ++i) CHECK_EQ(m.token[i], gold[9 + i]);
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_ouch42_golden, OrderModified) {
    std::mt19937 rng(123);
    char gold[28];
    OrderModified m;
    check_framing<OrderModified, 28>('M');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'M';
        gold[23] = "BSTE"[run % 4];
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 1, 8));
        for (unsigned i = 0; i < 14; ++i) CHECK_EQ(m.token[i], gold[9 + i]);
        CHECK_EQ(m.side, gold[23]);
        CHECK_EQ(static_cast<std::uint64_t>(m.shares), read_be(gold + 24, 4));
        check_reencode(m, gold);
    }
}
TEST_CASE(proto_ouch42_golden, OrderReplaced) {
    std::mt19937 rng(123);
    char gold[80];
    OrderReplaced m;
    check_framing<OrderReplaced, 80>('U');
    for (unsigned run = 0; run < 102; ++run) {
        fill_golden(gold, run, rng);
        gold[0] = 'U';
        gold[64] = "LD"[run % 2];
        gold[23] = "BSTE"[run % 4];
        REQUIRE_EQ(decode(gold, sizeof gold, m), Status::ok);
        CHECK_EQ(static_cast<std::uint64_t>(m.timestamp), read_be(gold + 1, 8));
        for (unsigned i = 0; i < 14; ++i) CHECK_EQ(m.replacement_token[i], gold[9 + i]);
        CHECK_EQ(m.side, gold[23]);
        CHECK_EQ(static_cast<std::uint64_t>(m.shares), read_be(gold + 24, 4));
        for (unsigned i = 0; i < 8; ++i) CHECK_EQ(m.stock.chars[i], gold[28 + i]);
        CHECK_EQ(static_cast<std::uint64_t>(m.price), read_be(gold + 36, 4));
        CHECK_EQ(static_cast<std::uint64_t>(m.time_in_force), read_be(gold + 40, 4));
        for (unsigned i = 0; i < 4; ++i) CHECK_EQ(m.firm[i], gold[44 + i]);
        CHECK_EQ(m.display, gold[48]);
        CHECK_EQ(static_cast<std::uint64_t>(m.order_reference), read_be(gold + 49, 8));
        CHECK_EQ(m.capacity, gold[57]);
        CHECK_EQ(m.ise, gold[58]);
        CHECK_EQ(static_cast<std::uint64_t>(m.minimum_quantity), read_be(gold + 59, 4));
        CHECK_EQ(m.cross_type, gold[63]);
        CHECK_EQ(m.order_state, gold[64]);
        for (unsigned i = 0; i < 14; ++i) CHECK_EQ(m.previous_token[i], gold[65 + i]);
        CHECK_EQ(m.bbo_weight, gold[79]);
        check_reencode(m, gold);
    }
}
