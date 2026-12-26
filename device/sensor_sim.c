/* Simulated temperature sensor, in plain C11 with no heap use.
 * usage: sensor_sim <port> <device-id> <frames> [corrupt-every-n] */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>

enum { FRAME_SIZE = 15 };

static uint16_t crc16(const uint8_t *data, size_t size) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < size; ++i) {
        crc ^= (uint16_t)(data[i] << 8);
        for (int bit = 0; bit < 8; ++bit)
            crc = (uint16_t)((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    return crc;
}

static void build_frame(uint8_t out[FRAME_SIZE], uint16_t device, uint16_t seq, int32_t milli) {
    const uint32_t v = (uint32_t)milli;
    out[0] = 0xAA;
    out[1] = 0x55;
    out[2] = 5;    /* payload length */
    out[3] = 0x01; /* type: reading */
    out[4] = (uint8_t)(device >> 8);
    out[5] = (uint8_t)device;
    out[6] = (uint8_t)(seq >> 8);
    out[7] = (uint8_t)seq;
    out[8] = 1; /* sensor: temperature */
    out[9] = (uint8_t)(v >> 24);
    out[10] = (uint8_t)(v >> 16);
    out[11] = (uint8_t)(v >> 8);
    out[12] = (uint8_t)v;
    const uint16_t crc = crc16(out + 2, 11);
    out[13] = (uint8_t)(crc >> 8);
    out[14] = (uint8_t)crc;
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
        fprintf(stderr, "usage: %s <port> <device-id> <frames> [corrupt-every-n]\n", argv[0]);
        return 2;
    }
    const uint16_t port = (uint16_t)atoi(argv[1]);
    const uint16_t device = (uint16_t)atoi(argv[2]);
    const long frames = atol(argv[3]);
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
    for (long i = 0; i < frames; ++i) {
        uint8_t frame[FRAME_SIZE];
        build_frame(frame, device, (uint16_t)i, (int32_t)(20000 + (i % 100) * 100));
        if (corrupt_every > 0 && i % corrupt_every == corrupt_every - 1)
            frame[10] ^= 0xFF; /* pretend the link damaged one byte */
        if (send_all(fd, frame, sizeof frame) != 0) {
            perror("send");
            status = 1;
            break;
        }
    }
    close(fd);
    return status;
}
