#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "etg/frame.hpp"

namespace etg {

// Turns a TCP byte stream back into frames.
//
// Uses one fixed buffer and never allocates. After a bad byte or a bad CRC it
// drops a single byte and looks for the next sync marker, so one damaged frame
// cannot swallow the good frame behind it.
class Parser {
public:
    template <typename OnFrame>
    void feed(const std::uint8_t* data, std::size_t size, OnFrame&& on_frame) {
        for (std::size_t i = 0; i < size; ++i) {
            // Never overflows: next() always consumes a complete frame, and no
            // frame is longer than the buffer.
            buf_[used_++] = data[i];
            Frame frame;
            while (next(frame)) on_frame(frame);
        }
    }

    std::uint64_t crc_errors() const { return crc_errors_; }
    std::uint64_t dropped_bytes() const { return dropped_bytes_; }

private:
    bool next(Frame& out);
    void consume(std::size_t n);
    void drop_one();

    std::array<std::uint8_t, kMaxFrame> buf_{};
    std::size_t used_ = 0;
    std::uint64_t crc_errors_ = 0;
    std::uint64_t dropped_bytes_ = 0;
};

}  // namespace etg
