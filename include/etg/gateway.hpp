#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "etg/bounded_queue.hpp"
#include "etg/device_stats.hpp"
#include "etg/parser.hpp"

namespace etg {

// Owns a file descriptor and closes it on destruction.
class Fd {
public:
    explicit Fd(int fd = -1) : fd_(fd) {}
    ~Fd();
    Fd(Fd&& other) noexcept;
    Fd& operator=(Fd&& other) noexcept;
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    int get() const { return fd_; }

private:
    int fd_;
};

struct Config {
    std::uint16_t port = 9000;  // 0 lets the kernel choose a free port
    std::size_t workers = 2;
    std::size_t queue_capacity = 1024;
    std::chrono::milliseconds idle_timeout{30000};  // 0 keeps silent clients forever
};

// One epoll thread reads every socket and parses frames. Frames are then
// handed to a worker chosen by device ID, so one device's frames stay in order.
class Gateway {
public:
    explicit Gateway(Config config);
    ~Gateway();

    void start();
    void stop();  // stops reading, lets workers finish queued frames, joins

    std::uint16_t port() const { return port_; }
    std::map<std::uint16_t, DeviceStats> snapshot() const;
    std::uint64_t frames() const { return frames_; }
    std::uint64_t crc_errors() const { return crc_errors_; }
    std::uint64_t idle_closed() const { return idle_closed_; }

private:
    using Clock = std::chrono::steady_clock;

    struct Connection {
        Fd fd;
        Parser parser;
        Clock::time_point last_data;
    };
    struct Worker {
        explicit Worker(std::size_t capacity) : queue(capacity) {}
        BoundedQueue<Frame> queue;
        mutable std::mutex mutex;  // guards stats against snapshot()
        std::unordered_map<std::uint16_t, DeviceStats> stats;
        std::thread thread;
    };

    void io_loop();
    void accept_all();
    void read_some(int fd);
    void close_idle();

    const std::chrono::milliseconds idle_timeout_;
    Fd listener_;
    Fd epoll_;
    Fd wake_;
    std::uint16_t port_ = 0;
    std::unordered_map<int, Connection> connections_;  // epoll thread only
    std::vector<std::unique_ptr<Worker>> workers_;
    std::thread io_;
    std::atomic<std::uint64_t> frames_{0};
    std::atomic<std::uint64_t> crc_errors_{0};
    std::atomic<std::uint64_t> idle_closed_{0};
};

}  // namespace etg
