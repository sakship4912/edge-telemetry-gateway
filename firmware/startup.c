/* Vector table and reset code. The CPU reads the first two words after reset:
 * the initial stack pointer and the address of Reset_Handler. */
#include <stdint.h>

extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss, _estack;
int main(void);
void NMI_Handler(void);
void SysTick_Handler(void);
void UartTx_Handler(void);

void Reset_Handler(void) {
    const uint32_t *from = &_sidata;
    for (uint32_t *to = &_sdata; to < &_edata;) *to++ = *from++; /* initialised variables */
    for (uint32_t *to = &_sbss; to < &_ebss;) *to++ = 0;         /* zeroed variables */
    main();
    for (;;) {
    }
}

/* Unexpected faults stop here, and the watchdog then resets the board. */
static void Default_Handler(void) {
    for (;;) {
    }
}

typedef void (*Handler)(void);

__attribute__((section(".vectors"), used)) static const struct {
    uint32_t *stack;
    Handler handlers[17];
} vectors = {&_estack,
             {
                 [0] = Reset_Handler,
                 [1] = NMI_Handler,
                 [2] = Default_Handler,  /* hard fault */
                 [3] = Default_Handler,  /* memory fault */
                 [4] = Default_Handler,  /* bus fault */
                 [5] = Default_Handler,  /* usage fault */
                 [10] = Default_Handler, /* SVCall */
                 [11] = Default_Handler, /* debug monitor */
                 [13] = Default_Handler, /* PendSV */
                 [14] = SysTick_Handler,
                 [15] = Default_Handler, /* IRQ 0: UART0 receive */
                 [16] = UartTx_Handler,  /* IRQ 1: UART0 transmit */
             }};
