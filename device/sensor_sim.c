/* Simulated temperature sensor, in plain C11 with no heap use.
 * Sends a heartbeat after every 1000 readings.
 * usage: sensor_sim <port> <device-id> <readings> [corrupt-every-n] */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>

enum { MAX_FRAME = 15, TYPE_READING = 0x01, TYPE_HEARTBEAT = 0x02, HEARTBEAT_EVERY = 1000 };

static uint16_t crc16(const uint8_t *data, size_t size) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < size; ++i) {
        crc ^= (uint16_t)(data[i] << 8);
        for (int bit = 0; bit < 8; ++bit)
            crc = (uint16_t)((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    return crc;
}

/* Writes the shared header and CRC. The payload must already be at out + 8.
 * Returns the frame size. */
static size_t finish_frame(uint8_t *out, uint8_t type, uint8_t len, uint16_t device, uint16_t seq) {
    out[0] = 0xAA;
    out[1] = 0x55;
    out[2] = len;
    out[3] = type;
    out[4] = (uint8_t)(device >> 8);
    out[5] = (uint8_t)device;
    out[6] = (uint8_t)(seq >> 8);
    out[7] = (uint8_t)seq;
    const uint16_t crc = crc16(out + 2, 6u + len);
    out[8 + len] = (uint8_t)(crc >> 8);
    out[9 + len] = (uint8_t)crc;
    return 10u + len;
}

static size_t build_reading(uint8_t out[MAX_FRAME], uint16_t device, uint16_t seq, int32_t milli) {
    const uint32_t v = (uint32_t)milli;
    out[8] = 1; /* sensor: temperature */
    out[9] = (uint8_t)(v >> 24);
    out[10] = (uint8_t)(v >> 16);
    out[11] = (uint8_t)(v >> 8);
    out[12] = (uint8_t)v;
    return finish_frame(out, TYPE_READING, 5, device, seq);
}

static int send_all(int fd, const uint8_t *data, size_t size) {
    while (size > 0) {
        const ssize_t n = send(fd, data, size, MSG_NOSIGNAL);
        if (n <= 0) return -1;
        data += n;
        size -= (size_t)n;
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: %s <port> <device-id> <readings> [corrupt-every-n]\n", argv[0]);
        return 2;
    }
    const uint16_t port = (uint16_t)atoi(argv[1]);
    const uint16_t device = (uint16_t)atoi(argv[2]);
    const long readings = atol(argv[3]);
    const long corrupt_every = argc > 4 ? atol(argv[4]) : 0;

    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (fd < 0 || connect(fd, (struct sockaddr *)&addr, sizeof addr) != 0) {
        perror("connect");
        return 1;
    }

    int status = 0;
    uint16_t seq = 0;
    for (long i = 0; i < readings; ++i) {
        uint8_t frame[MAX_FRAME];
        size_t size = build_reading(frame, device, seq++, (int32_t)(20000 + (i % 100) * 100));
        if (corrupt_every > 0 && i % corrupt_every == corrupt_every - 1)
            frame[10] ^= 0xFF; /* pretend the link damaged one byte */
        if (send_all(fd, frame, size) != 0) {
            perror("send");
            status = 1;
            break;
        }
        if (i % HEARTBEAT_EVERY == HEARTBEAT_EVERY - 1) {
            size = finish_frame(frame, TYPE_HEARTBEAT, 0, device, seq++);
            if (send_all(fd, frame, size) != 0) {
                perror("send");
                status = 1;
                break;
            }
        }
    }
    close(fd);
    return status;
}
