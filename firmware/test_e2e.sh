#!/usr/bin/env bash
# Runs the firmware on an emulated Cortex-M3 board against the real gateway.
# usage: firmware/test_e2e.sh [path-to-gateway]   (run from the repository root)
set -euo pipefail
gateway=${1:-build/gateway}
port=${PORT:-9100}
out=$(mktemp -d)
pids=()
trap 'kill "${pids[@]}" 2>/dev/null || true; rm -rf "$out"' EXIT
board=(qemu-system-arm -M mps2-an385 -display none -monitor none)

make -s -C firmware OUT="$out/sensor.elf"
make -s -C firmware OUT="$out/hang.elf" DEFS="-DREADINGS=0 -DHANG_AFTER=20"

echo "1. 500 readings and 5 heartbeats reach the gateway"
"$gateway" "$port" >"$out/log" & gateway_pid=$!
pids+=("$gateway_pid")
for _ in $(seq 50); do grep -q listening "$out/log" && break; sleep 0.1; done
"${board[@]}" -kernel "$out/sensor.elf" -serial "tcp:127.0.0.1:$port" & pids+=($!)
sleep 9 # 500 readings at 100 per second, plus a margin
kill -INT "$gateway_pid"
wait "$gateway_pid"
cat "$out/log"
#                 device frames lost late beats alerts
grep -Eq '^ +7 +505 +0 +0 +5 +95 ' "$out/log"
grep -q '^frames 505, crc errors 0' "$out/log"

echo "2. the watchdog resets a board that hangs"
# With -no-reboot, QEMU exits when the board resets, so a timeout is a failure.
timeout 20 "${board[@]}" -no-reboot -kernel "$out/hang.elf" -serial "file:$out/bytes"
test "$(stat -c %s "$out/bytes")" -ge 285 # at least 19 whole readings came first
echo "passed"
