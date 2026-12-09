#include "test/exsim/protocol/fix44_decode.hpp"
#include "../../framework/test.hpp"
#include <protocol/fix44.hpp>
#include <random>
using namespace exsim::protocol::fix44;
static void check_uint(const Parser<>& parser, unsigned tag, std::uint64_t want) {
    std::uint64_t value = 0;
    CHECK(parser.get_uint(tag, value));
    CHECK_EQ(value, want);
}
// Encodes m into b and parses it. A buffer too small encodes nothing; a message one byte short is incomplete.
template <typename M>
static std::size_t encode_and_parse(const M& m, const Header& h, char (&b)[2048], Parser<>& parser) {
    auto n = encode(m, h, b, sizeof b);
    REQUIRE(n > 0);
    REQUIRE_EQ(parser.parse(b, n), Status::ok);
    char small[10];
    CHECK_EQ(encode(m, h, small, sizeof small), 0U);
    Parser<> truncated;
    CHECK_EQ(truncated.parse(b, n - 1), Status::incomplete);
    return n;
}
template <typename M>
static void check_redecode(const Parser<>& parser, M& d, const Header& h, std::string_view encoded) {
    REQUIRE_EQ(decode(parser, d), Status::ok);
    char again[2048];
    auto n = encode(d, h, again, sizeof again);
    CHECK_EQ(encoded, std::string_view(again, n));
}
TEST_CASE(proto_fix_golden, Logon) {
    std::mt19937 random(123);
    Header h{"S", "T", 1, 0};
    for (unsigned run = 0; run < 25; ++run) {
        Logon m;
        char b[2048];
        m.encrypt_method = random();
        m.heartbeat_interval = random();
        m.has_reset_sequence = true;
        m.reset_sequence = 'Y';
        Parser<> parser;
        encode_and_parse(m, h, b, parser);
        check_uint(parser, 98, m.encrypt_method);
        check_uint(parser, 108, m.heartbeat_interval);
        CHECK_EQ(parser.get(141), "Y");
    }
}
TEST_CASE(proto_fix_golden, Heartbeat) {
    std::mt19937 random(123);
    Header h{"S", "T", 1, 0};
    for (unsigned run = 0; run < 25; ++run) {
        Heartbeat m;
        char b[2048];
        m.has_test_request_id = true;
        m.test_request_id.assign("VALUE");
        Parser<> parser;
        encode_and_parse(m, h, b, parser);
        CHECK_EQ(parser.get(112), "VALUE");
    }
}
TEST_CASE(proto_fix_golden, TestRequest) {
    std::mt19937 random(123);
    Header h{"S", "T", 1, 0};
    for (unsigned run = 0; run < 25; ++run) {
        TestRequest m;
        char b[2048];
        m.test_request_id.assign("VALUE");
        Parser<> parser;
        encode_and_parse(m, h, b, parser);
        CHECK_EQ(parser.get(112), "VALUE");
    }
}
TEST_CASE(proto_fix_golden, ResendRequest) {
    std::mt19937 random(123);
    Header h{"S", "T", 1, 0};
    for (unsigned run = 0; run < 25; ++run) {
        ResendRequest m;
        char b[2048];
        m.begin_sequence = random();
        m.end_sequence = random();
        Parser<> parser;
        encode_and_parse(m, h, b, parser);
        check_uint(parser, 7, m.begin_sequence);
        check_uint(parser, 16, m.end_sequence);
    }
}
TEST_CASE(proto_fix_golden, Reject) {
    std::mt19937 random(123);
    Header h{"S", "T", 1, 0};
    for (unsigned run = 0; run < 25; ++run) {
        Reject m, d;
        char b[2048], again[2048];
        m.reference_sequence = random();
        m.reference_tag = random();
        m.reference_type.assign("VALUE");
        m.reason = random();
        m.text.assign("VALUE");
        Parser<> parser;
        auto n = encode_and_parse(m, h, b, parser);
        check_uint(parser, 45, m.reference_sequence);
        check_uint(parser, 371, m.reference_tag);
        CHECK_EQ(parser.get(372), "VALUE");
        check_uint(parser, 373, m.reason);
        CHECK_EQ(parser.get(58), "VALUE");
        check_redecode(parser, d, h, std::string_view(b, n));
        for (unsigned skip : {45U, 371U, 372U, 373U, 58U}) {
            Builder bad(again);
            bad.header('3', h);
            for (unsigned tag : {45, 371, 372, 373, 58})
                if (tag != skip) bad.field(tag, parser.get(tag));
            auto bad_size = bad.finish();
            CHECK_EQ(decode(again, bad_size, d), Status::missing_field);
        }
    }
}
TEST_CASE(proto_fix_golden, SequenceReset) {
    std::mt19937 random(123);
    Header h{"S", "T", 1, 0};
    for (unsigned run = 0; run < 25; ++run) {
        SequenceReset m;
        char b[2048];
        m.gap_fill = 'Y';
        m.new_sequence = random();
        Parser<> parser;
        encode_and_parse(m, h, b, parser);
        CHECK_EQ(parser.get(123), "Y");
        check_uint(parser, 36, m.new_sequence);
    }
}
TEST_CASE(proto_fix_golden, Logout) {
    std::mt19937 random(123);
    Header h{"S", "T", 1, 0};
    for (unsigned run = 0; run < 25; ++run) {
        Logout m;
        char b[2048];
        m.has_text = true;
        m.text.assign("VALUE");
        Parser<> parser;
        encode_and_parse(m, h, b, parser);
        CHECK_EQ(parser.get(58), "VALUE");
    }
}
TEST_CASE(proto_fix_golden, NewOrderSingle) {
    std::mt19937 random(123);
    Header h{"S", "T", 1, 0};
    for (unsigned run = 0; run < 25; ++run) {
        NewOrderSingle m;
        char b[2048];
        m.client_order_id.assign("VALUE");
        m.has_account = true;
        m.account.assign("VALUE");
        m.symbol.assign("VALUE");
        m.side = exsim::Side::SELL;
        m.quantity = random();
        m.order_type = exsim::OrdType::Limit;
        m.has_price = true;
        m.price = 1502500;
        m.time_in_force = exsim::TimeInForce::FOK;
        m.has_exec_inst = true;
        m.exec_inst.assign("VALUE");
        m.transact_time = 0;
        m.stp_mode = exsim::StpMode::CancelBoth;
        Parser<> parser;
        encode_and_parse(m, h, b, parser);
        CHECK_EQ(parser.get(11), "VALUE");
        CHECK_EQ(parser.get(1), "VALUE");
        CHECK_EQ(parser.get(55), "VALUE");
        CHECK_EQ(parser.get(54), "2");
        check_uint(parser, 38, m.quantity);
        CHECK_EQ(parser.get(40), "2");
        CHECK_EQ(parser.get(44), "150.25");
        CHECK_EQ(parser.get(59), "4");
        CHECK_EQ(parser.get(18), "VALUE");
        CHECK_EQ(parser.get(60), "19700101-00:00:00.000");
        CHECK_EQ(parser.get(7928), "B");
    }
}
TEST_CASE(proto_fix_golden, OrderCancelRequest) {
    std::mt19937 random(123);
    Header h{"S", "T", 1, 0};
    for (unsigned run = 0; run < 25; ++run) {
        OrderCancelRequest m;
        char b[2048];
        m.original_client_order_id.assign("VALUE");
        m.client_order_id.assign("VALUE");
        m.symbol.assign("VALUE");
        m.side = exsim::Side::SELL;
        m.transact_time = 0;
        Parser<> parser;
        encode_and_parse(m, h, b, parser);
        CHECK_EQ(parser.get(41), "VALUE");
        CHECK_EQ(parser.get(11), "VALUE");
        CHECK_EQ(parser.get(55), "VALUE");
        CHECK_EQ(parser.get(54), "2");
        CHECK_EQ(parser.get(60), "19700101-00:00:00.000");
    }
}
TEST_CASE(proto_fix_golden, OrderCancelReplaceRequest) {
    std::mt19937 random(123);
    Header h{"S", "T", 1, 0};
    for (unsigned run = 0; run < 25; ++run) {
        OrderCancelReplaceRequest m;
        char b[2048];
        m.original_client_order_id.assign("VALUE");
        m.client_order_id.assign("VALUE");
        m.symbol.assign("VALUE");
        m.side = exsim::Side::SELL;
        m.quantity = random();
        m.order_type = exsim::OrdType::Limit;
        m.has_price = true;
        m.price = 1502500;
        m.transact_time = 0;
        Parser<> parser;
        encode_and_parse(m, h, b, parser);
        CHECK_EQ(parser.get(41), "VALUE");
        CHECK_EQ(parser.get(11), "VALUE");
        CHECK_EQ(parser.get(55), "VALUE");
        CHECK_EQ(parser.get(54), "2");
        check_uint(parser, 38, m.quantity);
        CHECK_EQ(parser.get(40), "2");
        CHECK_EQ(parser.get(44), "150.25");
        CHECK_EQ(parser.get(60), "19700101-00:00:00.000");
    }
}
TEST_CASE(proto_fix_golden, OrderMassCancelRequest) {
    std::mt19937 random(123);
    Header h{"S", "T", 1, 0};
    for (unsigned run = 0; run < 25; ++run) {
        OrderMassCancelRequest m;
        char b[2048];
        m.client_order_id.assign("VALUE");
        m.request_type = '1';
        m.has_symbol = true;
        m.symbol.assign("VALUE");
        Parser<> parser;
        encode_and_parse(m, h, b, parser);
        CHECK_EQ(parser.get(11), "VALUE");
        CHECK_EQ(parser.get(530), "1");
        CHECK_EQ(parser.get(55), "VALUE");
    }
}
TEST_CASE(proto_fix_golden, ExecutionReport) {
    std::mt19937 random(123);
    Header h{"S", "T", 1, 0};
    for (unsigned run = 0; run < 25; ++run) {
        ExecutionReport m, d;
        char b[2048], again[2048];
        m.order_id.assign("VALUE");
        m.client_order_id.assign("VALUE");
        m.has_original_client_order_id = true;
        m.original_client_order_id.assign("VALUE");
        m.execution_id.assign("VALUE");
        m.execution_type = '4';
        m.order_status = '4';
        m.symbol.assign("VALUE");
        m.side = exsim::Side::SELL;
        m.quantity = random();
        m.price = 1502500;
        m.last_quantity = random();
        m.last_price = 1502500;
        m.leaves_quantity = random();
        m.cumulative_quantity = random();
        m.average_price = 1502500;
        m.has_reject_reason = true;
        m.reject_reason = random();
        m.has_text = true;
        m.text.assign("VALUE");
        m.transact_time = 0;
        Parser<> parser;
        auto n = encode_and_parse(m, h, b, parser);
        CHECK_EQ(parser.get(37), "VALUE");
        CHECK_EQ(parser.get(11), "VALUE");
        CHECK_EQ(parser.get(41), "VALUE");
        CHECK_EQ(parser.get(17), "VALUE");
        CHECK_EQ(parser.get(150), "4");
        CHECK_EQ(parser.get(39), "4");
        CHECK_EQ(parser.get(55), "VALUE");
        CHECK_EQ(parser.get(54), "2");
        check_uint(parser, 38, m.quantity);
        CHECK_EQ(parser.get(44), "150.25");
        check_uint(parser, 32, m.last_quantity);
        CHECK_EQ(parser.get(31), "150.25");
        check_uint(parser, 151, m.leaves_quantity);
        check_uint(parser, 14, m.cumulative_quantity);
        CHECK_EQ(parser.get(6), "150.25");
        check_uint(parser, 103, m.reject_reason);
        CHECK_EQ(parser.get(58), "VALUE");
        CHECK_EQ(parser.get(60), "19700101-00:00:00.000");
        check_redecode(parser, d, h, std::string_view(b, n));
        for (unsigned skip : {37U, 11U, 17U, 150U, 39U, 55U, 54U, 38U, 32U, 31U, 151U, 14U, 6U, 60U}) {
            Builder bad(again);
            bad.header('8', h);
            for (unsigned tag : {37, 11, 41, 17, 150, 39, 55, 54, 38, 44, 32, 31, 151, 14, 6, 103, 58, 60})
                if (tag != skip) bad.field(tag, parser.get(tag));
            auto bad_size = bad.finish();
            CHECK_EQ(decode(again, bad_size, d), Status::missing_field);
        }
    }
}
TEST_CASE(proto_fix_golden, OrderCancelReject) {
    std::mt19937 random(123);
    Header h{"S", "T", 1, 0};
    for (unsigned run = 0; run < 25; ++run) {
        OrderCancelReject m, d;
        char b[2048], again[2048];
        m.order_id.assign("VALUE");
        m.client_order_id.assign("VALUE");
        m.original_client_order_id.assign("VALUE");
        m.order_status = '4';
        m.response_to = '1';
        m.reason = random();
        m.has_text = run % 2 == 0;
        if (m.has_text) m.text.assign("VALUE");
        Parser<> parser;
        auto n = encode_and_parse(m, h, b, parser);
        CHECK_EQ(parser.get(37), "VALUE");
        CHECK_EQ(parser.get(11), "VALUE");
        CHECK_EQ(parser.get(41), "VALUE");
        CHECK_EQ(parser.get(39), "4");
        CHECK_EQ(parser.get(434), "1");
        check_uint(parser, 102, m.reason);
        CHECK_EQ(parser.has(58), m.has_text);
        if (m.has_text) CHECK_EQ(parser.get(58), "VALUE");
        check_redecode(parser, d, h, std::string_view(b, n));
        for (unsigned skip : {37U, 11U, 41U, 39U, 434U, 102U}) {
            Builder bad(again);
            bad.header('9', h);
            for (unsigned tag : {37, 11, 41, 39, 434, 102, 58})
                if (tag != skip && parser.has(tag)) bad.field(tag, parser.get(tag));
            auto bad_size = bad.finish();
            CHECK_EQ(decode(again, bad_size, d), Status::missing_field);
        }
    }
}
TEST_CASE(proto_fix_golden, OrderMassCancelReport) {
    std::mt19937 random(123);
    Header h{"S", "T", 1, 0};
    for (unsigned run = 0; run < 25; ++run) {
        OrderMassCancelReport m, d;
        char b[2048], again[2048];
        m.client_order_id.assign("VALUE");
        m.order_id.assign("VALUE");
        m.request_type = '1';
        m.response = '1';
        m.has_reject_reason = true;
        m.reject_reason = 1;
        m.total_affected_orders = random();
        Parser<> parser;
        auto n = encode_and_parse(m, h, b, parser);
        CHECK_EQ(parser.get(11), "VALUE");
        CHECK_EQ(parser.get(37), "VALUE");
        CHECK_EQ(parser.get(530), "1");
        CHECK_EQ(parser.get(531), "1");
        CHECK_EQ(parser.get(532), "1");
        check_uint(parser, 533, m.total_affected_orders);
        check_redecode(parser, d, h, std::string_view(b, n));
        for (unsigned skip : {11U, 37U, 530U, 531U, 533U}) {
            Builder bad(again);
            bad.header('r', h);
            for (unsigned tag : {11, 37, 530, 531, 532, 533})
                if (tag != skip) bad.field(tag, parser.get(tag));
            auto bad_size = bad.finish();
            CHECK_EQ(decode(again, bad_size, d), Status::missing_field);
        }
    }
}
TEST_CASE(proto_fix_golden, ExecutionReportWithoutPrice) {
    Header h{"S", "T", 1, 0};
    ExecutionReport m, d;
    char b[2048], again[2048];
    m.order_id.assign("1");
    m.client_order_id.assign("MKT");
    m.execution_id.assign("1");
    m.execution_type = 'C';
    m.order_status = 'C';
    m.symbol.assign("AAPL");
    m.side = exsim::Side::BUY;
    m.quantity = 10;
    m.has_price = false;
    Parser<> parser;
    auto n = encode_and_parse(m, h, b, parser);
    CHECK(!parser.has(44));
    CHECK_EQ(parser.get(150), "C");
    CHECK_EQ(parser.get(39), "C");
    REQUIRE_EQ(decode(parser, d), Status::ok);
    CHECK(!d.has_price);
    auto n2 = encode(d, h, again, sizeof again);
    CHECK_EQ(std::string_view(b, n), std::string_view(again, n2));
}
TEST_CASE(proto_fix_golden, BusinessMessageReject) {
    Header h{"S", "T", 7, 0};
    BusinessMessageReject m, d;
    char b[2048], again[2048];
    m.has_reference_sequence = true;
    m.reference_sequence = 5;
    m.reference_type.assign("AF");
    m.reason = 3;
    m.has_text = true;
    m.text.assign("unsupported");
    Parser<> parser;
    auto n = encode_and_parse(m, h, b, parser);
    CHECK_EQ(parser.get(35), "j");
    CHECK_EQ(parser.get(45), "5");
    CHECK_EQ(parser.get(372), "AF");
    CHECK(!parser.has(379));
    CHECK_EQ(parser.get(380), "3");
    CHECK_EQ(parser.get(58), "unsupported");
    check_redecode(parser, d, h, std::string_view(b, n));
    for (unsigned skip : {372U, 380U}) {
        Builder bad(again);
        bad.header('j', h);
        bad.field(45, parser.get(45));
        for (unsigned tag : {372, 380})
            if (tag != skip) bad.field(tag, parser.get(tag));
        auto bad_size = bad.finish();
        CHECK_EQ(decode(again, bad_size, d), Status::missing_field);
    }
}
