// CME SBE framing: iLink frames split or coalesced on TCP, MDP packets and
// group padding, group lengths, and exact PRICE9 conversion.

#include "test/framework/test.hpp"
#include "protocol/cme_sbe.hpp"

#include <array>
#include <string>
#include <vector>

using namespace exsim::protocol;
namespace cme = exsim::protocol::cme;

namespace {
// CME's MDP 3.0 SBE Decoding Example, schema 1 version 9, template 50.
// This fixture comes from the published packet, not our encoder.
// https://cmegroupclientsite.atlassian.net/wiki/spaces/EPICSANDBOX/pages/457638169
std::vector<char> limits_packet() {
    constexpr unsigned char bytes[] = {
        0xa6, 0xbb, 0x0a, 0x00, 0x5b, 0x19, 0x01, 0x72, 0x1e, 0xef, 0xa9, 0x16, 0x38, 0x00, 0x0b, 0x00, 0x32,
        0x00, 0x01, 0x00, 0x09, 0x00, 0x4b, 0x52, 0xe8, 0x71, 0x1e, 0xef, 0xa9, 0x16, 0x00, 0x00, 0x00, 0x20,
        0x00, 0x01, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f, 0x00, 0x90, 0xcd, 0x79, 0x2f, 0x08, 0x00,
        0x00, 0x00, 0xe4, 0x0b, 0x54, 0x02, 0x00, 0x00, 0x00, 0xf4, 0x15, 0x00, 0x00, 0x4d, 0x07, 0x00, 0x00};
    return {std::begin(bytes), std::end(bytes)};
}
}  // namespace

TEST_CASE(ilink_partial_and_coalesced_frames) {
    std::array<char, 64> bytes{};
    const std::array<char, 3> body{1, 2, 3};
    const auto size = cme::encode_ilink({3, 500, 8, 9}, body, bytes);
    REQUIRE_EQ(size, 15u);
    cme::MessageView message;
    for (std::size_t length = 0; length < size; ++length) {
        message.frame_size = 123;
        CHECK_EQ(cme::decode_ilink(std::span(bytes).first(length), message), Status::incomplete);
        CHECK_EQ(message.frame_size, 123u);
    }
    REQUIRE_EQ(cme::encode_ilink({3, 503, 8, 9}, body, std::span(bytes).subspan(size)), size);
    REQUIRE_EQ(cme::decode_ilink(bytes, message), Status::ok);
    CHECK_EQ(message.header.template_id, 500);
    REQUIRE_EQ(cme::decode_ilink(std::span(bytes).subspan(message.frame_size), message), Status::ok);
    CHECK_EQ(message.header.template_id, 503);
}

TEST_CASE(published_mdp_packet_and_group_padding) {
    const auto bytes = limits_packet();
    cme::MdpPacketView packet;
    REQUIRE_EQ(cme::decode_mdp_packet(bytes, packet), Status::ok);
    CHECK_EQ(packet.sequence, 703398u);
    CHECK_EQ(packet.sending_time, 1633099253939247451ull);
    cme::MessageView message;
    REQUIRE_EQ(cme::decode_mdp_message(packet.messages, message), Status::ok);
    CHECK_EQ(message.header.template_id, 50);
    CHECK_EQ(message.header.schema_id, 1);
    CHECK_EQ(message.header.version, 9);
    CHECK_EQ(message.header.block_length, 11);
    CHECK_EQ(cme::load_le<std::uint64_t>(message.root().data()), 1633099253937623627ull);
    cme::GroupView group;
    REQUIRE_EQ(cme::decode_group(message.trailing(), 32, group), Status::ok);
    REQUIRE_EQ(group.count, 1);
    REQUIRE_EQ(group.block_length, 32);
    const auto entry = group.entry(0);
    CHECK_EQ(cme::load_le<std::int64_t>(entry.data()), cme::kNullPrice9);
    CHECK_EQ(cme::load_le<std::int64_t>(entry.data() + 8), 9000000000000ll);
    CHECK_EQ(cme::load_le<std::int32_t>(entry.data() + 24), 5620);
    CHECK_EQ(cme::load_le<std::uint32_t>(entry.data() + 28), 1869u);
    CHECK(group.entry(1).empty());
    CHECK_EQ(group.encoded_size, message.trailing().size());
    std::vector<char> encoded(bytes.size());
    REQUIRE_EQ(cme::encode_mdp_packet(packet.sequence, packet.sending_time, packet.messages, encoded), bytes.size());
    CHECK_EQ(encoded, bytes);
    std::vector<char> encoded_message(message.frame_size);
    REQUIRE_EQ(cme::encode_mdp_message(message.header, message.body, encoded_message), message.frame_size);
    CHECK_EQ(std::string_view(encoded_message.data(), encoded_message.size()),
             std::string_view(packet.messages.data(), packet.messages.size()));
}

TEST_CASE(group_checks_lengths_and_uses_acting_stride) {
    std::array<char, 15> bytes{};
    cme::store_le(bytes.data(), std::uint16_t{6});
    bytes[2] = 2;
    bytes[3] = 11;
    bytes[9] = 22;
    cme::GroupView group;
    REQUIRE_EQ(cme::decode_group(bytes, 4, group), Status::ok);
    CHECK_EQ(group.entry(1).front(), 22);
    CHECK_EQ(group.entry(1).size(), 6u);
    for (std::size_t length = 0; length < bytes.size(); ++length)
        CHECK_EQ(cme::decode_group(std::span(bytes).first(length), 4, group), Status::incomplete);
    CHECK_EQ(cme::decode_group(bytes, 7, group), Status::invalid_length);
    bytes[2] = 0;
    REQUIRE_EQ(cme::decode_group(bytes, 4, group), Status::ok);
    CHECK(group.entries.empty());
    CHECK_EQ(group.encoded_size, 3u);
}

TEST_CASE(price9_exact_conversion_and_boundaries) {
    exsim::Price price = 123;
    CHECK(!cme::price_from_price9(cme::kNullPrice9, price));
    CHECK_EQ(price, 123);
    CHECK(!cme::price_from_price9(100001, price));
    CHECK(!cme::price_from_price9(-100001, price));
    REQUIRE(cme::price_from_price9(-1250000000, price));
    CHECK_EQ(price, -12500);
    std::int64_t mantissa = 321;
    CHECK(!cme::price_to_price9(INT64_MAX, mantissa));
    CHECK(!cme::price_to_price9(INT64_MIN, mantissa));
    CHECK_EQ(mantissa, 321);
    for (const auto value : {INT64_MIN / 100000, INT64_MAX / 100000, std::int64_t{0}, std::int64_t{-1}}) {
        REQUIRE(cme::price_to_price9(value, mantissa));
        REQUIRE(cme::price_from_price9(mantissa, price));
        CHECK_EQ(price, value);
    }
    CHECK(!cme::price_to_price9(INT64_MAX / 100000 + 1, mantissa));
    CHECK(!cme::price_to_price9(INT64_MIN / 100000 - 1, mantissa));
}
