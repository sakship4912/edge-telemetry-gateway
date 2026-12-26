#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <exception>

#include "etg/gateway.hpp"

int main(int argc, char** argv) {
    try {
        etg::Config config;
        if (argc > 1) {
            char* end = nullptr;
            const long port = std::strtol(argv[1], &end, 10);
            if (*end != '\0' || port < 0 || port > 65535) {
                std::fprintf(stderr, "usage: %s [port]\n", argv[0]);
                return 2;
            }
            config.port = static_cast<std::uint16_t>(port);
        }

        // Block the signals before any thread starts, so only sigwait sees them.
        sigset_t signals;
        sigemptyset(&signals);
        sigaddset(&signals, SIGINT);
        sigaddset(&signals, SIGTERM);
        pthread_sigmask(SIG_BLOCK, &signals, nullptr);

        etg::Gateway gateway(config);
        gateway.start();
        std::printf("listening on 127.0.0.1:%u, Ctrl+C to stop\n", gateway.port());
        std::fflush(stdout);

        int signal = 0;
        sigwait(&signals, &signal);
        gateway.stop();

        std::printf("%8s %10s %8s %8s %8s %8s %10s %10s %10s\n", "device", "frames", "lost",
                    "late", "beats", "alerts", "min", "mean", "max");
        for (const auto& [id, s] : gateway.snapshot())
            std::printf("%8u %10llu %8llu %8llu %8llu %8llu %10.3f %10.3f %10.3f\n", id,
                        static_cast<unsigned long long>(s.frames),
                        static_cast<unsigned long long>(s.lost),
                        static_cast<unsigned long long>(s.reordered),
                        static_cast<unsigned long long>(s.heartbeats),
                        static_cast<unsigned long long>(s.alerts), s.min_milli / 1000.0,
                        s.mean(), s.max_milli / 1000.0);
        std::printf("frames %llu, crc errors %llu, idle clients closed %llu\n",
                    static_cast<unsigned long long>(gateway.frames()),
                    static_cast<unsigned long long>(gateway.crc_errors()),
                    static_cast<unsigned long long>(gateway.idle_closed()));
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
