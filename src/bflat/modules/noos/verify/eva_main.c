/**
 * @file
 * @brief Eva driver for noos_main, which WP skips (verify/wp.opts): absence
 *        of runtime errors.
 *
 * noos_main walks the constructor array between two linker symbols, which
 * WP sees as unrelated objects. The driver re-points them at the two ends
 * of a local array, as the linker script lays them out, and runs the entry
 * with an empty array and with one of three constructors. The thread
 * pointer setup (modules/tls) and the managed entry (modules/ubootstrap)
 * are other modules: their stand-ins here only record the call.
 *
 * Copyright (C) 2026 Demerzel Solutions Limited (Nethermind)
 */
#include <stddef.h>

static void eva_ctor_a(void);
static void eva_ctor_b(void);
static void eva_ctor_c(void);

static void (*eva_init_array[3])(void) = { eva_ctor_a, eva_ctor_b, eva_ctor_c };
static void (**eva_init_end)(void) = eva_init_array + 3;

#define ZK_INIT_ARRAY_SYMBOLS_DEFINED 1
#define __init_array_start (eva_init_array)
#define __init_array_end (eva_init_end)

#include "../module.c"

static int eva_ctors_run;
static int eva_tls_ready;

static void eva_ctor_a(void) { eva_ctors_run++; }
static void eva_ctor_b(void) { eva_ctors_run++; }
static void eva_ctor_c(void) { eva_ctors_run++; }

void *
__wrap___init_tls(unsigned long *aux)
{
    (void)aux;
    eva_tls_ready = 1;
    return (void *)0;
}

int
uBootstrap_main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    /*@ assert eva_tls_ready == 1; */
    return eva_ctors_run;
}

int
main(void)
{
    static char arg0[] = "app";
    char *argv[] = { arg0, NULL };

    /* All three constructors run, in order, before the guest. */
    int r = noos_main(1, argv);
    /*@ assert r == 3; */

    /* An empty array: the loop does not run. */
    eva_ctors_run = 0;
    eva_init_end = eva_init_array;
    r = noos_main(1, argv);
    /*@ assert r == 0; */

    return 0;
}
