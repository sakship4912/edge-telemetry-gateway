#include "etg/gateway.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace etg {
namespace {

int check(int result, const char* what) {
    if (result < 0) throw std::system_error(errno, std::generic_category(), what);
    return result;
}

void watch(int epoll, int fd) {
    epoll_event ev{};
    ev.events = EPOLLIN;
    ev.data.fd = fd;
    check(epoll_ctl(epoll, EPOLL_CTL_ADD, fd, &ev), "epoll_ctl");
}

}  // namespace

Fd::~Fd() {
    if (fd_ >= 0) ::close(fd_);
}
Fd::Fd(Fd&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
Fd& Fd::operator=(Fd&& other) noexcept {
    std::swap(fd_, other.fd_);
    return *this;
}

Gateway::Gateway(Config config) : idle_timeout_(config.idle_timeout) {
    if (config.workers == 0 || config.queue_capacity == 0)
        throw std::invalid_argument("workers and queue_capacity must be positive");
    if (config.idle_timeout.count() < 0)
        throw std::invalid_argument("idle_timeout must not be negative");

    listener_ = Fd(check(socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0), "socket"));
    const int on = 1;
    check(setsockopt(listener_.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on), "setsockopt");

    // Loopback only: the protocol has no authentication.
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(config.port);
    check(bind(listener_.get(), reinterpret_cast<sockaddr*>(&addr), sizeof addr), "bind");
    check(listen(listener_.get(), SOMAXCONN), "listen");
    socklen_t size = sizeof addr;
    check(getsockname(listener_.get(), reinterpret_cast<sockaddr*>(&addr), &size), "getsockname");
    port_ = ntohs(addr.sin_port);

    epoll_ = Fd(check(epoll_create1(EPOLL_CLOEXEC), "epoll_create1"));
    wake_ = Fd(check(eventfd(0, EFD_CLOEXEC), "eventfd"));
    watch(epoll_.get(), listener_.get());
    watch(epoll_.get(), wake_.get());

    for (std::size_t i = 0; i < config.workers; ++i)
        workers_.push_back(std::make_unique<Worker>(config.queue_capacity));
}

Gateway::~Gateway() { stop(); }

void Gateway::start() {
    for (auto& worker : workers_) {
        worker->thread = std::thread([w = worker.get()] {
            while (auto frame = w->queue.pop()) {
                std::lock_guard lock(w->mutex);
                w->stats[frame->device].add(*frame);
            }
        });
    }
    io_ = std::thread([this] { io_loop(); });
}

void Gateway::stop() {
    if (!io_.joinable()) return;
    check(eventfd_write(wake_.get(), 1), "eventfd_write");
    io_.join();
    for (auto& w : workers_) w->queue.close();
    for (auto& w : workers_) w->thread.join();
}

void Gateway::io_loop() {
    // Check for idle clients a few times per timeout, but at most once a second.
    const bool check_idle = idle_timeout_.count() > 0;
    const auto interval = std::clamp(idle_timeout_ / 4, std::chrono::milliseconds(1),
                                     std::chrono::milliseconds(1000));
    const int wait_ms = check_idle ? static_cast<int>(interval.count()) : -1;
    auto next_check = Clock::now() + interval;

    std::array<epoll_event, 64> events{};
    for (;;) {
        const int n = epoll_wait(epoll_.get(), events.data(), static_cast<int>(events.size()), wait_ms);
        if (n < 0) {
            if (errno == EINTR) continue;
            check(n, "epoll_wait");
        }
        for (int i = 0; i < n; ++i) {
            const int fd = events[static_cast<std::size_t>(i)].data.fd;
            if (fd == wake_.get()) return;
            if (fd == listener_.get()) accept_all();
            else read_some(fd);
        }
        if (check_idle && Clock::now() >= next_check) {
            close_idle();
            next_check = Clock::now() + interval;
        }
    }
}

void Gateway::accept_all() {
    for (;;) {
        const int raw = accept4(listener_.get(), nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (raw < 0) {
            if (errno == EINTR || errno == ECONNABORTED) continue;
            return;  // EAGAIN: no more waiting clients
        }
        Fd fd(raw);
        watch(epoll_.get(), raw);
        connections_.insert_or_assign(raw, Connection{std::move(fd), Parser{}, Clock::now()});
    }
}

// Reads once per wake-up. epoll is level-triggered, so leftover data wakes us
// again, and a busy client cannot starve the others.
void Gateway::read_some(int fd) {
    const auto it = connections_.find(fd);
    if (it == connections_.end()) return;

    std::array<std::uint8_t, 4096> buf;
    const ssize_t n = recv(fd, buf.data(), buf.size(), 0);
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
    if (n <= 0) {
        connections_.erase(it);  // closing the fd also removes it from epoll
        return;
    }

    it->second.last_data = Clock::now();
    Parser& parser = it->second.parser;
    const std::uint64_t errors_before = parser.crc_errors();
    parser.feed(buf.data(), static_cast<std::size_t>(n), [this](const Frame& frame) {
        workers_[frame.device % workers_.size()]->queue.push(frame);
        ++frames_;
    });
    crc_errors_ += parser.crc_errors() - errors_before;
}

void Gateway::close_idle() {
    const auto now = Clock::now();
    for (auto it = connections_.begin(); it != connections_.end();) {
        bool idle = now - it->second.last_data >= idle_timeout_;
        if (idle) {
            // A full queue may have kept us from reading. If data is waiting,
            // the client is not idle.
            std::uint8_t byte;
            idle = recv(it->first, &byte, 1, MSG_PEEK) < 0;
        }
        if (idle) {
            it = connections_.erase(it);
            ++idle_closed_;
        } else {
            ++it;
        }
    }
}

std::map<std::uint16_t, DeviceStats> Gateway::snapshot() const {
    std::map<std::uint16_t, DeviceStats> all;
    for (const auto& w : workers_) {
        std::lock_guard lock(w->mutex);
        all.insert(w->stats.begin(), w->stats.end());
    }
    return all;
}

}  // namespace etg
