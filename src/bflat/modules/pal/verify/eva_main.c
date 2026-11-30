/**
 * @file
 * @brief Eva driver for the pal functions that WP skips (verify/wp.opts):
 *        absence of runtime errors.
 *
 * __wrap_vfprintf and __wrap_syscall read a va_list, which ACSL cannot
 * describe. The driver calls them through variadic wrappers, as their
 * callers do, with every argument taken from its whole range:
 *
 *   - vfprintf: a format for each path of the parser - every flag, a width
 *     and a precision from the format or from an int argument (INT_MIN and
 *     negative ones included), every length modifier and every conversion,
 *     an unknown one and a format ending after '%' - and a %s argument of
 *     any content and length up to the buffer, or NULL.
 *   - syscall: any number, the flush-icache one included, and any arguments.
 *
 * The heap stands in for the linker's, as for WP (ZK_FRAMAC_HEAP_SIZE).
 *
 * Copyright (C) 2026 Demerzel Solutions Limited (Nethermind)
 */
#include "../module.c"

#include "__fc_builtin.h"

uint64_t zk_framac_heap[ZK_FRAMAC_HEAP_SIZE / 8];

static FILE eva_stream;

static int
eva_printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = __wrap_vfprintf(&eva_stream, fmt, ap);
    va_end(ap);
    return r;
}

static long
eva_syscall(long number, ...)
{
    va_list ap;
    va_start(ap, number);
    long a1 = va_arg(ap, long), a2 = va_arg(ap, long), a3 = va_arg(ap, long);
    long a4 = va_arg(ap, long), a5 = va_arg(ap, long), a6 = va_arg(ap, long);
    va_end(ap);
    return __wrap_syscall(number, a1, a2, a3, a4, a5, a6);
}

#define STR_MAX 16

int
main(void)
{
    int i = Frama_C_int_interval(INT_MIN, INT_MAX);
    int j = Frama_C_int_interval(INT_MIN, INT_MAX);
    long l = Frama_C_long_interval(LONG_MIN, LONG_MAX);
    long long ll = Frama_C_long_long_interval(LLONG_MIN, LLONG_MAX);
    unsigned long ul = Frama_C_unsigned_long_interval(0, ULONG_MAX);
    char c = (char)Frama_C_interval(0, 255);

    /* A string of any bytes, NUL-terminated within the buffer. */
    static char str[STR_MAX + 1];
    Frama_C_make_unknown(str, STR_MAX);
    str[STR_MAX] = '\0';

    /* One conversion per call, so that Eva follows each path of the
     * parser on its own. */
    eva_printf("plain text, no conversion");
    eva_printf("%%");
    eva_printf("%c", (int)c);
    eva_printf("%s", str);
    eva_printf("%s", (char *)0);
    eva_printf("%.3s", str);
    eva_printf("%.*s", j, str);
    eva_printf("%d", i);
    eva_printf("%i", i);
    eva_printf("%hd", i);
    eva_printf("%ld", l);
    eva_printf("%lld", ll);
    eva_printf("%zd", l);
    eva_printf("%td", l);
    eva_printf("%jd", ll);
    eva_printf("%u", (unsigned)i);
    eva_printf("%lu", ul);
    eva_printf("%llu", (unsigned long long)ll);
    eva_printf("%zu", ul);
    eva_printf("%x", (unsigned)i);
    eva_printf("%X", (unsigned)i);
    eva_printf("%o", (unsigned)i);
    eva_printf("%#x", (unsigned)i);
    eva_printf("%#X", (unsigned)i);
    eva_printf("%#llo", (unsigned long long)ll);
    /* %p prints the address as a number: any one. */
    eva_printf("%p", (void *)(uintptr_t)ul);
    eva_printf("%-+ #0d", i);
    eva_printf("% d", i);
    eva_printf("%05d", i);
    eva_printf("%-5d", i);
    eva_printf("%*d", i, j);
    eva_printf("%-*d", i, j);
    eva_printf("%2147483647d", i);
    eva_printf("%21474836470d", i);
    eva_printf("%.2147483647d", i);
    eva_printf("%.21474836470d", i);
    eva_printf("%f", 0.0);
    eva_printf("%q");
    eva_printf("%");
    /* Two conversions in a row: each takes its own argument's slot, a
     * size_t one on riscv32 included. The values are the single calls'
     * business; small ones keep the two digit loops apart. */
    eva_printf("%zu %d", (size_t)Frama_C_interval(0, 99), Frama_C_interval(-99, 99));

    /* The flush-icache number, then every other one. */
    eva_syscall(0x11b, l, l, l, l, l, l);
    eva_syscall(Frama_C_long_interval(LONG_MIN, 0x11a), l, l, l, l, l, l);
    eva_syscall(Frama_C_long_interval(0x11c, LONG_MAX), l, l, l, l, l, l);

    return 0;
}
