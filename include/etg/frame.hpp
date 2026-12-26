// Wire format (all multi-byte fields are big-endian):
//
//   0xAA 0x55 | len u8 | type u8 | device u16 | seq u16 | payload[len] | crc u16
//
// The CRC covers everything from `len` to the end of the payload.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace etg {

constexpr std::uint8_t kSync0 = 0xAA;
constexpr std::uint8_t kSync1 = 0x55;
constexpr std::size_t kHeaderSize = 8;  // sync, len, type, device, seq
constexpr std::size_t kCrcSize = 2;
constexpr std::size_t kMaxPayload = 32;
constexpr std::size_t kMaxFrame = kHeaderSize + kMaxPayload + kCrcSize;

constexpr std::uint8_t kTypeReading = 0x01;
constexpr std::uint8_t kTypeHeartbeat = 0x02;  // no payload, means "still alive"

struct Frame {
    std::uint8_t type = 0;
    std::uint16_t device = 0;
    std::uint16_t seq = 0;
    std::uint8_t len = 0;
    std::array<std::uint8_t, kMaxPayload> payload{};
};

struct Reading {
    std::uint8_t sensor = 0;
    std::int32_t milli = 0;  // value * 1000, so no floats go over the wire
};

// CRC-16/CCITT-FALSE: polynomial 0x1021, initial value 0xFFFF.
std::uint16_t crc16(const std::uint8_t* data, std::size_t size);

std::vector<std::uint8_t> encode(const Frame& frame);
Frame make_reading(std::uint16_t device, std::uint16_t seq, Reading reading);
Frame make_heartbeat(std::uint16_t device, std::uint16_t seq);
std::optional<Reading> decode_reading(const Frame& frame);

}  // namespace etg
