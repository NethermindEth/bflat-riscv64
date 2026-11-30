/**
 * @file
 * @brief CBMC proofs of the bit facts that the WP proofs of the modules take
 *        as given.
 *
 * WP's provers do not relate a bit mask to magnitude or to %, so the modules
 * state those facts as ACSL lemmas and their verify/wp.opts leave them out
 * of the WP run. CBMC decides them bit-precisely here, for every value of a
 * 32-bit and of a 64-bit uintptr_t (the riscv32 and the riscv64 build):
 *
 *   rhp round_down_8   v - 7 <= (v & ~7)
 *   rhp round_up_8     v <= ((v + 7) & ~7) <= v + 7, for v <= UINTPTR_MAX - 7
 *   pal pow2_round_down (x & ~(a - 1)) % a == 0, for a power of two a
 *
 * Each harness takes the lemma's variables nondeterministically and asserts
 * its conclusion under its hypotheses, in the width of the build.
 *
 * Run (see run_verify.sh):
 *   cbmc verify_bits.c --function harness_round_down_8_32 ...
 *
 * Copyright (C) 2026 Demerzel Solutions Limited (Nethermind)
 */
#include <stdint.h>

uint32_t nondet_u32(void);
uint64_t nondet_u64(void);

#define ROUND_DOWN_8(T, NONDET)                                               \
    void harness_round_down_8_##T(void)                                       \
    {                                                                         \
        uint##T##_t v = NONDET();                                             \
        uint##T##_t r = v & (uint##T##_t)~(uint##T##_t)7;                     \
        /* v - 7 <= r, in the integers: r <= v always, and v - r <= 7. */     \
        __CPROVER_assert(r <= v && v - r <= 7, "round_down_8");               \
    }

#define ROUND_UP_8(T, NONDET)                                                 \
    void harness_round_up_8_##T(void)                                         \
    {                                                                         \
        uint##T##_t v = NONDET();                                             \
        __CPROVER_assume(v <= (uint##T##_t)~(uint##T##_t)0 - 7);              \
        uint##T##_t r = (uint##T##_t)(v + 7) & (uint##T##_t)~(uint##T##_t)7;  \
        /* No wrap: v + 7 is the integer sum, and so r is its rounding. */    \
        __CPROVER_assert(v <= r && r - v <= 7, "round_up_8");                 \
    }

#define POW2_ROUND_DOWN(T, NONDET)                                            \
    void harness_pow2_round_down_##T(void)                                    \
    {                                                                         \
        uint##T##_t x = NONDET();                                             \
        uint##T##_t a = NONDET();                                             \
        __CPROVER_assume(a != 0 && (a & (a - 1)) == 0);                       \
        uint##T##_t r = x & (uint##T##_t)~(uint##T##_t)(a - 1);               \
        __CPROVER_assert(r % a == 0, "pow2_round_down");                      \
    }

ROUND_DOWN_8(32, nondet_u32)
ROUND_DOWN_8(64, nondet_u64)
ROUND_UP_8(32, nondet_u32)
ROUND_UP_8(64, nondet_u64)
POW2_ROUND_DOWN(32, nondet_u32)
POW2_ROUND_DOWN(64, nondet_u64)
