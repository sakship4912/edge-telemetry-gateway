# Edge Telemetry Gateway

A Linux service in C++17 that collects readings from many devices over TCP, checks them, and keeps live statistics for each device. A small C11 program simulates the devices.

There is no real hardware here: the devices are simulated and the gateway listens on localhost only.

## How it works

```
sensor_sim (C) --TCP--> epoll thread --> parser --> bounded queue --> worker --> device stats
                                                    (one per worker, chosen by device ID)
```

- **Frame format:** `0xAA 0x55 | len | type | device | seq | payload | CRC-16`, big-endian.
- **Parser:** uses one fixed 42-byte buffer and no heap. After damaged data it drops one byte at a time until it finds the next valid frame.
- **Ordering:** all frames from one device go to the same worker, so sequence gaps can be counted reliably.
- **Overload:** queues have a fixed size. When one fills up, the gateway stops reading and TCP slows the senders down.

## Build and test

Needs Linux, CMake 3.16+, and GCC or Clang with C++17.

```sh
cmake -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
```

To check for memory errors or data races:

```sh
cmake -B build-asan -DSANITIZE=address,undefined && cmake --build build-asan -j && ctest --test-dir build-asan
cmake -B build-tsan -DSANITIZE=thread && cmake --build build-tsan -j && ctest --test-dir build-tsan
```

## Try it

```sh
./build/gateway 9000                      # terminal 1
./build/sensor_sim 9000 1 100000          # terminal 2: device 1, 100,000 frames
./build/sensor_sim 9000 2 100000 1000     # device 2, damages every 1,000th frame
```

Press Ctrl+C in terminal 1 to print the statistics. Device 2 shows 100 CRC errors but 99 lost frames, because its very last frame is damaged and no later frame reveals the gap.

## Limits

- No authentication or encryption, which is why it only listens on localhost.
- Data still in the network buffers when the gateway stops is not read.
- A full queue pauses reading for every device, not only the busy one.
- Statistics are kept in memory only.
