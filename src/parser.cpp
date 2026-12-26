#include "etg/parser.hpp"

#include <algorithm>
#include <cstring>

namespace etg {

void Parser::consume(std::size_t n) {
    std::memmove(buf_.data(), buf_.data() + n, used_ - n);
    used_ -= n;
}

void Parser::drop_one() {
    consume(1);
    ++dropped_bytes_;
}

bool Parser::next(Frame& out) {
    while (used_ > 0) {
        if (buf_[0] != kSync0 || (used_ > 1 && buf_[1] != kSync1) ||
            (used_ > 2 && buf_[2] > kMaxPayload)) {
            drop_one();
            continue;
        }
        if (used_ < 3) return false;

        const std::size_t len = buf_[2];
        const std::size_t total = kHeaderSize + len + kCrcSize;
        if (used_ < total) return false;

        const std::uint16_t want =
            static_cast<std::uint16_t>((buf_[total - 2] << 8) | buf_[total - 1]);
        if (crc16(buf_.data() + 2, total - 4) != want) {
            ++crc_errors_;
            drop_one();
            continue;
        }

        out.len = buf_[2];
        out.type = buf_[3];
        out.device = static_cast<std::uint16_t>((buf_[4] << 8) | buf_[5]);
        out.seq = static_cast<std::uint16_t>((buf_[6] << 8) | buf_[7]);
        std::copy_n(buf_.begin() + kHeaderSize, len, out.payload.begin());
        consume(total);
        return true;
    }
    return false;
}

}  // namespace etg
