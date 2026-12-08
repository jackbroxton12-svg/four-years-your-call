/* =====================================================================
 *  port.h  --  tiny "C library" so the game runs on an STM32 (Cortex-M)
 *
 *  Nothing here needs <stdio.h>, <stdlib.h> or <string.h>: output goes
 *  through the assembly routine asm_puts (semihosting), input comes from
 *  the debugger console (semihosting READC), and the few library
 *  functions the game uses (strlen, snprintf, ...) are written out below
 *  so the program stays small and does not need a heap.
 *
 *  Works with the default IDE compiler flags. (-ffreestanding -fno-builtin
 *  are fine to add but not required.)
 * ===================================================================== */
#ifndef PORT_H
#define PORT_H

/* GCC at -O2/-Os can turn the byte loop inside memset/memcpy into a call to
 * memset/memcpy itself, which would loop forever. This switches that off. */
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize ("no-tree-loop-distribute-patterns")
#endif

#include <stdarg.h>
#include <stddef.h>

/* Where the game talks to you:
 *   PORT_UART 1 (default) : the ST-LINK USB virtual COM port (USART2 on PA2/PA3, 115200 baud, 8N1).
 *                           This is for the Nucleo-L476RG. Open the board's COM port in PuTTY or Tera Term.
 *   PORT_UART 0           : the debugger console through semihosting. */
#ifdef PORT_HOST
#undef PORT_UART
#define PORT_UART 0
#endif
#ifndef PORT_UART
#define PORT_UART 1
#endif
#if PORT_UART
#define asm_puts asm_puts_uart      /* the same assembly routine name, UART version */
#endif

/* assembly routines (asm_utils_arm.s) */
extern void asm_puts(const char *s);                       /* print a string     */
extern int  asm_semihost(int op, const void *arg);         /* raw semihost call  */
extern int  asm_clamp(int v, int lo, int hi);
extern int  asm_in_range(int v, int lo, int hi);
extern int  asm_sum_array(const int *a, int n);
extern void asm_apply_delta(int *stats, const int *delta, int hard);
extern int  asm_rand_range(unsigned *state, int n);

#define SH_WRITEC 0x03
#define SH_READC  0x07

/* 1 = the program shows the keys you type (a serial terminal does not do this by itself) */
#ifndef PORT_ECHO
#define PORT_ECHO PORT_UART
#endif

#ifdef PORT_HOST            /* PC test build: the shim file provides these */
extern int      port_host_readc(void);
extern void     port_host_halt(void) __attribute__((noreturn));
extern unsigned port_host_seed(void);
#define port_readc()  port_host_readc()
#define port_seed()   port_host_seed()
#define port_init()   ((void)0)
static inline void port_halt(void) __attribute__((noreturn));
static inline void port_halt(void) { port_host_halt(); }
#else                       /* real Cortex-M */
#define SYST_CSR (*(volatile unsigned *)0xE000E010u)
#define SYST_RVR (*(volatile unsigned *)0xE000E014u)
#define SYST_CVR (*(volatile unsigned *)0xE000E018u)
#define REG(a) (*(volatile unsigned *)(a))
#define USART2_BASE 0x40004400u                               /* STM32L4: ISR +0x1C, ICR +0x20, RDR +0x24, TDR +0x28 */
static inline void port_init(void)
{
    SYST_RVR = 0x00FFFFFFu; SYST_CVR = 0; SYST_CSR = 5;       /* free-running timer, used as the random seed */
#if PORT_UART
    REG(0x4002104Cu) |= 1u;                                   /* RCC_AHB2ENR: clock for GPIOA              */
    REG(0x40021058u) |= 1u << 17;                             /* RCC_APB1ENR1: clock for USART2            */
    (void)REG(0x40021058u);                                   /* let the clock settle                      */
    REG(0x48000000u) = (REG(0x48000000u) & ~0xF0u) | 0xA0u;   /* GPIOA_MODER: PA2, PA3 = alternate function */
    REG(0x48000020u) = (REG(0x48000020u) & ~0xFF00u) | 0x7700u; /* GPIOA_AFRL: AF7 (USART2) on PA2, PA3    */
    REG(USART2_BASE + 0x0Cu) = 35u;                           /* BRR: 4 MHz clock / 115200 baud = 35       */
    REG(USART2_BASE + 0x00u) = 0x0Du;                         /* CR1: UE, RE, TE                           */
#endif
}
static inline unsigned port_seed(void) { return SYST_CVR; }   /* free-running timer */
static inline int port_readc(void)
{
#if PORT_UART
    for (;;) {
        unsigned isr = REG(USART2_BASE + 0x1Cu);
        if (isr & (1u << 3)) REG(USART2_BASE + 0x20u) = 1u << 3;       /* overrun: clear the flag */
        if (isr & (1u << 5)) {                                         /* a key arrived           */
            int c = (int)(REG(USART2_BASE + 0x24u) & 0xFFu);
            if (c == '\r') return '\n';                                /* Enter sends CR          */
            if (c == '\n') continue;                                   /* ignore LF after CR      */
            return c;
        }
    }
#else
    return asm_semihost(SH_READC, 0);
#endif
}
static inline void port_halt(void) __attribute__((noreturn));
static inline void port_halt(void) { for (;;) __asm volatile("wfi"); }
#endif

#define exit(code) port_halt()

/* show one typed key (used when PORT_ECHO is 1) */
static void __attribute__((unused)) port_echo(int c) { char s[2]; s[0] = (char)c; s[1] = 0; asm_puts(s); }

/* ---------------- memory and string helpers ---------------- */
/* memcpy/memset are real (non-static) functions because the compiler may call them itself */
void *memcpy(void *d, const void *s, size_t n)
{
    unsigned char *a = d; const unsigned char *b = s;
    while (n--) *a++ = *b++;
    return d;
}
void *memset(void *d, int c, size_t n)
{
    unsigned char *a = d;
    while (n--) *a++ = (unsigned char)c;
    return d;
}
#ifndef PORT_HOST
/* Some ARM compilers zero structures by calling these helper names instead of memset.
 * They are weak, so a real C library (newlib, ARM libc) overrides them if it is linked. */
__attribute__((weak)) void __aeabi_memclr(void *d, size_t n)  { memset(d, 0, n); }
__attribute__((weak)) void __aeabi_memclr4(void *d, size_t n) { memset(d, 0, n); }
__attribute__((weak)) void __aeabi_memclr8(void *d, size_t n) { memset(d, 0, n); }
#endif
static size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
static char *strchr(const char *s, int c)
{
    for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return NULL; }
}
static int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}
static char *strncat(char *d, const char *s, size_t n)
{
    char *p = d + strlen(d);
    while (n-- && *s) *p++ = *s++;
    *p = '\0';
    return d;
}
static char *strtok(char *s, const char *delim)
{
    static char *save;
    if (s) save = s;
    if (!save) return NULL;
    while (*save && strchr(delim, *save)) save++;      /* skip leading separators */
    if (!*save) { save = NULL; return NULL; }
    char *tok = save;
    while (*save && !strchr(delim, *save)) save++;
    if (*save) *save++ = '\0'; else save = NULL;
    return tok;
}
static int toupper(int c) { return (c >= 'a' && c <= 'z') ? c - 32 : c; }
static int abs(int v) { return v < 0 ? -v : v; }
static long strtol(const char *s, char **end, int base)
{
    const char *p = s; long v = 0; int neg = 0, any = 0;
    (void)base;                                         /* only base 10 is needed */
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '-' || *p == '+') neg = (*p++ == '-');
    while (*p >= '0' && *p <= '9') { v = v * 10 + (*p++ - '0'); any = 1; }
    if (end) *end = (char *)(any ? p : s);
    return neg ? -v : v;
}
static int atoi(const char *s) { return (int)strtol(s, NULL, 10); }

/* Reads up to two whole numbers, like sscanf(s, "%d %d", a, b). Returns how many. */
static int scan2(const char *s, int *a, int *b)
{
    char *end;
    long v = strtol(s, &end, 10);
    if (end == s) return 0;
    *a = (int)v;
    s = end;
    v = strtol(s, &end, 10);
    if (end == s) return 1;
    *b = (int)v;
    return 2;
}

/* ---------------- printf family ---------------- */
/* Supports %d %c %s and %%, with the flags - + 0, a width, and a .precision for %s. */
typedef struct { char *buf; unsigned cap, len; int live; } Sink;

static void sk_put(Sink *s, char c)
{
    if (s->live) {                      /* screen output: flush when the buffer is full */
        s->buf[s->len++] = c;
        if (s->len == s->cap - 1) { s->buf[s->len] = '\0'; asm_puts(s->buf); s->len = 0; }
    } else {                            /* string building: count everything, keep what fits */
        if (s->len + 1 < s->cap) s->buf[s->len] = c;
        s->len++;
    }
}
static void sk_pad(Sink *s, char c, int n) { while (n-- > 0) sk_put(s, c); }

static void format(Sink *s, const char *f, va_list ap)
{
    for (; *f; f++) {
        if (*f != '%') { sk_put(s, *f); continue; }
        f++;
        int left = 0, plus = 0, zero = 0, width = 0, prec = -1;
        for (;; f++) {
            if (*f == '-') left = 1; else if (*f == '+') plus = 1; else if (*f == '0') zero = 1; else break;
        }
        while (*f >= '0' && *f <= '9') width = width * 10 + (*f++ - '0');
        if (*f == '.') { f++; prec = 0; while (*f >= '0' && *f <= '9') prec = prec * 10 + (*f++ - '0'); }

        if (*f == 'd') {
            int v = va_arg(ap, int);
            unsigned u = v < 0 ? 0u - (unsigned)v : (unsigned)v;
            char sign = v < 0 ? '-' : (plus ? '+' : 0), rev[12];
            int n = 0;
            do { rev[n++] = (char)('0' + u % 10); u /= 10; } while (u);
            int len = n + (sign ? 1 : 0), pad = width > len ? width - len : 0;
            if (!left && !zero) sk_pad(s, ' ', pad);
            if (sign) sk_put(s, sign);
            if (!left && zero) sk_pad(s, '0', pad);
            while (n) sk_put(s, rev[--n]);
            if (left) sk_pad(s, ' ', pad);
        } else if (*f == 'c' || *f == 's') {
            char one[2];
            const char *p;
            int len;
            if (*f == 'c') { one[0] = (char)va_arg(ap, int); one[1] = '\0'; p = one; len = 1; }
            else {
                p = va_arg(ap, const char *);
                if (!p) p = "(null)";
                len = (int)strlen(p);
                if (prec >= 0 && len > prec) len = prec;
            }
            int pad = width > len ? width - len : 0;
            if (!left) sk_pad(s, ' ', pad);
            for (int i = 0; i < len; i++) sk_put(s, p[i]);
            if (left) sk_pad(s, ' ', pad);
        } else if (*f == '%') {
            sk_put(s, '%');
        } else if (*f) {                /* unknown conversion: show it as typed */
            sk_put(s, '%'); sk_put(s, *f);
        } else break;
    }
}

static int vsnprintf(char *buf, size_t n, const char *fmt, va_list ap)
{
    Sink s = { buf, (unsigned)n, 0, 0 };
    format(&s, fmt, ap);
    if (n) buf[s.len < n ? s.len : n - 1] = '\0';
    return (int)s.len;
}
static int snprintf(char *buf, size_t n, const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    int r = vsnprintf(buf, n, fmt, ap);
    va_end(ap);
    return r;
}
/* printf straight to the screen, 63 characters at a time (no big buffer needed) */
static void port_vprintf(const char *fmt, va_list ap)
{
    char tmp[64];
    Sink s = { tmp, sizeof tmp, 0, 1 };
    format(&s, fmt, ap);
    if (s.len) { tmp[s.len] = '\0'; asm_puts(tmp); }
}

#endif /* PORT_H */
