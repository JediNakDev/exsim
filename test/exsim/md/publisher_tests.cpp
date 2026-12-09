// MarketDataPublisher heartbeats after a silence.

#include <engine/matching_engine.hpp>
#include <md/itch_publisher.hpp>
#include <test/exsim/md/md_test_support.hpp>
#include <test/framework/test.hpp>

using namespace exsim;
using namespace exsim::mdtest;

namespace {

md::PublisherConfig small_config() {
    md::PublisherConfig config;
    config.max_instruments = 4;
    config.retransmit_buffer_messages = 4096;
    config.noii_interval_ns = 0;
    return config;
}

struct PublisherFixture {
    EngineConfig engine_config{4, 1024};
    MatchingEngine engine{engine_config};
    EventBuffer events{required_event_capacity(engine_config)};
    std::deque<Bytes> packets;
    md::MarketDataPublisher<PacketQueueSink> publisher;

    explicit PublisherFixture(md::PublisherConfig config) : publisher(config, PacketQueueSink{&packets}) {
        REQUIRE(engine.add_instrument(test_instrument("AAA")) != 0);
        REQUIRE(publisher.add_instruments_from(engine) == md::PublishStatus::Ok);
    }

    md::PublishStatus submit(const Command& command) {
        events.clear();
        REQUIRE(engine.handle(command, events) == HandleResult::Applied);
        return publisher.on_events(events);
    }
};

}  // namespace

TEST_CASE(md_publisher, heartbeat_after_silence_does_not_consume_sequences) {
    md::PublisherConfig config = small_config();
    config.heartbeat_interval_ns = 1'000;
    PublisherFixture fixture(config);
    REQUIRE(fixture.publisher.start_session(100) == md::PublishStatus::Ok);
    fixture.packets.clear();
    CHECK(fixture.publisher.poll(1'099, fixture.engine) == md::PublishStatus::Ok);
    CHECK(fixture.packets.empty());
    CHECK(fixture.publisher.poll(1'100, fixture.engine) == md::PublishStatus::Ok);
    REQUIRE_EQ(fixture.packets.size(), 1u);
    DecodedPacket heartbeat = decode_packet(fixture.packets[0]);
    CHECK_EQ(heartbeat.count, 0u);
    CHECK_EQ(heartbeat.sequence, 5u);
    CHECK_EQ(fixture.packets[0].size(), md::kMoldHeaderSize);

    // A data packet restarts the silence timer.
    REQUIRE(fixture.submit(limit_order(1'500, 1, 1, 1, Side::BUY, 1'000'000, 10)) == md::PublishStatus::Ok);
    CHECK(fixture.publisher.poll(2'499, fixture.engine) == md::PublishStatus::Ok);
    CHECK_EQ(fixture.packets.size(), 2u);
    CHECK(fixture.publisher.poll(2'500, fixture.engine) == md::PublishStatus::Ok);
    REQUIRE_EQ(fixture.packets.size(), 3u);
    heartbeat = decode_packet(fixture.packets[2]);
    CHECK_EQ(heartbeat.count, 0u);
    CHECK_EQ(heartbeat.sequence, 6u);
    // A clock that goes backwards never fires the timer.
    CHECK(fixture.publisher.poll(10, fixture.engine) == md::PublishStatus::Ok);
    CHECK_EQ(fixture.packets.size(), 3u);
    CHECK_EQ(fixture.publisher.stats().heartbeats_sent, 2u);
}
