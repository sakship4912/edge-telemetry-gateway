#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <random>
#include <thread>
#include <vector>

#include "etg/gateway.hpp"

using namespace etg;
using Bytes = std::vector<std::uint8_t>;

namespace {

Bytes reading(std::uint16_t device, std::uint16_t seq, std::int32_t milli = 1000) {
    return encode(make_reading(device, seq, {1, milli}));
}

void append(Bytes& to, const Bytes& from) { to.insert(to.end(), from.begin(), from.end()); }

std::vector<Frame> parse(Parser& p, const Bytes& in) {
    std::vector<Frame> out;
    p.feed(in.data(), in.size(), [&](const Frame& f) { out.push_back(f); });
    return out;
}

Fd connect_to(std::uint16_t port) {
    Fd fd(socket(AF_INET, SOCK_STREAM, 0));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    EXPECT_EQ(connect(fd.get(), reinterpret_cast<sockaddr*>(&addr), sizeof addr), 0);
    return fd;
}

void send_all(const Fd& fd, const Bytes& data) {
    for (std::size_t sent = 0; sent < data.size();) {
        const ssize_t n = send(fd.get(), data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
        ASSERT_GT(n, 0);
        sent += static_cast<std::size_t>(n);
    }
}

void send_to(std::uint16_t port, const Bytes& data) { send_all(connect_to(port), data); }

bool wait_for_frames(const Gateway& g, std::uint64_t want) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (g.frames() < want) {
        if (std::chrono::steady_clock::now() > deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

}  // namespace

TEST(Crc16, MatchesPublishedCheckValue) {
    const Bytes in{'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    EXPECT_EQ(crc16(in.data(), in.size()), 0x29B1);
}

TEST(FrameCodec, NegativeReadingRoundTrips) {
    const auto r = decode_reading(make_reading(1, 1, {3, -40125}));
    ASSERT_TRUE(r);
    EXPECT_EQ(r->sensor, 3);
    EXPECT_EQ(r->milli, -40125);
}

TEST(FrameCodec, RejectsOversizedPayload) {
    Frame f;
    f.len = kMaxPayload + 1;
    EXPECT_THROW(encode(f), std::invalid_argument);
}

TEST(ParserTest, HandlesOneByteAtATime) {
    Parser p;
    std::vector<Frame> got;
    for (const auto b : reading(513, 65535, 21500))
        p.feed(&b, 1, [&](const Frame& f) { got.push_back(f); });
    ASSERT_EQ(got.size(), 1u);
    EXPECT_EQ(got[0].device, 513);
    EXPECT_EQ(got[0].seq, 65535);
    EXPECT_EQ(decode_reading(got[0])->milli, 21500);
}

TEST(ParserTest, HandlesSeveralFramesInOneRead) {
    Parser p;
    Bytes in;
    for (std::uint16_t i = 0; i < 10; ++i) append(in, reading(1, i));
    EXPECT_EQ(parse(p, in).size(), 10u);
}

TEST(ParserTest, AcceptsSmallestAndLargestFrames) {
    Parser p;
    Frame small, large;
    large.len = kMaxPayload;
    Bytes in = encode(small);
    append(in, encode(large));
    const auto got = parse(p, in);
    ASSERT_EQ(got.size(), 2u);
    EXPECT_EQ(got[1].len, kMaxPayload);
}

TEST(ParserTest, SkipsNoiseBeforeAFrame) {
    Parser p;
    Bytes in{0x00, 0xAA, 0xAA, 0x12, 0xAA, 0x55, 0xFF};  // includes false sync markers
    const auto noise = in.size();
    append(in, reading(1, 1));
    EXPECT_EQ(parse(p, in).size(), 1u);
    EXPECT_EQ(p.dropped_bytes(), noise);
}

TEST(ParserTest, DamagedFrameDoesNotHideTheNextOne) {
    Parser p;
    Bytes in = reading(1, 1);
    in[10] ^= 0xFF;
    append(in, reading(1, 2));
    const auto got = parse(p, in);
    ASSERT_EQ(got.size(), 1u);
    EXPECT_EQ(got[0].seq, 2);
    EXPECT_EQ(p.crc_errors(), 1u);
}

TEST(ParserTest, SurvivesRandomBytesThenRecovers) {
    Parser p;
    std::mt19937 rng(42);
    Bytes noise(200'000);
    for (auto& b : noise) b = static_cast<std::uint8_t>(rng());
    parse(p, noise);
    // A false header at the end can hold back at most one maximum-size frame.
    Bytes in(kMaxFrame, 0x00);
    append(in, reading(7, 9));
    const auto got = parse(p, in);
    ASSERT_FALSE(got.empty());
    EXPECT_EQ(got.back().device, 7);
}

TEST(DeviceStatsTest, CountsLostAndLateFrames) {
    DeviceStats s;
    for (const std::uint16_t seq : {1, 2, 5, 4, 5}) s.add(make_reading(1, seq, {1, 0}));
    EXPECT_EQ(s.lost, 2u);
    EXPECT_EQ(s.reordered, 2u);
}

TEST(DeviceStatsTest, SequenceWrapIsNotLoss) {
    DeviceStats s;
    for (const std::uint16_t seq : {65534, 65535, 0, 1}) s.add(make_reading(1, seq, {1, 0}));
    EXPECT_EQ(s.lost, 0u);
    EXPECT_EQ(s.reordered, 0u);
}

TEST(DeviceStatsTest, TracksMinMeanMax) {
    DeviceStats s;
    std::uint16_t seq = 0;
    for (const int v : {-5000, 1000, 10000}) s.add(make_reading(1, seq++, {1, v}));
    EXPECT_EQ(s.min_milli, -5000);
    EXPECT_EQ(s.max_milli, 10000);
    EXPECT_DOUBLE_EQ(s.mean(), 2.0);
}

TEST(DeviceStatsTest, CountsReadingsAboveLimitOnly) {
    DeviceStats s;
    std::uint16_t seq = 0;
    for (const int v : {27999, 28000, 28001}) s.add(make_reading(1, seq++, {1, v}));
    EXPECT_EQ(s.alerts, 1u);
}

TEST(DeviceStatsTest, HeartbeatsUseSequenceButAreNotReadings) {
    DeviceStats s;
    s.add(make_reading(1, 0, {1, 5000}));
    s.add(make_heartbeat(1, 1));
    s.add(make_reading(1, 2, {1, 7000}));
    EXPECT_EQ(s.heartbeats, 1u);
    EXPECT_EQ(s.readings, 2u);
    EXPECT_EQ(s.lost, 0u);
    EXPECT_DOUBLE_EQ(s.mean(), 6.0);
}

TEST(ParserTest, ParsesHeartbeat) {
    Parser p;
    const auto got = parse(p, encode(make_heartbeat(9, 3)));
    ASSERT_EQ(got.size(), 1u);
    EXPECT_EQ(got[0].type, kTypeHeartbeat);
    EXPECT_FALSE(decode_reading(got[0]));
}

TEST(BoundedQueueTest, PushWaitsWhileFull) {
    BoundedQueue<int> q(1);
    ASSERT_TRUE(q.push(1));
    std::atomic<bool> pushed{false};
    std::thread t([&] {
        q.push(2);
        pushed = true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_FALSE(pushed);
    EXPECT_EQ(q.pop(), 1);
    EXPECT_EQ(q.pop(), 2);
    t.join();
}

TEST(BoundedQueueTest, CloseDrainsThenEnds) {
    BoundedQueue<int> q(4);
    q.push(1);
    q.close();
    EXPECT_FALSE(q.push(2));
    EXPECT_EQ(q.pop(), 1);
    EXPECT_EQ(q.pop(), std::nullopt);
}

TEST(GatewayTest, ManyClientsKeepPerDeviceOrder) {
    Gateway g({0, 3, 16});  // small queues, so back-pressure is exercised
    g.start();
    constexpr int kClients = 8;
    constexpr int kFrames = 5000;
    std::vector<std::thread> clients;
    for (int c = 0; c < kClients; ++c) {
        clients.emplace_back([&, c] {
            Bytes data;
            for (int i = 0; i < kFrames; ++i)
                append(data, reading(static_cast<std::uint16_t>(c), static_cast<std::uint16_t>(i)));
            send_to(g.port(), data);
        });
    }
    for (auto& t : clients) t.join();
    ASSERT_TRUE(wait_for_frames(g, kClients * kFrames));
    g.stop();

    const auto all = g.snapshot();
    ASSERT_EQ(all.size(), static_cast<std::size_t>(kClients));
    for (const auto& [id, s] : all) {
        EXPECT_EQ(s.frames, static_cast<std::uint64_t>(kFrames)) << "device " << id;
        EXPECT_EQ(s.lost, 0u);
        EXPECT_EQ(s.reordered, 0u);
    }
}

TEST(GatewayTest, BadClientDoesNotAffectGoodClient) {
    Gateway g({0, 2, 16});
    g.start();
    send_to(g.port(), Bytes(10'000, 0xAA));
    send_to(g.port(), reading(5, 1));
    ASSERT_TRUE(wait_for_frames(g, 1));
    g.stop();
    EXPECT_EQ(g.snapshot().at(5).frames, 1u);
}

TEST(GatewayTest, ClosesSilentClient) {
    Gateway g({0, 1, 16, std::chrono::milliseconds(100)});
    g.start();
    const Fd client = connect_to(g.port());
    const timeval limit{5, 0};
    setsockopt(client.get(), SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    char byte;
    EXPECT_EQ(recv(client.get(), &byte, 1, 0), 0);  // 0 means the gateway hung up
    g.stop();
    EXPECT_EQ(g.idle_closed(), 1u);
}

TEST(GatewayTest, HeartbeatsKeepClientConnected) {
    Gateway g({0, 1, 16, std::chrono::milliseconds(500)});
    g.start();
    const Fd client = connect_to(g.port());
    for (std::uint16_t i = 0; i < 15; ++i) {  // 750 ms in total, longer than the timeout
        send_all(client, encode(make_heartbeat(1, i)));
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    EXPECT_TRUE(wait_for_frames(g, 15));
    EXPECT_EQ(g.idle_closed(), 0u);
}

TEST(GatewayTest, StopIsSafeToCallTwice) {
    Gateway g({0, 1, 1});
    g.start();
    g.stop();
    g.stop();
}
