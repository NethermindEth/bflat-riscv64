/**
 * @file
 * @brief PAL implementation - replacement for basic functions that are
 *        needed in the .NET runtime
 *
 * Copyright (C) 2025 Demerzel Solutions Limited (Nethermind)
 *
 * @author Maxim Menshikov <maksim.menshikov@nethermind.io>
 */
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdarg.h>
#include <string.h>
#include <stdio.h>

/* Verification harnesses (tests/verify) re-point the heap window at a
 * local array by defining these as macros before #include-ing this file. */
#ifndef ZK_HEAP_SYMBOLS_DEFINED
#ifdef __FRAMAC__
/* For the analysis both bounds are the ends of one object: WP has no model
 * for the distance between two unrelated symbols, nor for the validity of
 * an unsized array. No proof depends on the size. The object is 8-byte
 * words, as the heap is 8-byte aligned: with plain char unsigned, as on
 * RISC-V, a char array would make the casts to uint8_t * of the contracts
 * no-ops, and WP then no longer relates the heap's bounds across calls. */
#define ZK_FRAMAC_HEAP_SIZE 0x100000
extern uint64_t zk_framac_heap[ZK_FRAMAC_HEAP_SIZE / 8];
#define _kernel_heap_bottom ((const char *)zk_framac_heap)
#define _kernel_heap_top ((const char *)zk_framac_heap + ZK_FRAMAC_HEAP_SIZE)
#else
extern const char _kernel_heap_bottom[];
extern const char _kernel_heap_top[];
#endif
#endif

/*@ // Clearing the low bits of x below a power of two a leaves a multiple
    // of a. A bit fact no prover of the image relates to %: WP takes it as
    // given (pal/verify/wp.opts), and CBMC proves it for every value of a
    // 32- and a 64-bit uintptr_t (tests/verify/verify_bits.c).
    lemma pow2_round_down:
      \forall integer x, a;
        0 <= x <= UINTPTR_MAX && 0 < a <= UINTPTR_MAX && (a & (a - 1)) == 0 ==>
          (((uintptr_t)~(a - 1)) & x) % a == 0;
*/

/*@ // String-literal facts the provers do not find on their own: the length
    // of a one-character string, and that a readable object whose last byte
    // is NUL holds a valid string (a string literal is such an object).
    lemma zk_strlen_one{L}:
      \forall char *s; s[0] != '\0' && s[1] == '\0' ==> strlen(s) == 1;

    lemma zk_nul_terminated_string{L}:
      \forall char *s;
        \offset(s) == 0 && \block_length(s) > 0 &&
        \valid_read(s + (0 .. \block_length(s) - 1)) &&
        s[\block_length(s) - 1] == '\0' ==>
          valid_read_string(s);
*/

/*@ // Only three globalization/buffer-pool switches exist in the guest's
    // environment; everything else reads as unset. The returned "1" is a
    // string literal, valid forever.
    requires valid_read_string(var);
    assigns \nothing;
    ensures \result == \null ||
        (\valid_read(\result + (0 .. 1)) &&
         \result[0] == '1' && \result[1] == '\0');
*/
extern char *
__wrap_getenv(char *var)
{
    if (strcmp(var, "DOTNET_SYSTEM_GLOBALIZATION_INVARIANT") == 0 ||
        strcmp(var, "DOTNET_SYSTEM_GLOBALIZATION_PREDEFINED_CULTURES_ONLY") == 0 ||
        strcmp(var, "DOTNET_SYSTEM_BUFFERS_SHAREDARRAYPOOL_MAXPARTITIONCOUNT") == 0)
    {
        return "1";
    }

    return 0;
}

/*@ // The guest's cwd is always "/". __size is trusted to hold it.
    requires __size >= 2;
    requires \valid(__buf + (0 .. 1));
    assigns __buf[0 .. 1];
    ensures \result == __buf;
    ensures __buf[0] == '/' && __buf[1] == '\0';
*/
char *
__wrap_getcwd(char *__buf, int __size)
{
    strcpy(__buf, "/");
    return __buf;
}

/*@ assigns \nothing;
    ensures \result == 1;
*/
int
__wrap_getpid()
{
    return 1;
}

/*@ assigns \nothing;
    ensures \result == 1;
*/
int
__wrap_getegid()
{
    return 1;
}

/*@ assigns \nothing;
    ensures \result == 1;
*/
int
__wrap_geteuid()
{
    return 1;
}

/*@ // Single-CPU guest: only bit 0 (CPU 0) of the affinity mask is set.
    // Like any memset, an empty one still needs a valid pointer.
    requires cpusetsize >= 0;
    requires cpusetsize == 0 ==> \valid_read((char *)mask);
    requires \valid((unsigned char *)mask + (0 .. cpusetsize - 1));
    assigns ((unsigned char *)mask)[0 .. cpusetsize - 1];
    ensures \result == 0;
    ensures cpusetsize > 0 ==> ((unsigned char *)mask)[0] == 0x01;
    ensures \forall integer i; 1 <= i < cpusetsize ==>
        ((unsigned char *)mask)[i] == 0;
*/
int
__wrap_sched_getaffinity(int pid, int cpusetsize, void *mask)
{
    /* Zero out the entire buffer so __sched_cpucount doesn't count garbage */
    memset(mask, 0, (size_t)cpusetsize);
    /*@ assert zeroed: \forall integer i; 0 <= i < cpusetsize ==>
                         ((unsigned char *)mask)[i] == 0; */

    /* Set bit 0 (CPU 0) directly in the raw buffer */
    if (cpusetsize > 0)
        ((unsigned char *)mask)[0] |= 0x01;

    return 0;
}

/*@ assigns \nothing;
    ensures \result == 0;
*/
int
__wrap_sched_getcpu(void)
{
    return 0;
}

/*@ // No file system in the guest: every open fails.
    assigns \nothing;
    ensures \result == -1;
*/
int
__wrap_open(const char *path, int flags, int mode)
{
    return -1;
}


/* The downward bump pointer lives in a FIXED-address cell (the top 8 bytes of
 * RAM, at the address that the linker script of the platform gives
 * g_zk_bump_ptr), so JIT-emitted
 * inline allocation can reference it by a hardcoded constant address and share
 * it with this C allocator. zkVM RAM is zero at boot, so it starts as 0 and is
 * lazily initialised to _kernel_heap_top on first use, exactly as before. */
extern uint8_t *g_zk_bump_ptr;
#define mem g_zk_bump_ptr

/* Companion cell 8 bytes below the bump pointer (also placed by the linker
 * script), holding the lowest address the heap may occupy. JIT-emitted inline
 * allocation loads it to bounds-check its bump before writing, so it has to be
 * published; it is written together with the bump pointer on the first
 * allocation, so the JIT's single guard can be trusted from the very first
 * managed allocation.
 *
 * CONTRACT WITH THE JIT (dotnet-riscv fixup 26): the value is published ONCE,
 * from .init_array - so before __libc_start_main reaches uBootstrap_main, and
 * therefore before any managed code exists - and is never written again. That
 * is what lets the JIT mark its load invariant and hoist it out of loops,
 * paying for the bounds check only once per method instead of once per
 * allocation. Publishing it later, or moving the heap floor at runtime, would
 * silently break every inline allocation site. */
extern uint8_t *g_zk_heap_floor;

/*@ // Where the next allocation starts: the bump pointer, or the top of the
    // heap window while it is still 0 (never used).
    logic uint8_t *zk_bump_start{L} =
        \at(g_zk_bump_ptr, L) == \null ? (uint8_t *)_kernel_heap_top
                                       : \at(g_zk_bump_ptr, L);

    // What the allocator relies on: the window starts 8-byte aligned (the
    // linker script aligns it) and the bump pointer is not above its top.
    // The bump pointer may sit below the bottom: JIT-inlined allocation
    // moves it too.
    predicate zk_heap_state{L} =
        (uintptr_t)_kernel_heap_bottom % 8 == 0 &&
        (uintptr_t)\at(g_zk_bump_ptr, L) <= (uintptr_t)_kernel_heap_top;

    // p .. hi is a range of the heap window.
    predicate zk_heap_range(uint8_t *p, uint8_t *hi) =
        \base_addr(p) == \base_addr(_kernel_heap_bottom) &&
        \base_addr(hi) == \base_addr(_kernel_heap_bottom) &&
        (uint8_t *)_kernel_heap_bottom <= p <= hi &&
        hi <= (uint8_t *)_kernel_heap_top;
*/

/*@ // Publishes the heap floor for JIT-emitted inline allocation. Runs from
    // .init_array, before the runtime entry point, and exactly once.
    assigns g_zk_heap_floor;
    ensures g_zk_heap_floor == (uint8_t *)_kernel_heap_bottom;
*/
__attribute__((constructor))
static void
zk_publish_heap_floor(void)
{
    g_zk_heap_floor = (uint8_t *)_kernel_heap_bottom;
}

/*@ assigns \nothing;
    ensures \result % 8 == 0;
    ensures \result <= x < \result + 8;
*/
static inline uintptr_t
align_down_8_uintptr(uintptr_t x)
{
    /* Same instruction as x & ~7 (andi x, -8) for an unsigned x. */
    return x - x % 8u;
}

/*
 * Heap mark/reset: used by the preinit warmup to drop ephemeral allocations
 * (block/tx/witness/EvmStack buffers from the warmup Execute) after type
 * loading and dispatch-cell resolution have happened. Caller is responsible
 * for ensuring no live reference points into the released region.
 */
/*@ assigns \nothing;
    ensures \result == (void *)g_zk_bump_ptr;
*/
void *
zk_heap_mark(void)
{
    return (void *)mem;
}

/*@ assigns g_zk_bump_ptr;

    behavior restore:
      assumes m != \null;
      ensures g_zk_bump_ptr == (uint8_t *)m;

    behavior noop:
      assumes m == \null;
      ensures g_zk_bump_ptr == \old(g_zk_bump_ptr);

    complete behaviors;
    disjoint behaviors;
*/
void
zk_heap_reset(void *m)
{
    if (m != 0)
        mem = (uint8_t *)m;
}

/*@ // Downward bump allocation. On success the returned block is 8-byte
    // aligned, lies inside [_kernel_heap_bottom, _kernel_heap_top) and is
    // preceded by an 8-byte size header; the bump pointer moves down past
    // header + payload and never back up. On exhaustion the result is NULL
    // and the bump pointer keeps its (possibly lazily initialised) value.
    // The header store is the only memory write besides the bump pointer;
    // it always lands inside the heap window, below the old bump pointer.
    // The body computes with integer addresses, which WP cannot relate to
    // pointers; tests/verify/verify_alloc.c proves it with CBMC instead.
    requires zk_heap_state;
    assigns g_zk_bump_ptr;
    assigns ((uint8_t *)_kernel_heap_bottom)
        [0 .. zk_bump_start - (uint8_t *)_kernel_heap_bottom - 1];
    ensures zk_heap_state;
    ensures \result == \null ==> g_zk_bump_ptr == zk_bump_start{Pre};
    ensures \result != \null ==>
        (uintptr_t)\result % 8 == 0 &&
        0 < (uintptr_t)\result <= UINTPTR_MAX &&
        zk_heap_range((uint8_t *)\result - 8, zk_bump_start{Pre}) &&
        (uint8_t *)\result + n <= zk_bump_start{Pre} &&
        \valid((uint8_t *)\result + (0 .. n - 1)) &&
        \valid((uint64_t *)((uint8_t *)\result - 8)) &&
        *(uint64_t *)((uint8_t *)\result - 8) >= n &&
        g_zk_bump_ptr == (uint8_t *)\result - 8;
*/
void *
__wrap___libc_malloc_impl(unsigned long n)
{
    /* Downward bump allocation. zkVM RAM is zero-initialised and the heap
     * never reuses memory, so every handed-out block is already all-zero.
     * Each block is preceded by an 8-byte size header (used by realloc). */
    if (mem == 0)
        mem = (uint8_t *)_kernel_heap_top;

    size_t req_aligned = ((size_t)n + 7u) & ~(size_t)7u;

    /* Bounds check: return NULL instead of writing below the heap and
     * silently corrupting the caller's stack (the historic pc=0 crash).
     * Compared against the remaining space, NOT via the subtracted
     * pointer: for n larger than mem's distance to zero the subtraction
     * would wrap past the top of the address space, sail over the old
     * `new_len < bottom` check and put the size header on a wild address.
     * JIT-inlined allocation shares the bump pointer, so it may already sit
     * below the floor; the remaining space would then wrap as well. */
    if ((uintptr_t)mem < (uintptr_t)_kernel_heap_bottom)
        return NULL;
    uintptr_t avail = (uintptr_t)mem - (uintptr_t)_kernel_heap_bottom;
    if (req_aligned < (size_t)n ||      /* n + 7 wrapped */
        req_aligned + 8u < req_aligned || /* + header wrapped */
        req_aligned + 8u > avail)
        return NULL;

    uintptr_t new_tmp = align_down_8_uintptr((uintptr_t)mem - req_aligned);
    uintptr_t new_len = new_tmp - 8u;

    mem = (uint8_t *)new_len;
    *(uint64_t *)new_len = (uint64_t)req_aligned;
    return (void *)new_tmp;
}

/* __wrap_RhpNewFast is gone: object allocation now flows through the
 * runtime's own riscv64 AllocFast.S fast path (inline ee_alloc_context bump,
 * budget refilled by uGCHeap::Alloc) and the GcAllocInternal slow path. The
 * slow path ultimately lands in this file's wrapped malloc, so all managed
 * memory still comes from the same downward bump heap. */

/*@ // The bump heap never reuses memory: free is a no-op by design.
    assigns \nothing;
*/
void
__wrap___libc_free(void *p)
{
    (void)p;
}

/*@ // Grow-only realloc over the bump heap. A non-null p must have been
    // produced by __wrap___libc_malloc_impl, so its 8-byte size header at
    // p-8 is readable. Shrinking or fitting requests return p unchanged;
    // growth allocates a fresh block and copies the old payload. The block
    // lies above the bump pointer, as every live block does.
    requires zk_heap_state;
    requires p == \null ||
        (\valid_read((uint64_t *)((uint8_t *)p - 8)) &&
         \valid_read((uint8_t *)p +
             (0 .. *(uint64_t *)((uint8_t *)p - 8) - 1)) &&
         (*(uint64_t *)((uint8_t *)p - 8) == 0 ==>
             \valid_read((uint8_t *)p)) &&
         (\base_addr(zk_bump_start) == \base_addr(p) ==>
             zk_bump_start <= (uint8_t *)p - 8));
    assigns g_zk_bump_ptr;
    assigns ((uint8_t *)_kernel_heap_bottom)
        [0 .. zk_bump_start - (uint8_t *)_kernel_heap_bottom - 1];
    ensures zk_heap_state;

    behavior fresh:
      assumes p == \null;
      ensures \result == \null || (uintptr_t)\result % 8 == 0;

    behavior fits:
      assumes p != \null && *((uint64_t *)((uint8_t *)p - 8)) >= n;
      ensures \result == p;
      ensures g_zk_bump_ptr == \old(g_zk_bump_ptr);

    behavior grow:
      assumes p != \null && *((uint64_t *)((uint8_t *)p - 8)) < n;
      ensures \result == \null || (uintptr_t)\result % 8 == 0;
      ensures \result != \null ==>
          \forall integer i;
              0 <= i < \old(*(uint64_t *)((uint8_t *)p - 8)) ==>
                  ((char *)\result)[i] == \old(((char *)p)[i]);

    complete behaviors;
    disjoint behaviors;
*/
void *
__wrap___libc_realloc(void *p, unsigned long n)
{
    void     *tmp;
    uint64_t *len;

    if (!p)
    {
        return __wrap___libc_malloc_impl(n);
    }

    len = (uint64_t *)((uint8_t *)p - 8u);

    if (*len >= (uint64_t)n)
    {
        /* Existing block is big enough */
        return p;
    }

    tmp = __wrap___libc_malloc_impl(n);
    if (!tmp)
    {
        return 0;
    }

    /*@ assert old_block_kept:
          *len == \at(*(uint64_t *)((uint8_t *)p - 8), Pre) &&
          \forall integer i; 0 <= i < *len ==>
              ((char *)p)[i] == \at(((char *)p)[i], Pre);
    */
    memcpy(tmp, p, (size_t)*len);
    /*@ assert copied:
          \forall integer i; 0 <= i < *len ==>
              ((char *)tmp)[i] == \at(((char *)p)[i], Pre);
    */
    return tmp;
}

/*
 * Optimized calloc
 */
/*@ // Zeroing is free: zkVM RAM is zero at boot and the heap never reuses
    // memory, so every block from the bump allocator is already all-zero.
    requires zk_heap_state;
    assigns g_zk_bump_ptr;
    assigns ((uint8_t *)_kernel_heap_bottom)
        [0 .. zk_bump_start - (uint8_t *)_kernel_heap_bottom - 1];
    ensures zk_heap_state;

    behavior overflow:
      assumes nmemb != 0 && nmemb * size > 0xFFFFFFFFFFFFFFFF;
      ensures \result == \null;

    behavior ok:
      assumes nmemb == 0 || nmemb * size <= 0xFFFFFFFFFFFFFFFF;
      ensures \result == \null || (uintptr_t)\result % 8 == 0;
      ensures \result != \null ==>
          \valid((uint8_t *)\result + (0 .. nmemb * size - 1));

    complete behaviors;
    disjoint behaviors;
*/
void *
__wrap_calloc(unsigned long nmemb, unsigned long size)
{
    size_t total = (size_t)nmemb * (size_t)size;

    if (nmemb != 0 && total / nmemb != size)
        return NULL;

    /* No memset: the bump allocator hands out fresh zero RAM. */
    return __wrap___libc_malloc_impl((unsigned long)total);
}

/*@ // Single-threaded guest: thread creation "succeeds" without creating
    // anything. Callers only check the status.
    assigns \nothing;
    ensures \result == 0;
*/
int
__wrap_pthread_create(void *, void *, void *, void *)
{
    return 0;
}

/*@ assigns \nothing;
    ensures \result == 0;
*/
int
__wrap_pthread_sigmask(int how, void *set, void *oldset)
{
    return 0;
}

/*
 * The real PalGetMaximumStackBounds() calls pthread_getattr_np() +
 * pthread_attr_getstack() to probe the main thread's stack.  Under static musl
 * that path invokes mremap(NULL, 0, 0, 0), which fails with EINVAL on RISC-V
 * Linux and aborts runtime startup before Main().  The guest's only stack is
 * the window the linker script reserves, so report that.
 */
#ifdef __FRAMAC__
/* Only the addresses are used; WP's byte-level memory model needs a size. */
extern const char _init_stack_bottom[1];
extern const char _init_stack_top[1];
#else
extern const char _init_stack_bottom[];
extern const char _init_stack_top[];
#endif

/*@ // NativeAOT expects the lower bound first, followed by the upper bound.
    requires \valid(stack_low) && \valid(stack_high);
    requires \separated(stack_low, stack_high);
    assigns *stack_low, *stack_high;
    ensures \result == 1;
    ensures *stack_low == (void *)_init_stack_bottom;
    ensures *stack_high == (void *)_init_stack_top;
*/
int
__wrap__Z24PalGetMaximumStackBoundsPPvS0_(void **stack_low, void **stack_high)
{
    *stack_low = (void *)_init_stack_bottom;
    *stack_high = (void *)_init_stack_top;
    return 1;
}

/*@ // No clock in the deterministic guest; callers see a failed read and
    // fall back to their zero-time paths.
    assigns \nothing;
    ensures \result == -1;
*/
int
__wrap___clock_gettime(int clk, void *ts)
{
    return -1;
}

/*@ assigns \nothing;
    ensures \result == -1;
*/
int
__wrap_clock_gettime(int clk, void *ts)
{
    return -1;
}

/*@ assigns \nothing;
    ensures \result == 0;
*/
int
__wrap___malloc_allzerop(void *)
{
    return 0;
}

/* What mmap returns on failure; callers compare with it, not with NULL. */
#define ZK_MAP_FAILED ((void *)-1)

/*@ // Anonymous mappings degrade to bump allocations; every other mmap
    // caller is stubbed out elsewhere. Hint address, protection and flags
    // are ignored. A length that is not positive, or a heap that cannot
    // hold it, gives MAP_FAILED, as for a real mmap.
    requires zk_heap_state;
    assigns g_zk_bump_ptr;
    assigns ((uint8_t *)_kernel_heap_bottom)
        [0 .. zk_bump_start - (uint8_t *)_kernel_heap_bottom - 1];
    ensures zk_heap_state;
    ensures length <= 0 ==> \result == (void *)-1;
    ensures \result == (void *)-1 ||
            (\result != \null && (uintptr_t)\result % 8 == 0);
*/
void *
__wrap_mmap(void *addr, int length, int prot, int flags,
            int fd, int offset)
{
    if (length <= 0)
        return ZK_MAP_FAILED;

    void *p = __wrap___libc_malloc_impl((unsigned long)length);
    return p != 0 ? p : ZK_MAP_FAILED;
}

/*@ assigns \nothing;
    ensures \result == 0;
*/
int
__wrap_munmap(void *addr, int length)
{
    return 0;
}


/*@ assigns \nothing;
    ensures \result == 0;
*/
int
__wrap_mlock(const void *addr, int len)
{
    return 0;
}

/*@ assigns \nothing;
    ensures \result == 0;
*/
int
__wrap_munlock(const void *addr, int len)
{
    return 0;
}

/*@ assigns \nothing;
    ensures \result == 0;
*/
int
__wrap_mlockall(int flags)
{
    return 0;
}

/*@ assigns \nothing;
    ensures \result == 0;
*/
int
__wrap_munlockall(void)
{
    return 0;
}

/*@ // Nothing to yield to on a single-threaded guest.
    assigns \nothing;
    ensures \result == 0;
*/
int
__wrap_sched_yield(void)
{
    return 0;
}

/*@ // No signals are ever delivered; oldact is deliberately not filled in
    // (no caller in the runtime reads it back).
    assigns \nothing;
    ensures \result == 0;
*/
int
__wrap_sigaction(int signum, void *act, void *oldact)
{
    return 0;
};

/*@ // SIG_DFL (null) is reported as the previous handler.
    assigns \nothing;
    ensures \result == \null;
*/
void *
__wrap_signal(int signum, void *handler)
{
    return 0;
}

/*
 * A small vfprintf. musl's real vfprintf lives in a translation unit that also
 * defines fmt_fp (the %f/%e/%g/%a float formatter) and the full printf state
 * machine. The guest needs neither. Every printf/fprintf/snprintf/vsnprintf
 * routes through vfprintf, so wrapping it (and never referencing
 * __real_vfprintf) keeps that whole object out of the link, and what is left
 * is a formatter short enough to read and to fuzz.
 *
 * This reimplementation covers the conversions the runtime's diagnostic paths
 * use (crash dumps, libunwind logging, allocator warnings): %c %s %d/%i %u
 * %x/%X %o %p %% with l/ll/z/j/t length modifiers and basic width / zero / left
 * / precision handling for strings. Float conversions never occur in the guest;
 * if one is ever passed it is consumed from the va_list (variadic doubles
 * arrive in integer registers under the RISC-V calling convention, so this
 * needs no FP) and emitted as "<float>" rather than formatted.
 */
extern int fputc(int c, FILE *stream);

/*@ // Byte-exact emission via fputc; the stream object is the only thing
    // written.
    requires \valid(f);
    requires n >= 0;
    requires \valid_read(s + (0 .. n - 1));
    assigns *f;
    ensures \result == n;
*/
static int
zkvm_emit(FILE *f, const char *s, int n)
{
    int i;
    /*@ loop invariant 0 <= i <= n;
        loop assigns i, *f;
        loop variant n - i;
    */
    for (i = 0; i < n; i++)
        fputc((unsigned char)s[i], f);
    return n;
}

/*@ // n copies of c, the padding of a field.
    requires \valid(f);
    requires n >= 0;
    assigns *f;
*/
static void
zkvm_pad(FILE *f, int c, int n)
{
    /*@ loop invariant 0 <= n;
        loop assigns n, *f;
        loop variant n;
    */
    for (; n > 0; n--)
        fputc(c, f);
}

/*@ // Shallow contract: full printf semantics is out of scope for ACSL
    // (variadic arguments and the opaque FILE stream). The properties that
    // matter to callers: the format string is only read, the character
    // count is non-negative, and no floating-point value is ever touched
    // (float conversions skip their argument and emit "<float>"). The count is -1 when it would not fit in an int, as
    // musl returns with EOVERFLOW.
    requires \valid(f);
    requires valid_read_string(fmt);
    ensures \result >= -1;
*/
int
__wrap_vfprintf(FILE *f, const char *fmt, va_list ap)
{
    int total = 0;
    const char *p = fmt;

    while (*p) {
        if (*p != '%') {
            if (total == INT_MAX)
                goto overflow;
            fputc((unsigned char)*p++, f);
            total++;
            continue;
        }
        p++; /* skip '%' */

        int left = 0, zero = 0, plus = 0, space = 0, alt = 0;
        for (;; p++) {
            if (*p == '-') left = 1;
            else if (*p == '0') zero = 1;
            else if (*p == '+') plus = 1;
            else if (*p == ' ') space = 1;
            else if (*p == '#') alt = 1;
            else break;
        }

        int width = 0;
        if (*p == '*') {
            width = va_arg(ap, int);
            p++;
            if (width < 0) {
                if (width == INT_MIN)
                    goto overflow;
                left = 1;
                width = -width;
            }
        } else {
            while (*p >= '0' && *p <= '9') {
                if (width > (INT_MAX - (*p - '0')) / 10)
                    goto overflow;
                width = width * 10 + (*p++ - '0');
            }
        }

        int prec = -1;
        if (*p == '.') {
            p++;
            prec = 0;
            if (*p == '*') { prec = va_arg(ap, int); p++; }
            else while (*p >= '0' && *p <= '9') {
                if (prec > (INT_MAX - (*p - '0')) / 10)
                    goto overflow;
                prec = prec * 10 + (*p++ - '0');
            }
        }

        /* The argument's size: 0 = int, 1 = long, 2 = long long. size_t
         * and ptrdiff_t are long-sized on both ABIs, intmax_t is long long.
         * Each conversion reads the type that was passed: on riscv64 an int
         * argument is sign-extended in its slot, unsigned ones too, so
         * reading it as a long would misprint every value with bit 31 set;
         * on riscv32 a size_t read as a long long would take two slots. */
        int lng = 0;
        for (;;) {
            if (*p == 'l') { lng++; p++; }
            else if (*p == 'z' || *p == 't') { lng = 1; p++; }
            else if (*p == 'j') { lng = 2; p++; }
            else if (*p == 'h') { p++; }
            else break;
        }

        char conv = *p ? *p++ : 0;
        char buf[32];
        const char *out = buf;
        int outlen = 0;
        char sign = 0;

        switch (conv) {
            case '%': buf[0] = '%'; outlen = 1; break;
            case 'c': buf[0] = (char)va_arg(ap, int); outlen = 1; break;
            case 's': {
                out = va_arg(ap, const char *);
                if (out == 0) out = "(null)";
                outlen = 0;
                while (out[outlen] && (prec < 0 || outlen < prec)) {
                    if (outlen == INT_MAX)
                        goto overflow;
                    outlen++;
                }
                break;
            }
            case 'd': case 'i': {
                long long v = (lng >= 2) ? va_arg(ap, long long)
                            : (lng == 1) ? (long long)va_arg(ap, long)
                            : (long long)va_arg(ap, int);
                unsigned long long m;
                if (v < 0) { sign = '-'; m = (unsigned long long)(-(v + 1)) + 1ULL; }
                else { m = (unsigned long long)v; if (plus) sign = '+'; else if (space) sign = ' '; }
                char *e = buf + sizeof(buf); char *b = e;
                do { *--b = (char)('0' + (m % 10)); m /= 10; } while (m);
                out = b; outlen = (int)(e - b);
                break;
            }
            case 'u': case 'x': case 'X': case 'o': case 'p': {
                unsigned long long m;
                int base = 10; const char *digits = "0123456789abcdef";
                if (conv == 'x') base = 16;
                else if (conv == 'X') { base = 16; digits = "0123456789ABCDEF"; }
                else if (conv == 'o') base = 8;
                if (conv == 'p') { base = 16; alt = 1; m = (unsigned long long)(uintptr_t)va_arg(ap, void *); }
                else m = (lng >= 2) ? va_arg(ap, unsigned long long)
                       : (lng == 1) ? (unsigned long long)va_arg(ap, unsigned long)
                       : (unsigned long long)va_arg(ap, unsigned int);
                char *e = buf + sizeof(buf); char *b = e;
                do { *--b = digits[m % base]; m /= (unsigned)base; } while (m);
                if (alt && base == 16) { *--b = (conv == 'X') ? 'X' : 'x'; *--b = '0'; }
                out = b; outlen = (int)(e - b);
                break;
            }
            case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A':
                /* Skip the double: va_arg only advances past its slot (it
                 * arrives in integer registers under the soft-float ABI), so
                 * no floating-point instruction is involved. */
                (void)va_arg(ap, double);
                out = "<float>"; outlen = 7;
                break;
            default:
                buf[0] = '%'; buf[1] = conv ? conv : '?'; outlen = 2;
                break;
        }

        int bodylen = outlen + (sign ? 1 : 0);
        int pad = width > bodylen ? width - bodylen : 0;

        /* The whole field, then the count: nothing of a field that would
         * overflow the count is written. */
        if (bodylen + pad > INT_MAX - total)
            goto overflow;

        /* One of the three paddings applies: right-aligned with spaces or
         * zeros, or left-aligned. */
        if (!left && !zero) zkvm_pad(f, ' ', pad);
        if (sign) fputc(sign, f);
        if (!left && zero) zkvm_pad(f, '0', pad);
        zkvm_emit(f, out, outlen);
        if (left) zkvm_pad(f, ' ', pad);
        total += bodylen + pad;
    }

    return total;

overflow:
    errno = EOVERFLOW;
    return -1;
}
/* ------------------------------------------------------------------------
 * The platform interface. pal.o is built once and shared by every platform,
 * so what differs between the zkVMs - how the guest ends, where console
 * output goes, whether a raw syscall can be serviced - is not here: the entry
 * object of the platform (platform/entry.S in its bflat-* package) defines
 * these functions, and pal calls them. docs/manifest.md lists the contract.
 *
 *   zkvm_platform_exit     required: end the guest with an exit code
 *   zkvm_platform_write    optional: console output; without it, it is lost
 *   zkvm_platform_syscall  optional: a raw Linux syscall; without it, -1
 *
 * The optional ones are weak references: a platform that does not define
 * them gets the default. Host builds (the fuzz harnesses) use none of them.
 * ------------------------------------------------------------------------ */
/*@ // Ends the guest at the emulator level; never returns.
    terminates \false;
    assigns \nothing;
    ensures \false;
*/
extern void zkvm_platform_exit(long code) __attribute__((noreturn));
/*@ // The bytes leave the guest; no C object is written.
    requires len > 0 ==> \valid_read(buf + (0 .. len - 1));
    assigns \nothing;
*/
extern void zkvm_platform_write(int fd, const char *buf, int len) __attribute__((weak));
/*@ // The effects of a raw syscall are not known here: no assigns clause,
    // so a caller assumes that anything may be written.
    requires \true;
*/
extern long zkvm_platform_syscall(long number, long arg1, long arg2, long arg3,
                                  long arg4, long arg5, long arg6) __attribute__((weak));

/*@ // riscv_flush_icache (0x11b / 283) is a no-op on the zkVM (no icache);
    // everything else goes to the platform, or fails without one. The
    // effects of the platform's syscall cannot be specified here.
    behavior flush_icache:
      assumes number == 0x11b;
      ensures \result == 0;
*/
long
__wrap_syscall(long number, ...)
{
    va_list args;
    long arg1, arg2, arg3, arg4, arg5, arg6;

    va_start(args, number);
    arg1 = va_arg(args, long);
    arg2 = va_arg(args, long);
    arg3 = va_arg(args, long);
    arg4 = va_arg(args, long);
    arg5 = va_arg(args, long);
    arg6 = va_arg(args, long);
    va_end(args);

    switch (number) {
        case 0x11b:
            return 0;

        default:
            /* A platform that emulates Linux syscalls forwards them. On the
             * others a raw syscall would end the guest (an unknown id is a
             * hard error, or there is no ecall handler at all), so it fails:
             * the callers (NUMASupportInitialize's get_mempolicy, membarrier
             * probes) all cope with a failure. */
            if (zkvm_platform_syscall)
                return zkvm_platform_syscall(number, arg1, arg2, arg3, arg4, arg5, arg6);
            return -1;
    }
}

#if !defined(__riscv)
/*@ // musl's _Exit: ends the process without atexit handlers or flushing.
    terminates \false;
    assigns \nothing;
    ensures \false;
*/
extern void _Exit(int) __attribute__((noreturn));
#endif

/* Clean zkVM termination. musl's exit()/_Exit()/abort() issue exit_group,
 * which a zkVM does not take as the end of the program, so pal wraps them
 * (--wrap=exit/_Exit/abort) and ends the guest with the platform's own
 * sequence. */
/*@ // Terminates the guest with the platform's exit sequence. It ends the
    // program at the emulator level - invisible to ACSL, hence
    // ensures \false rather than an exits clause: this function never
    // returns and never reaches C's exit(). As for C's exit(), ending the
    // program counts as not terminating.
    terminates \false;
    assigns \nothing;
    ensures \false;
*/
__attribute__((noreturn))
static void
zkvm_raw_exit(long code)
{
#if defined(__riscv)
    zkvm_platform_exit(code);
#else
    /* Host builds (fuzz harnesses) have no zkVM; _Exit keeps the same
     * no-atexit, no-flush termination contract. */
    _Exit((int)code);
#endif
}

/* Guest console, for rhp's __wrap_SystemNative_Write and noos's trap
 * message, which reach it through a WEAK reference because they are linked
 * and unit tested without pal. The platform decides where the bytes go; a
 * platform without a host-visible console swallows them. */
/*@ requires len >= 0;
    requires \valid_read(buf + (0 .. len - 1));
    assigns \nothing;
    ensures \result == len;
*/
int
zkvm_console_write(int fd, const char *buf, int len)
{
    if (len > 0 && buf != (void *)0 && zkvm_platform_write)
        zkvm_platform_write(fd, buf, len);
    return len;
}

/* Nethermind.Zkvm.Abstractions binds its console (IO.PrintLine) to
 * sys_write(fd, buf, len). Not every bindings library exports one, and then
 * the link fails. Weak, so a bindings library that does define it keeps its
 * own. */
/*@ requires nbytes <= 0x7fffffff; requires \valid_read(buf + (0 .. nbytes - 1));
    assigns \nothing; */
__attribute__((weak)) void
sys_write(unsigned int fd, const unsigned char *buf, unsigned long nbytes)
{
    zkvm_console_write((int)fd, (const char *)buf, (int)nbytes);
}

/*@ terminates \false;
    assigns \nothing;
    ensures \false;
*/
__attribute__((noreturn))
void
__wrap_exit(int code)
{
    zkvm_raw_exit(code);
}

/*@ terminates \false;
    assigns \nothing;
    ensures \false;
*/
__attribute__((noreturn))
void
__wrap__Exit(int code)
{
    zkvm_raw_exit(code);
}

/*@ terminates \false;
    assigns \nothing;
    ensures \false;
*/
__attribute__((noreturn))
void
__wrap_abort(void)
{
    zkvm_raw_exit(134); /* 128 + SIGABRT, conventional abort exit code */
}

/*@ // uGC has no bridge; the runtime's bridge paths stay dormant.
    assigns \nothing;
    ensures \result == 0;
*/
int RhIsGCBridgeActive(void)
{
    return 0;
}

/*@ assigns \nothing;
    ensures \result == -1;
*/
int
__wrap___stdio_write(int fd, const void *buf, int count)
{
    return -1;
}

/*@ assigns \nothing;

    behavior child_max:
      assumes n == 1;
      ensures \result == 100;
    behavior clk_tck:
      assumes n == 2;
      ensures \result == 100;
    behavior pagesize:
      assumes n == 30;
      ensures \result == 4096;
    behavior nprocessors_conf:
      assumes n == 83;
      ensures \result == 1;
    behavior nprocessors_onln:
      assumes n == 84;
      ensures \result == 1;
    behavior phys_pages:
      assumes n == 85;
      ensures \result == 65536;
    behavior other:
      assumes n != 1 && n != 2 && n != 30 && n != 83 && n != 84 && n != 85;
      ensures \result == 0;

    complete behaviors;
    disjoint behaviors;
*/
int
__wrap_sysconf(int n)
{
    switch (n) {
    case 1:  /* _SC_CHILD_MAX */
        return 100;
    case 2:  /* _SC_CLK_TCK */
        return 100;
    case 30: /* _SC_PAGESIZE / _SC_PAGE_SIZE */
        return 4096;
    case 83: /* _SC_NPROCESSORS_CONF */
        return 1;
    case 84: /* _SC_NPROCESSORS_ONLN */
        return 1;
    case 85: /* _SC_PHYS_PAGES */
        return 65536;
    default:
        return 0;
    }
}

/*
 * SystemNative_AlignedAlloc (libSystem.Native) and any other over-aligned
 * request tail-call libc aligned_alloc/posix_memalign/memalign. On stock musl
 * (mallocng) those walk in-band chunk metadata that the bump allocator never
 * writes - the meta read lands near null and aborts the guest during runtime
 * startup (ziskemu: "Mem::read section not found addr 0x10"). Route them
 * through the bump heap instead. The heap grows downward and hands out
 * 8-byte-aligned blocks; for a stronger alignment, over-allocate by `align`
 * and round the block's low address up so at least `size` bytes remain above
 * the returned pointer. free() is a no-op, so the lost prefix never matters.
 */
/*@ // Alignments above 8 are honored by over-allocating `align` extra bytes
    // and rounding the block start up, so at least `size` bytes remain above
    // the returned pointer; free() is a no-op, so the lost prefix leaks by
    // design. Callers pass power-of-two alignments (C11 aligned_alloc
    // contract); the rounding mask is only meaningful for those.
    // pow2_rounding follows from the lemma pow2_round_down.
    requires align <= 8 || (align & (align - 1)) == 0;
    requires zk_heap_state;
    assigns g_zk_bump_ptr;
    assigns ((uint8_t *)_kernel_heap_bottom)
        [0 .. zk_bump_start - (uint8_t *)_kernel_heap_bottom - 1];
    ensures zk_heap_state;
    ensures \result != \null ==> 0 < (uintptr_t)\result <= UINTPTR_MAX;

    behavior small_align:
      assumes align <= 8;
      ensures \result == \null || (uintptr_t)\result % 8 == 0;

    behavior big_align:
      assumes align > 8;
      ensures pow2_rounding:
          \result == \null || (uintptr_t)\result % align == 0;

    complete behaviors;
    disjoint behaviors;
*/
void *
__wrap_aligned_alloc(unsigned long align, unsigned long size)
{
    void     *p;
    uintptr_t a;

    if (align <= 8u)
        return __wrap___libc_malloc_impl(size);

    /* size + align must not wrap: a wrapped total would allocate a tiny
     * block and hand back a pointer with fewer than `size` bytes above it. */
    if (size + align < size)
        return NULL;

    p = __wrap___libc_malloc_impl(size + align);
    if (!p)
        return NULL;

    a = ((uintptr_t)p + (align - 1u)) & ~((uintptr_t)align - 1u);
    return (void *)a;
}

/*@ // *out is a live object, so it is neither the bump pointer nor in the
    // free part of the heap below it.
    requires \valid(out);
    requires \separated(out, &g_zk_bump_ptr);
    requires \separated(out, (uint8_t *)_kernel_heap_bottom +
        (0 .. zk_bump_start - (uint8_t *)_kernel_heap_bottom - 1));
    requires align <= 8 || (align & (align - 1)) == 0;
    requires zk_heap_state;
    assigns *out, g_zk_bump_ptr;
    assigns ((uint8_t *)_kernel_heap_bottom)
        [0 .. zk_bump_start - (uint8_t *)_kernel_heap_bottom - 1];
    ensures zk_heap_state;
    ensures \result == 0 || \result == 12;
    ensures \result == 0 ==> (uintptr_t)*out != 0 &&
        (uintptr_t)*out % (align <= 8 ? 8 : align) == 0;
    ensures \result == 12 ==> *out == \old(*out);
*/
int
__wrap_posix_memalign(void **out, unsigned long align, unsigned long size)
{
    void *p = __wrap_aligned_alloc(align, size);

    if (!p)
        return 12; /* ENOMEM */
    *out = p;
    return 0;
}

/*@ requires align <= 8 || (align & (align - 1)) == 0;
    requires zk_heap_state;
    assigns g_zk_bump_ptr;
    assigns ((uint8_t *)_kernel_heap_bottom)
        [0 .. zk_bump_start - (uint8_t *)_kernel_heap_bottom - 1];
    ensures zk_heap_state;
    ensures \result == \null ||
        (uintptr_t)\result % (align <= 8 ? 8 : align) == 0;
*/
void *
__wrap_memalign(unsigned long align, unsigned long size)
{
    return __wrap_aligned_alloc(align, size);
}

/* Allocation for a runtime that cannot handle NULL from its allocator: a
 * platform binds that runtime's allocator hook to this function (for example,
 * the ZisK platform binds the ziskos Rust allocator, whose NULL goes to a
 * panic handler that spins until the emulator's step limit).
 * Note the argument order: size first, as those hooks have it. */
/*@ // Never returns NULL: on exhaustion it halts the guest instead, which
    // counts as not terminating.
    requires align <= 8 || (align & (align - 1)) == 0;
    requires zk_heap_state;
    terminates \false;
    assigns g_zk_bump_ptr;
    assigns ((uint8_t *)_kernel_heap_bottom)
        [0 .. zk_bump_start - (uint8_t *)_kernel_heap_bottom - 1];
    ensures zk_heap_state;
    ensures \result != \null;
    ensures (uintptr_t)\result % (align <= 8 ? 8 : align) == 0;
    exits \exit_status == 134;
*/
void *
zkvm_alloc_or_abort(uint32_t bytes, uint32_t align)
{
    static const char msg[] = "out of memory\n";
    void *p = __wrap_aligned_alloc(align, bytes);

    if (p == NULL) {
        sys_write(2, (const unsigned char *)msg, sizeof(msg) - 1);
        __wrap_abort();
    }
    return p;
}

/*
 * Per-call heap arena for the zkVM accelerator API (zkvm_accelerators.h).
 *
 * A bindings library can allocate scratch memory behind some of these
 * functions - ziskos, for example, allocates the modexp limb vectors and the
 * MSM and pairing buffers - from the bump heap above, which never frees. A block calling an accelerator tens of
 * thousands of times
 * exhausts the heap: a 200M-gas block of minimum-cost MODEXP calls runs out
 * after ~72k calls. Upstream ziskos solves the same problem in its staticlib
 * build by rewinding its heap on every host-facing call (reset_sys_alloc);
 * this does the same for the shared heap.
 *
 * Rewinding is safe because:
 *   - every function in the API returns its results through caller-provided
 *     buffers, so nothing allocated during the call is reachable afterwards;
 *   - ziskos keeps no heap-allocated state across calls;
 *   - no managed code runs inside the call, so the managed allocator, which
 *     bumps the same pointer, cannot interleave with it.
 * The released range is zeroed, because both the managed allocator and
 * calloc rely on the heap handing out zeroed memory.
 *
 * The wrappers forward eight integer registers. Every function in the API
 * takes at most seven integer or pointer arguments and returns an integer
 * status, so a0-a7 carry them all and nothing is passed on the stack.
 */
/*@ assigns \nothing;
    ensures \result == g_zk_bump_ptr;
*/
static inline uint8_t *
zk_accel_enter(void)
{
    return mem;
}

/*@ // Rewinds the bump pointer to mark and zeroes what was handed out since
    // then: the bytes from the bump pointer up to mark, or up to the top of
    // the window for a NULL mark. Those bytes are part of the window.
    requires g_zk_bump_ptr == mark ||
        zk_heap_range(g_zk_bump_ptr,
                      mark != \null ? mark : (uint8_t *)_kernel_heap_top);
    assigns g_zk_bump_ptr;
    assigns ((uint8_t *)_kernel_heap_bottom)
        [0 .. (uint8_t *)_kernel_heap_top - (uint8_t *)_kernel_heap_bottom - 1];
    ensures g_zk_bump_ptr == mark;
    ensures \old(g_zk_bump_ptr) != mark ==>
        \forall integer i;
            0 <= i < (mark != \null ? mark : (uint8_t *)_kernel_heap_top) -
                     \old(g_zk_bump_ptr) ==>
                ((char *)\old(g_zk_bump_ptr))[i] == 0;
*/
static void
zk_accel_leave(uint8_t *mark)
{
    /* A NULL mark is the never-used heap, which starts at its top. */
    uint8_t *top = mark != NULL ? mark : (uint8_t *)_kernel_heap_top;
    uint8_t *cur = mem;

    if (cur != NULL && cur < top)
        memset(cur, 0, (size_t)(top - cur));
    mem = mark;
}

/* The __real_ references are weak so that a guest linking no bindings
 * library, which leaves them undefined, still links. The wrappers are only
 * reached through --wrap, which requires the bindings library.
 *
 * The contracts have no assigns clause because the forwarded call writes the
 * caller's output buffers, which the wrapper knows nothing about; they state
 * only what is known. The bindings library allocates only through the bump
 * allocator, which moves the bump pointer down inside the heap window; the
 * wrapper rewinds it. */
#define ZK_ACCEL_ARENA(name)                                                   \
    /*@ requires zk_heap_state;                                                \
        ensures g_zk_bump_ptr == \old(g_zk_bump_ptr) ||                        \
            zk_heap_range(g_zk_bump_ptr, zk_bump_start{Pre}); */               \
    extern long __real_##name(uintptr_t, uintptr_t, uintptr_t, uintptr_t,      \
                              uintptr_t, uintptr_t, uintptr_t, uintptr_t)      \
        __attribute__((weak));                                                 \
    /*@ requires zk_heap_state;                                                \
        ensures g_zk_bump_ptr == \old(g_zk_bump_ptr); */                       \
    long __wrap_##name(uintptr_t a0, uintptr_t a1, uintptr_t a2, uintptr_t a3, \
                       uintptr_t a4, uintptr_t a5, uintptr_t a6, uintptr_t a7) \
    {                                                                          \
        uint8_t *mark = zk_accel_enter();                                      \
        long status = __real_##name(a0, a1, a2, a3, a4, a5, a6, a7);           \
        zk_accel_leave(mark);                                                  \
        return status;                                                         \
    }

/* An arena is defined here for each function that some bindings library is
 * known to allocate in; for the rest it is pure overhead, up to 0.7% of a
 * block made of cheap SHA-256 calls. The bindings manifest of a package
 * decides which of these are wrapped, and the package records how it measured
 * that (bflat-libziskos: ziskemu counts of allocator calls per call). */
ZK_ACCEL_ARENA(zkvm_bls12_g1_msm)
ZK_ACCEL_ARENA(zkvm_bls12_g2_msm)
ZK_ACCEL_ARENA(zkvm_bls12_pairing)
ZK_ACCEL_ARENA(zkvm_bn254_pairing)
ZK_ACCEL_ARENA(zkvm_keccak256)
ZK_ACCEL_ARENA(zkvm_kzg_point_eval)
ZK_ACCEL_ARENA(zkvm_modexp)
ZK_ACCEL_ARENA(zkvm_secp256k1_verify)

/*
 * musl's scanf/float-parsing cluster (vfscanf.o -> floatscan.o -> fmodl.o).
 * The only in-image callers are the CGroup probes (InitializeCGroup and
 * friends), which on a zkVM can never open their /proc and /sys inputs, so
 * EOF ("matched nothing") is the honest answer. Wrapping the entry points
 * says that in a few lines and keeps those archive members out of the link
 * entirely: every reference is redirected here, so the linker never pulls
 * the members in.
 */
/*@ // EOF, no conversions performed, nothing consumed or written.
    assigns \nothing;
    ensures \result == -1;
*/
int
__wrap_vfscanf(void *stream, const char *fmt, void *ap)
{
    (void)stream;
    (void)fmt;
    (void)ap;
    return -1; /* EOF: no conversions performed */
}

/*@ assigns \nothing;
    ensures \result == -1;
*/
int
__wrap___isoc99_vfscanf(void *stream, const char *fmt, void *ap)
{
    return __wrap_vfscanf(stream, fmt, ap);
}

/* strtod-family backend; only linked via wrappers that never run on a zkVM.
 * Returns 0 ("no number parsed"). */
/*@ // "No number parsed".
    assigns \nothing;
    ensures \result == 0;
*/
long double
__wrap___floatscan(void *f, int prec, int pok)
#ifdef __FRAMAC__
/* WP has no model for a 128-bit long double, even in a function it does
 * not prove: the analysis sees the declaration and its contract only. */
;
#else
{
    (void)f;
    (void)prec;
    (void)pok;
    return 0;
}
#endif
