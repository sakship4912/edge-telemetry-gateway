#include "etg/frame.hpp"

#include <stdexcept>

namespace etg {

std::uint16_t crc16(const std::uint8_t* data, std::size_t size) {
    std::uint16_t crc = 0xFFFF;
    for (std::size_t i = 0; i < size; ++i) {
        crc = static_cast<std::uint16_t>(crc ^ (data[i] << 8));
        for (int bit = 0; bit < 8; ++bit) {
            const bool top = (crc & 0x8000) != 0;
            crc = static_cast<std::uint16_t>(crc << 1);
            if (top) crc ^= 0x1021;
        }
    }
    return crc;
}

std::vector<std::uint8_t> encode(const Frame& f) {
    if (f.len > kMaxPayload) throw std::invalid_argument("payload too long");
    std::vector<std::uint8_t> out{
        kSync0, kSync1, f.len, f.type,
        static_cast<std::uint8_t>(f.device >> 8), static_cast<std::uint8_t>(f.device),
        static_cast<std::uint8_t>(f.seq >> 8), static_cast<std::uint8_t>(f.seq)};
    out.insert(out.end(), f.payload.begin(), f.payload.begin() + f.len);
    const std::uint16_t crc = crc16(out.data() + 2, out.size() - 2);
    out.push_back(static_cast<std::uint8_t>(crc >> 8));
    out.push_back(static_cast<std::uint8_t>(crc));
    return out;
}

Frame make_reading(std::uint16_t device, std::uint16_t seq, Reading r) {
    Frame f;
    f.type = kTypeReading;
    f.device = device;
    f.seq = seq;
    f.len = 5;
    const auto v = static_cast<std::uint32_t>(r.milli);
    f.payload[0] = r.sensor;
    for (int i = 0; i < 4; ++i)
        f.payload[1 + i] = static_cast<std::uint8_t>(v >> (24 - 8 * i));
    return f;
}

Frame make_heartbeat(std::uint16_t device, std::uint16_t seq) {
    Frame f;
    f.type = kTypeHeartbeat;
    f.device = device;
    f.seq = seq;
    return f;
}

std::optional<Reading> decode_reading(const Frame& f) {
    if (f.type != kTypeReading || f.len != 5) return std::nullopt;
    std::uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v = (v << 8) | f.payload[1 + i];
    return Reading{f.payload[0], static_cast<std::int32_t>(v)};
}

}  // namespace etg
