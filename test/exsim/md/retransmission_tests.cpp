// RetransmissionRing and RetransmissionServer: ring rules and edges, count
// and payload caps.

#include <md/retransmission_server.hpp>
#include <test/exsim/md/md_test_support.hpp>
#include <test/framework/test.hpp>

#include <bit>
#include <stdexcept>
#include <string>

using namespace exsim;
using namespace exsim::mdtest;

namespace {

// A recognisable message of `length` bytes for `sequence`.
Bytes fake_message(std::uint64_t sequence, std::size_t length = 12) {
    Bytes message(length, static_cast<char>('a' + sequence % 26));
    message[0] = 'S';
    return message;
}

void fill_ring(md::RetransmissionRing& ring, std::uint64_t first, std::uint64_t last, std::size_t length = 12) {
    for (std::uint64_t sequence = first; sequence <= last; ++sequence)
        REQUIRE(ring.append(sequence, fake_message(sequence, length)));
}

Bytes request_bytes(std::string_view session, std::uint64_t sequence, std::uint16_t count) {
    protocol::moldudp64::Request request;
    md::MoldSessionName name{};
    REQUIRE(md::make_mold_session_name(session, name));
    request.session = name;
    request.sequence = sequence;
    request.count = count;
    Bytes bytes(md::kMoldHeaderSize);
    REQUIRE_EQ(protocol::moldudp64::encode(request, bytes.data(), bytes.size()), md::kMoldHeaderSize);
    return bytes;
}

struct Responses {
    std::deque<Bytes> packets;
    md::RetransmitResult ask(md::RetransmissionServer& server, const Bytes& request) {
        return server.answer(request, PacketQueueSink{&packets});
    }
};

}  // namespace

TEST_CASE(md_retransmission, ring_append_rules) {
    bool threw = false;
    try {
        md::RetransmissionRing empty(0);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);

    md::RetransmissionRing ring(4);
    CHECK_EQ(ring.oldest_sequence(), 0u);
    CHECK_EQ(ring.newest_sequence(), 0u);
    CHECK(ring.find(1).empty());
    CHECK(!ring.append(0, fake_message(0)));
    CHECK(!ring.append(1, Bytes{}));
    CHECK(!ring.append(1, Bytes(md::kMaxItchMessageSize + 1, 'x')));
    CHECK(ring.append(1, Bytes(md::kMaxItchMessageSize, 'x')));
    CHECK(!ring.append(3, fake_message(3)));  // not consecutive
    CHECK(!ring.append(1, fake_message(1)));
    CHECK(ring.append(2, fake_message(2)));
    CHECK_EQ(ring.oldest_sequence(), 1u);
    CHECK_EQ(ring.newest_sequence(), 2u);

    // A ring may start at any sequence (the first append fixes it). The
    // capacity is rounded up to a power of two: 3 holds 4 messages.
    md::RetransmissionRing late(3);
    CHECK_EQ(late.capacity(), 4u);
    fill_ring(late, 100, 105);
    CHECK_EQ(late.oldest_sequence(), 102u);
    CHECK_EQ(late.newest_sequence(), 105u);
    CHECK(late.find(101).empty());
    CHECK_EQ(hex_of(late.find(102)), hex_of(fake_message(102)));
    CHECK_EQ(hex_of(late.find(105)), hex_of(fake_message(105)));
    CHECK(late.find(106).empty());
}

TEST_CASE(md_retransmission, ring_edges_clip_or_refuse) {
    md::RetransmissionRing ring(4);
    md::RetransmissionServer server(ring, {});
    Responses responses;
    CHECK(responses.ask(server, request_bytes("EXSIM", 1, 1)).status == md::RetransmitStatus::NotYetPublished);

    fill_ring(ring, 1, 10);  // holds 7..10
    md::RetransmitResult result = responses.ask(server, request_bytes("EXSIM", 7, 10));
    CHECK(result.status == md::RetransmitStatus::Answered);
    CHECK_EQ(result.message_count, 4u);  // clipped to the newest
    REQUIRE_EQ(responses.packets.size(), 1u);
    CHECK_EQ(decode_packet(responses.packets[0]).count, 4u);
    CHECK_EQ(decode_packet(responses.packets[0]).sequence, 7u);

    // First message already evicted: nothing, even though 7..8 are held.
    CHECK(responses.ask(server, request_bytes("EXSIM", 6, 3)).status == md::RetransmitStatus::OutsideRing);
    CHECK(responses.ask(server, request_bytes("EXSIM", 1, 65535)).status == md::RetransmitStatus::OutsideRing);
    CHECK(responses.ask(server, request_bytes("EXSIM", 11, 1)).status == md::RetransmitStatus::NotYetPublished);
    result = responses.ask(server, request_bytes("EXSIM", 10, 1));
    CHECK(result.status == md::RetransmitStatus::Answered);
    CHECK_EQ(result.message_count, 1u);
    CHECK_EQ(responses.packets.size(), 2u);
}

TEST_CASE(md_retransmission, caps_count_and_payload) {
    md::RetransmissionRing ring(64);
    fill_ring(ring, 1, 40, 30);
    md::RetransmissionConfig config;
    config.max_messages_per_response = 3;
    md::RetransmissionServer counted(ring, config);
    Responses responses;
    md::RetransmitResult result = responses.ask(counted, request_bytes("EXSIM", 5, 10));
    CHECK(result.status == md::RetransmitStatus::Answered);
    CHECK_EQ(result.message_count, 3u);

    // 20 + 2 * (2 + 30) = 84 <= 100 < 116: two messages per response.
    config = {};
    config.max_payload = 100;
    md::RetransmissionServer sized(ring, config);
    responses.packets.clear();
    result = responses.ask(sized, request_bytes("EXSIM", 5, 10));
    CHECK_EQ(result.message_count, 2u);
    REQUIRE_EQ(responses.packets.size(), 1u);
    CHECK_LE(responses.packets[0].size(), 100u);
    const DecodedPacket decoded = decode_packet(responses.packets[0]);
    REQUIRE_EQ(decoded.messages.size(), 2u);
    CHECK_EQ(decoded.messages[1].sequence, 6u);
    CHECK_EQ(hex_of(decoded.messages[1].bytes), hex_of(fake_message(6, 30)));
}
