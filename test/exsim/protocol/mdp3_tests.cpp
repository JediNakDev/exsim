#include "protocol/mdp3.hpp"
#include "test/exsim/protocol/mdp3_decode.hpp"
#include "test/framework/test.hpp"

#include <vector>

namespace mdp = exsim::protocol::mdp3;
namespace cme = exsim::protocol::cme;
using exsim::protocol::Status;

TEST_CASE(proto_mdp3, bounded_group_counts_and_no_writes_on_failure) {
    std::vector<mdp::BookEntry> entries(256);
    std::vector<char> output(9000, 'x');
    CHECK_EQ(mdp::encode_book(1, 0, entries, output), 0u);
    CHECK_EQ(output[0], 'x');
    entries.resize(255);
    REQUIRE_EQ(mdp::encode_book(1, 0, entries, output), 8192u);
    output.assign(output.size(), 'x');
    CHECK_EQ(mdp::encode_book(1, 0, entries, std::span(output).first(8191)), 0u);
    CHECK_EQ(output[0], 'x');
    CHECK_EQ(output[8191], 'x');
    std::array<mdp::TradeOrder, 256> orders{};
    CHECK_EQ(mdp::encode_trades(1, 0, {}, orders, output), 0u);
    CHECK_EQ(output[0], 'x');
    std::array<mdp::SnapshotEntry, 256> levels{};
    CHECK_EQ(mdp::encode_snapshot({}, levels, output), 0u);
    CHECK_EQ(output[0], 'x');
    std::array<char, 10> heartbeat{};
    REQUIRE_EQ(mdp::encode_heartbeat(heartbeat), 10u);
    cme::MessageView frame;
    REQUIRE_EQ(cme::decode_mdp_message(heartbeat, frame), Status::ok);
    CHECK_EQ(frame.header.template_id, 12);
    CHECK(frame.body.empty());
}

TEST_CASE(proto_mdp3, book46_schema13_golden) {
    mdp::BookEntry entry;
    entry.price = 100000000000ll;
    entry.quantity = 10;
    entry.security_id = 894923;
    entry.report_sequence = 1;
    entry.order_count = 2;
    entry.level = 1;
    const std::array entries{entry};
    std::array<char, 64> bytes{};
    REQUIRE_EQ(mdp::encode_book(1, mdp::kEndOfEvent, entries, bytes), bytes.size());
    // Packed from the pinned XML offsets, including root alignment padding,
    // optional TradeableSize and the empty eight-byte order group header.
    constexpr unsigned char expected[] = {
        0x40, 0,    0x0b, 0,    0x2e, 0,    1,    0, 0x0d, 0, 1, 0, 0,    0,    0,    0, 0, 0, 0x80, 0, 0, 0x20, 0, 1,
        0,    0xe8, 0x76, 0x48, 0x17, 0,    0,    0, 0x0a, 0, 0, 0, 0xcb, 0xa7, 0x0d, 0, 1, 0, 0,    0, 2, 0,    0, 0,
        1,    0,    0x30, 0xff, 0xff, 0xff, 0x7f, 0, 0x18, 0, 0, 0, 0,    0,    0,    0};
    static_assert(sizeof expected == bytes.size());
    for (std::size_t i = 0; i < bytes.size(); ++i) CHECK_EQ(static_cast<unsigned char>(bytes[i]), expected[i]);
    cme::MessageView frame;
    REQUIRE_EQ(cme::decode_mdp_message(bytes, frame), Status::ok);
    mdp::IncrementalView message;
    REQUIRE_EQ(mdp::decode_incremental(frame, message), Status::ok);
    CHECK_EQ(message.transact_time, 1u);
    CHECK_EQ(message.event_indicator, mdp::kEndOfEvent);
    CHECK_EQ(message.entries.count, 1);
    CHECK_EQ(message.orders.count, 0);
    CHECK_EQ(message.orders.block_length, 24);
}
