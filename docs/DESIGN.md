# Design: firmware to gateway telemetry

## Requirements

| ID | Requirement | Checked by |
|---|---|---|
| R1 | The board sends one reading every 10 ms and one heartbeat every 100 readings | `test_e2e.sh`, step 1 |
| R2 | The gateway detects damaged frames and recovers at the next good one | `tests/test_etg.cpp` |
| R3 | Lost frames are visible at the gateway | `tests/test_etg.cpp` |
| R4 | A full transmit queue never sends part of a frame | `Firmware.FullRingRejectsTheWholeFrame` |
| R5 | A stuck board restarts within about 1 second | `test_e2e.sh`, step 2 (reset checked, exact time not measured) |
| R6 | Firmware and gateway agree on the frame format | `Firmware.ReadingIsDecodedByTheGateway`, `Firmware.HeartbeatMatchesTheGatewayEncoder` |

## Frame format

All fields are big-endian. The CRC is CRC-16/CCITT-FALSE over `len` to the end of the payload.

| Bytes | Field | Value |
|---|---|---|
| 0-1 | sync | `AA 55` |
| 2 | len | payload size, at most 32 |
| 3 | type | 1 reading, 2 heartbeat |
| 4-5 | device | device ID |
| 6-7 | seq | increases by one per frame, wraps at 65535 |
| 8... | payload | reading: sensor ID (1 byte), value x 1000 (signed, 4 bytes) |
| last 2 | crc | CRC-16 |

## Firmware

| Part | Runs in | Job |
|---|---|---|
| Main loop | thread mode | sleeps with `wfi`, reloads the watchdog, builds frames, queues them |
| SysTick | interrupt, every 1 ms | counts ticks |
| UART0 transmit | interrupt, after each byte | sends the next queued byte |
| Watchdog | hardware | first timeout (0.5 s) raises an NMI, the second resets the board |

**Shared data.** The byte queue has one writer (main loop) and one reader (interrupt), each changing only its own index. The main loop turns interrupts off for a few instructions only when it starts an idle UART, because both sides touch `tx_busy` there.

**Memory.** Nothing is allocated at run time. The queue is 256 bytes, about 17 readings.

## Decisions

| Choice | Reason | Cost |
|---|---|---|
| Interrupt-driven UART, not polling | The CPU can sleep while bytes go out | Shared state needs care |
| Drop a whole frame when the queue is full | The timing stays steady and the gateway sees the gap | That reading is lost |
| Reload the watchdog in the main loop, not in the timer interrupt | The timer would keep running even if the main loop hung | The main loop must never block for 0.5 s |
| Integers in thousandths, no floats | The Cortex-M3 has no floating-point unit | Range and precision are fixed |

## Known limits

- Tested only in QEMU. A real board needs its own clock, pin and sensor setup.
- After a reset the sequence number starts again at 0, so the gateway counts those frames as late until they pass the old number.
- The link has no authentication or encryption.
