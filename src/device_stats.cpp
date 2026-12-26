#include "etg/device_stats.hpp"

#include <algorithm>

namespace etg {

void DeviceStats::add(const Frame& f) {
    if (frames++ == 0) {
        last_seq_ = f.seq;
    } else {
        // Unsigned subtraction keeps working when seq wraps from 65535 to 0.
        const auto step = static_cast<std::uint16_t>(f.seq - last_seq_);
        if (step == 0 || step >= 0x8000) {
            ++reordered;
        } else {
            lost += step - 1u;
            last_seq_ = f.seq;
        }
    }

    if (f.type == kTypeHeartbeat) ++heartbeats;

    if (const auto r = decode_reading(f)) {
        min_milli = readings ? std::min(min_milli, r->milli) : r->milli;
        max_milli = readings ? std::max(max_milli, r->milli) : r->milli;
        sum_milli += r->milli;
        ++readings;
        if (r->milli > kAlertLimitMilli) ++alerts;
    }
}

double DeviceStats::mean() const {
    return readings ? static_cast<double>(sum_milli) / 1000.0 / static_cast<double>(readings) : 0.0;
}

}  // namespace etg
