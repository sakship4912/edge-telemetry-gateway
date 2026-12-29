#include "telemetry.h"

/* Stops the compiler moving the data copy past the index update. One core with
 * in-order interrupts needs no hardware barrier here. */
#define COMPILER_BARRIER() __asm__ volatile("" ::: "memory")

uint16_t fw_crc16(const uint8_t *data, size_t size) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < size; ++i) {
        crc ^= (uint16_t)(data[i] << 8);
        for (int bit = 0; bit < 8; ++bit)
            crc = (uint16_t)((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    return crc;
}

/* The payload must already be at out + 8. */
static size_t finish(uint8_t *out, uint8_t type, uint8_t len, uint16_t device, uint16_t seq) {
    out[0] = 0xAA;
    out[1] = 0x55;
    out[2] = len;
    out[3] = type;
    out[4] = (uint8_t)(device >> 8);
    out[5] = (uint8_t)device;
    out[6] = (uint8_t)(seq >> 8);
    out[7] = (uint8_t)seq;
    const uint16_t crc = fw_crc16(out + 2, 6u + len);
    out[8 + len] = (uint8_t)(crc >> 8);
    out[9 + len] = (uint8_t)crc;
    return 10u + len;
}

size_t fw_build_reading(uint8_t out[READING_SIZE], uint16_t device, uint16_t seq, int32_t milli) {
    const uint32_t v = (uint32_t)milli;
    out[8] = 1; /* sensor: temperature */
    out[9] = (uint8_t)(v >> 24);
    out[10] = (uint8_t)(v >> 16);
    out[11] = (uint8_t)(v >> 8);
    out[12] = (uint8_t)v;
    return finish(out, 0x01, 5, device, seq);
}

size_t fw_build_heartbeat(uint8_t out[HEARTBEAT_SIZE], uint16_t device, uint16_t seq) {
    return finish(out, 0x02, 0, device, seq);
}

/* Indexes run freely and are masked on use, so head - tail is the fill level
 * even after they wrap past 2^32. */
bool ring_put(Ring *ring, const uint8_t *data, size_t size) {
    const uint32_t head = ring->head;
    if (size > RING_SIZE - (head - ring->tail)) return false;
    for (size_t i = 0; i < size; ++i) ring->data[(head + i) % RING_SIZE] = data[i];
    COMPILER_BARRIER();
    ring->head = head + (uint32_t)size;
    return true;
}

bool ring_get(Ring *ring, uint8_t *byte) {
    const uint32_t tail = ring->tail;
    if (tail == ring->head) return false;
    COMPILER_BARRIER();
    *byte = ring->data[tail % RING_SIZE];
    COMPILER_BARRIER();
    ring->tail = tail + 1;
    return true;
}
