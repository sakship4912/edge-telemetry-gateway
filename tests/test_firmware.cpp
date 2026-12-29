// Checks the firmware's C code against the gateway's C++ code.
#include <gtest/gtest.h>

#include <vector>

#include "etg/parser.hpp"
#include "telemetry.h"

TEST(Firmware, ReadingIsDecodedByTheGateway) {
    uint8_t raw[READING_SIZE];
    ASSERT_EQ(fw_build_reading(raw, 7, 513, -1500), sizeof raw);
    std::vector<etg::Frame> frames;
    etg::Parser parser;
    parser.feed(raw, sizeof raw, [&](const etg::Frame& f) { frames.push_back(f); });
    ASSERT_EQ(frames.size(), 1u);
    EXPECT_EQ(frames[0].device, 7);
    EXPECT_EQ(frames[0].seq, 513);
    const auto reading = etg::decode_reading(frames[0]);
    ASSERT_TRUE(reading);
    EXPECT_EQ(reading->milli, -1500);
}

TEST(Firmware, HeartbeatMatchesTheGatewayEncoder) {
    uint8_t raw[HEARTBEAT_SIZE];
    ASSERT_EQ(fw_build_heartbeat(raw, 7, 9), sizeof raw);
    EXPECT_EQ(std::vector<uint8_t>(raw, raw + sizeof raw), etg::encode(etg::make_heartbeat(7, 9)));
}

TEST(Firmware, RingKeepsOrderWhenIndexesWrap) {
    Ring ring{};
    ring.head = ring.tail = UINT32_MAX - 5;  // about to pass 2^32
    uint8_t next = 0;
    for (int round = 0; round < 100; ++round) {
        const uint8_t in[3] = {next, uint8_t(next + 1), uint8_t(next + 2)};
        ASSERT_TRUE(ring_put(&ring, in, 3));
        for (int i = 0; i < 3; ++i) {
            uint8_t out = 0;
            ASSERT_TRUE(ring_get(&ring, &out));
            ASSERT_EQ(out, next++);
        }
    }
    uint8_t out;
    EXPECT_FALSE(ring_get(&ring, &out));
}

TEST(Firmware, FullRingRejectsTheWholeFrame) {
    Ring ring{};
    const std::vector<uint8_t> most(RING_SIZE - 4, 1);
    ASSERT_TRUE(ring_put(&ring, most.data(), most.size()));
    const uint8_t frame[5] = {};
    EXPECT_FALSE(ring_put(&ring, frame, 5));
    EXPECT_EQ(ring.head, most.size());  // nothing was added
    EXPECT_TRUE(ring_put(&ring, frame, 4));
}
