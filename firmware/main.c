/* Bare-metal firmware for an Arm Cortex-M3 board (Arm MPS2 AN385, run in QEMU).
 * A timer interrupt sets the pace, the main loop builds frames, and the UART
 * interrupt sends them one byte at a time. A watchdog restarts a stuck board. */
#include "telemetry.h"

#ifndef DEVICE_ID
#define DEVICE_ID 7
#endif
#ifndef READINGS
#define READINGS 500 /* 0 means run forever */
#endif
#ifndef HANG_AFTER
#define HANG_AFTER 0 /* test only: stop responding after this many readings */
#endif

enum { CPU_HZ = 25000000, TICK_HZ = 1000, SAMPLE_MS = 10, HEARTBEAT_EVERY = 100 };

#define REG(address) (*(volatile uint32_t *)(address))
#define SYST_CSR REG(0xE000E010u)
#define SYST_RVR REG(0xE000E014u)
#define SYST_CVR REG(0xE000E018u)
#define NVIC_ISER0 REG(0xE000E100u)
#define UART_DATA REG(0x40004000u)
#define UART_CTRL REG(0x40004008u)
#define UART_INTCLEAR REG(0x4000400Cu)
#define UART_BAUDDIV REG(0x40004010u)
#define WDOG_LOAD REG(0x40008000u)
#define WDOG_CTRL REG(0x40008008u)
#define WDOG_INTCLR REG(0x4000800Cu)
#define WDOG_LOCK REG(0x40008C00u)

enum { UART_TX_IRQ = 1 };

static volatile uint32_t ticks;
static volatile bool tx_busy;
static Ring tx_ring;

void SysTick_Handler(void) { ticks = ticks + 1; }

void UartTx_Handler(void) {
    uint8_t byte;
    UART_INTCLEAR = 1;
    if (ring_get(&tx_ring, &byte))
        UART_DATA = byte;
    else
        tx_busy = false;
}

/* The first watchdog timeout arrives here. Staying here lets the second one
 * reset the board. */
void NMI_Handler(void) {
    for (;;) {
    }
}

/* A frame that does not fit is dropped whole. Its sequence number is already
 * used, so the gateway counts it as lost. */
static void send(const uint8_t *frame, size_t size) {
    if (!ring_put(&tx_ring, frame, size)) return;
    __asm__ volatile("cpsid i" ::: "memory");
    if (!tx_busy) { /* the interrupt only runs after a byte, so send the first here */
        uint8_t byte;
        if (ring_get(&tx_ring, &byte)) {
            tx_busy = true;
            UART_DATA = byte;
        }
    }
    __asm__ volatile("cpsie i" ::: "memory");
}

static void init_hardware(void) {
    UART_BAUDDIV = CPU_HZ / 115200;
    UART_CTRL = 1u | (1u << 2); /* transmit on, transmit interrupt on */
    NVIC_ISER0 = 1u << UART_TX_IRQ;

    SYST_RVR = CPU_HZ / TICK_HZ - 1;
    SYST_CVR = 0;
    SYST_CSR = 7; /* processor clock, interrupt on, counter on */

    WDOG_LOCK = 0x1ACCE551u;
    WDOG_LOAD = CPU_HZ / 2; /* 0.5 s to the NMI, another 0.5 s to the reset */
    WDOG_CTRL = 3;          /* interrupt and reset on */
}

/* The emulated board has no sensor, so this makes the same 20.0 to 29.9 degree
 * ramp as device/sensor_sim.c. */
static int32_t read_temperature_milli(uint32_t n) { return (int32_t)(20000 + (n % 100) * 100); }

int main(void) {
    uint16_t seq = 0;
    uint32_t count = 0;
    uint32_t next = SAMPLE_MS;
    init_hardware();

    for (;;) {
        __asm__ volatile("wfi"); /* sleep until an interrupt; SysTick wakes us every 1 ms */
        WDOG_INTCLR = 1;         /* reloads the watchdog */
        if ((int32_t)(ticks - next) < 0) continue;
        next += SAMPLE_MS;
        if (READINGS != 0 && count == READINGS) continue;

        uint8_t frame[READING_SIZE];
        send(frame, fw_build_reading(frame, DEVICE_ID, seq++, read_temperature_milli(count)));
        ++count;
        if (count % HEARTBEAT_EVERY == 0) send(frame, fw_build_heartbeat(frame, DEVICE_ID, seq++));
        if (HANG_AFTER != 0 && count == HANG_AFTER)
            for (;;) {
            }
    }
}
