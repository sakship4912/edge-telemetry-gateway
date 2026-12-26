#pragma once

#include <cstdint>

#include "etg/frame.hpp"

namespace etg {

// Readings above this are counted as alerts (28.0 degrees).
constexpr std::int32_t kAlertLimitMilli = 28000;

// Running totals for one device. Not thread-safe: each device belongs to one
// worker thread.
struct DeviceStats {
    std::uint64_t frames = 0;
    std::uint64_t lost = 0;       // gaps in the sequence number
    std::uint64_t reordered = 0;  // duplicates and late frames
    std::uint64_t heartbeats = 0;
    std::uint64_t readings = 0;
    std::uint64_t alerts = 0;  // readings above kAlertLimitMilli
    std::int32_t min_milli = 0;
    std::int32_t max_milli = 0;
    std::int64_t sum_milli = 0;

    void add(const Frame& frame);
    double mean() const;

private:
    std::uint16_t last_seq_ = 0;
};

}  // namespace etg
