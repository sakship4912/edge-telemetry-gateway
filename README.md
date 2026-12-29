# Edge Telemetry Gateway

A Linux service in C++17 that collects readings from many devices over TCP, checks them, and keeps live statistics for each device. The readings come from a small C11 simulator or from bare-metal C firmware running on an emulated Arm Cortex-M3 board.

There is no real hardware here: the board runs in QEMU, its temperature values are generated, and the gateway listens on localhost only.

The requirements, design and test plan are in [docs/DESIGN.md](docs/DESIGN.md).

## How it works

```
firmware on QEMU --UART over TCP--+
                                  v
sensor_sim (C) ------TCP------> epoll thread --> parser --> bounded queue --> worker --> device stats
                                                          (one per worker, chosen by device ID)
```

- **Frame format:** `0xAA 0x55 | len | type | device | seq | payload | CRC-16`, big-endian.
- **Parser:** uses one fixed 42-byte buffer and no heap. After damaged data it drops one byte at a time until it finds the next valid frame.
- **Ordering:** all frames from one device go to the same worker, so sequence gaps can be counted reliably.
- **Heartbeats:** devices send a small "still alive" frame after every 1,000 readings. It uses the same sequence numbers but is counted separately.
- **Alerts:** readings above 28.0 degrees are counted for each device.
- **Silent clients:** a connection that sends nothing for 30 seconds is closed. `Config::idle_timeout` changes this.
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
./build/sensor_sim 9000 1 100000          # terminal 2: device 1, 100,000 readings
./build/sensor_sim 9000 2 100000 1000     # device 2, damages every 1,000th reading
```

Press Ctrl+C in terminal 1 to print the statistics:

```
  device     frames     lost     late    beats   alerts        min       mean        max
       1     100100        0        0      100    19000     20.000     24.950     29.900
       2     100000      100        0      100    18900     20.000     24.945     29.900
frames 200100, crc errors 100, idle clients closed 0
```

Device 2 lost exactly the 100 readings that were damaged. Each device also sent 100 heartbeats.

## Firmware

`firmware/` runs on the Arm MPS2 AN385 board (Cortex-M3, 25 MHz) with no operating system and no heap. The build is about 0.7 KB of flash and 0.3 KB of RAM, plus the stack.

- `startup.c` and `mps2_an385.ld`: vector table, reset code and memory layout.
- `main.c`: a 1 ms timer interrupt, an interrupt-driven UART and a watchdog that restarts a stuck board.
- `telemetry.c`: frame building and the byte queue. It is also compiled for Linux, where the unit tests check it against the gateway's parser.

```sh
sudo apt-get install gcc-arm-none-eabi libnewlib-arm-none-eabi qemu-system-arm
firmware/test_e2e.sh      # needs build/gateway; takes about 15 seconds
```

The script runs the board against the gateway, expects 505 frames with none lost, then hangs the firmware on purpose and checks that the watchdog resets the board.

## Limits

- The firmware has only run in QEMU, which does not copy real timing, power use or electrical faults.

- No authentication or encryption, which is why it only listens on localhost.
- Data still in the network buffers when the gateway stops is not read.
- A full queue pauses reading for every device, not only the busy one.
- Statistics are kept in memory only.
- The alert limit is the same for every device.

