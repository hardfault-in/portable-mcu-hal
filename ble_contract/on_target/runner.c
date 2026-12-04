/* Minimal bare-metal start-up for running one contract-test image on an
 * EFR32MG24 (Cortex-M33), with output over SEGGER RTT. Hand-written. No
 * vendor start-up code: the chip stays on its reset clock. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "SEGGER_RTT.h"

extern uint32_t __data_load, __data_start, __data_end;
extern uint32_t __bss_start, __bss_end, __stack_top;

int main(void);
void Reset_Handler(void);

static char s_rtt_buffer[16384];

int _write(int file, const char *ptr, int len)
{
    (void)file;
    SEGGER_RTT_Write(0, ptr, (unsigned)len);
    return len;
}

static void halt(void)
{
    for (;;) {
    }
}

static void fault(void)
{
    SEGGER_RTT_WriteString(0, "=== FAULT suite=" SUITE "\n=== END\n");
    halt();
}

void Reset_Handler(void)
{
    uint32_t *src = &__data_load;
    int failures;

    for (uint32_t *dst = &__data_start; dst < &__data_end;) {
        *dst++ = *src++;
    }
    for (uint32_t *dst = &__bss_start; dst < &__bss_end;) {
        *dst++ = 0;
    }
    SEGGER_RTT_ConfigUpBuffer(0, "contract", s_rtt_buffer, sizeof s_rtt_buffer,
                              SEGGER_RTT_MODE_BLOCK_IF_FIFO_FULL);
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("=== START suite=" SUITE " build=" BUILD_ID "\n");
    failures = main();
    printf("=== RESULT suite=" SUITE " failures=%d\n=== END\n", failures);
    halt();
}

__attribute__((section(".isr_vector"), used))
static const void *const s_vectors[16] = {
    &__stack_top,
    (void *)Reset_Handler,
    (void *)fault, /* NMI */
    (void *)fault, /* HardFault */
    (void *)fault, /* MemManage */
    (void *)fault, /* BusFault */
    (void *)fault, /* UsageFault */
    (void *)fault, /* SecureFault */
};
