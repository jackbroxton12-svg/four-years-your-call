@ =====================================================================
@  asm_utils_arm.s  --  ARM Thumb helpers for "FOUR YEARS, YOUR CALL"
@                       (STM32 port: Cortex-M0+, M3, M4 -- Thumb-1 code only)
@
@  The C file (game.c) calls these routines for:
@    * ALL screen output        (asm_puts: semihosting SYS_WRITE0)
@    * ALL stat changes         (asm_apply_delta: clamping + Hard-mode penalty)
@    * puzzle checking          (asm_sum_array, asm_in_range)
@    * random numbers           (asm_rand_range: xorshift32 generator)
@
@  GNU as, unified syntax. AAPCS: arguments in r0-r3, result in r0,
@  r4-r7 must be preserved by the callee.
@ =====================================================================
        .syntax unified
        .thumb

        .section .rodata
        .align  2
@ Allowed range for each stat, in the order GPA, Money, Energy, Social.
@ (GPA is stored in hundredths: 300 means 3.00)
stat_lo:        .word   0,   0,   0,   0
stat_hi:        .word 400, 9999, 100, 100

        .text
        .align  2

@ ---------------------------------------------------------------------
@ int asm_semihost(int op, const void *arg)
@   Raw ARM semihosting call: r0 = operation, r1 = argument, result in r0.
@   The debugger sees the BKPT 0xAB instruction and does the work.
@ ---------------------------------------------------------------------
        .global asm_semihost
        .thumb_func
        .type   asm_semihost, %function
asm_semihost:
        bkpt    0xAB
        bx      lr
        .size   asm_semihost, .-asm_semihost

@ ---------------------------------------------------------------------
@ void asm_puts(const char *s)
@   Prints a NUL-terminated string (semihosting operation 4, SYS_WRITE0).
@ ---------------------------------------------------------------------
        .global asm_puts
        .thumb_func
        .type   asm_puts, %function
asm_puts:
        movs    r1, r0                  @ r1 = string address
        movs    r0, #4                  @ r0 = 4 = SYS_WRITE0
        bkpt    0xAB
        bx      lr
        .size   asm_puts, .-asm_puts

@ ---------------------------------------------------------------------
@ void asm_puts_uart(const char *s)          (Nucleo-L476RG, USART2)
@   Prints a NUL-terminated string through the USB virtual COM port.
@   Waits until the transmit register is empty (ISR bit 7, TXE), then
@   writes the next byte to TDR. A line feed is sent as CR + LF.
@   USART2 base 0x40004400: ISR at +0x1C, TDR at +0x28.
@ ---------------------------------------------------------------------
        .global asm_puts_uart
        .thumb_func
        .type   asm_puts_uart, %function
asm_puts_uart:
        ldr     r1, =0x40004400         @ r1 = USART2 base address
1:      ldrb    r2, [r0]                @ next character
        adds    r0, r0, #1
        cmp     r2, #0
        beq     4f                      @ end of string
        cmp     r2, #10
        bne     3f
2:      ldr     r3, [r1, #0x1C]         @ ISR
        lsls    r3, r3, #24             @ move TXE (bit 7) into the sign bit
        bpl     2b                      @ not empty yet: keep waiting
        movs    r3, #13
        str     r3, [r1, #0x28]         @ TDR = CR
3:      ldr     r3, [r1, #0x1C]         @ wait for TXE again
        lsls    r3, r3, #24
        bpl     3b
        str     r2, [r1, #0x28]         @ TDR = the character
        b       1b
4:      bx      lr
        .ltorg
        .size   asm_puts_uart, .-asm_puts_uart

@ ---------------------------------------------------------------------
@ int asm_clamp(int v, int lo, int hi)
@   Returns v limited to the range lo..hi.
@ ---------------------------------------------------------------------
        .global asm_clamp
        .thumb_func
        .type   asm_clamp, %function
asm_clamp:
        cmp     r0, r1
        bge     1f
        movs    r0, r1                  @ if (v < lo) v = lo
1:      cmp     r0, r2
        ble     2f
        movs    r0, r2                  @ if (v > hi) v = hi
2:      bx      lr
        .size   asm_clamp, .-asm_clamp

@ ---------------------------------------------------------------------
@ int asm_in_range(int v, int lo, int hi)
@   Returns 1 if lo <= v <= hi, otherwise 0.
@ ---------------------------------------------------------------------
        .global asm_in_range
        .thumb_func
        .type   asm_in_range, %function
asm_in_range:
        movs    r3, #0                  @ answer = 0
        cmp     r0, r1
        blt     1f
        cmp     r0, r2
        bgt     1f
        movs    r3, #1                  @ lo <= v <= hi
1:      movs    r0, r3
        bx      lr
        .size   asm_in_range, .-asm_in_range

@ ---------------------------------------------------------------------
@ int asm_sum_array(const int *a, int n)
@   Adds up n 32-bit integers (used to total course credits, etc.).
@ ---------------------------------------------------------------------
        .global asm_sum_array
        .thumb_func
        .type   asm_sum_array, %function
asm_sum_array:
        movs    r2, #0                  @ sum = 0
1:      cmp     r1, #0
        ble     2f                      @ no elements left
        ldmia   r0!, {r3}               @ r3 = *a++
        adds    r2, r2, r3
        subs    r1, r1, #1
        b       1b
2:      movs    r0, r2
        bx      lr
        .size   asm_sum_array, .-asm_sum_array

@ ---------------------------------------------------------------------
@ void asm_apply_delta(int *stats, const int *delta, int hard)
@   For each of the 4 stats:  stats[i] = clamp(stats[i] + delta[i])
@   On HARD (hard != 0) every loss is 1.5x bigger:  d = d + d/2
@   r3 = byte offset of stat i (0, 4, 8, 12)
@ ---------------------------------------------------------------------
        .global asm_apply_delta
        .thumb_func
        .type   asm_apply_delta, %function
asm_apply_delta:
        push    {r4, r5, r6, r7, lr}
        ldr     r6, =stat_lo
        ldr     r7, =stat_hi
        movs    r3, #0                  @ i = 0
1:      ldr     r4, [r1, r3]            @ r4 = delta[i]
        cmp     r2, #0                  @ hard mode?
        beq     3f
        cmp     r4, #0                  @ is it a loss (negative)?
        bge     3f
        lsrs    r5, r4, #31             @ r5 = 1 if negative (round toward 0)
        adds    r5, r5, r4
        asrs    r5, r5, #1              @ r5 = d / 2
        adds    r4, r4, r5              @ d = d + d/2
3:      ldr     r5, [r0, r3]            @ r5 = stat[i]
        adds    r4, r4, r5              @ new = stat + delta
        ldr     r5, [r6, r3]            @ minimum
        cmp     r4, r5
        bge     4f
        movs    r4, r5                  @ not below the minimum
4:      ldr     r5, [r7, r3]            @ maximum
        cmp     r4, r5
        ble     5f
        movs    r4, r5                  @ not above the maximum
5:      str     r4, [r0, r3]
        adds    r3, r3, #4
        cmp     r3, #16
        blt     1b
        pop     {r4, r5, r6, r7, pc}
        .ltorg
        .size   asm_apply_delta, .-asm_apply_delta

@ ---------------------------------------------------------------------
@ int asm_rand_range(unsigned *state, int n)
@   xorshift32 random generator; returns a number from 0 to n-1.
@   (*state must never be 0)  The % uses the runtime's unsigned divide.
@ ---------------------------------------------------------------------
        .global asm_rand_range
        .thumb_func
        .type   asm_rand_range, %function
asm_rand_range:
        push    {r4, lr}                @ (r4 only keeps the stack 8-byte aligned)
        ldr     r2, [r0]                @ x = *state
        lsls    r3, r2, #13
        eors    r2, r2, r3              @ x ^= x << 13
        lsrs    r3, r2, #17
        eors    r2, r2, r3              @ x ^= x >> 17
        lsls    r3, r2, #5
        eors    r2, r2, r3              @ x ^= x << 5
        str     r2, [r0]                @ save new state
        cmp     r1, #0
        ble     1f                      @ n <= 0: avoid dividing by zero
        movs    r0, r2                  @ dividend = x, divisor = n (already in r1)
        bl      __aeabi_uidivmod        @ returns quotient in r0, remainder in r1
        movs    r0, r1                  @ x mod n
        pop     {r4, pc}
1:      movs    r0, #0
        pop     {r4, pc}
        .size   asm_rand_range, .-asm_rand_range
