/* Hardware-independent part of the firmware. The same files are compiled for
 * the board and, in the unit tests, for Linux. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { READING_SIZE = 15, HEARTBEAT_SIZE = 10, RING_SIZE = 256 /* power of two */ };

uint16_t fw_crc16(const uint8_t *data, size_t size);
size_t fw_build_reading(uint8_t out[READING_SIZE], uint16_t device, uint16_t seq, int32_t milli);
size_t fw_build_heartbeat(uint8_t out[HEARTBEAT_SIZE], uint16_t device, uint16_t seq);

/* Byte queue between one writer (main loop) and one reader (UART interrupt).
 * Each side changes only its own index, so no lock is needed on a single core. */
typedef struct {
    uint8_t data[RING_SIZE];
    volatile uint32_t head; /* written by the main loop */
    volatile uint32_t tail; /* written by the interrupt */
} Ring;

/* Queues all the bytes or none, so a full queue never sends half a frame. */
bool ring_put(Ring *ring, const uint8_t *data, size_t size);
bool ring_get(Ring *ring, uint8_t *byte);

#ifdef __cplusplus
}
#endif
