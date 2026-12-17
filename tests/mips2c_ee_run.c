/* The program of tests/mips2c_ee_test.py: it calls the functions tools/mips2c_ee.py translated from the test's synthetic executable and checks what they return.
 *
 * The test builds it, with the translated files, for x86_64 and for i386. On i386 a guest address is a host address, so the translated code needs nothing from the
 * runtime. On x86_64 guest memory is one block at p4_guest_base: this file reserves it, stubs the few functions of src/platform/guest.c the translated code reaches
 * (the slow paths of P4_G2H / P4_H2G, which must never run, and the function table P4_FN_G2H / P4_FN_H2G read), and runs the checks on a thread whose stack is in the
 * block, because a translated function's frame is a local array and its guest address is P4_H2G(frame). */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#include "p4pc/guest.h"
#include "addrs.h"
#include "image.h"   /* IMAGE_BASE and image[]: the bytes of the synthetic executable */

uint32_t g_gp;   /* the $gp the functions run with (the translator's EE_GP, set on the compile line) */

#ifdef P4_GUEST64
uint8_t *p4_guest_base;

void *p4_g2h_slow(uint32_t a) P4_GUEST_SLOW_CC;
void *p4_g2h_slow(uint32_t a)
{
    fprintf(stderr, "mips2c_ee_run: guest address %08x is outside the block\n", a);
    abort();
}

uint32_t p4_h2g_slow(const void *p) P4_GUEST_SLOW_CC;
uint32_t p4_h2g_slow(const void *p)
{
    fprintf(stderr, "mips2c_ee_run: host pointer %p is not guest memory\n", p);
    abort();
}

#define FN_HANDLE 0x08000000u
static const void *fn_table[8];
static unsigned fn_count;

void *p4_fn_g2h(uint32_t a)
{
    if (a - FN_HANDLE >= fn_count) {
        fprintf(stderr, "mips2c_ee_run: %08x is not a registered function\n", a);
        abort();
    }
    return (void *)fn_table[a - FN_HANDLE];
}

uint32_t p4_fn_h2g(const void *f)
{
    unsigned i;

    for (i = 0; i < fn_count; i++)
        if (fn_table[i] == f)
            return FN_HANDLE + i;
    fn_table[fn_count] = f;
    return FN_HANDLE + fn_count++;
}
#endif

static int fails;

#define CHECK(c)                                                                          \
    do {                                                                                  \
        if (!(c)) {                                                                       \
            fprintf(stderr, "mips2c_ee_run: FAIL line %d: %s\n", __LINE__, #c);           \
            fails++;                                                                      \
        }                                                                                 \
    } while (0)

extern int32_t T_add3(int32_t, int32_t, int32_t);
extern int32_t T_max2(int32_t, int32_t);
extern int32_t T_likely(int32_t);
extern int32_t T_store_load(void *, int32_t);
extern int32_t T_ld_b(void *);
extern int32_t T_ld_bu(void *);
extern int32_t T_ld_h(void *);
extern int32_t T_ld_hu(void *);
extern int32_t T_sum9(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t);
extern int32_t T_switch3(int32_t);
extern float T_fadd(float, float);
extern float T_fmax2(float, float);
extern int32_t T_ftoi(float);
extern float T_itof(int32_t);
extern int32_t T_mul(int32_t, int32_t);
extern int32_t T_rem(int32_t, int32_t);
extern int32_t T_call_add3(int32_t);
extern int32_t T_call_ptr(int32_t, int32_t);
extern int32_t T_thunk(int32_t, int32_t, int32_t);
extern int32_t T_forward(int32_t);
extern int32_t T_gp_load(void);

static int32_t twice(int32_t x)
{
    return x * 2;
}

static void *scratch;   /* 4 KB of guest memory */

/* The retail image is in guest memory when the game runs: the translated code reads its jump table from there. */
static int load_image(void)
{
#ifdef P4_GUEST64
    memcpy(p4_guest_base + IMAGE_BASE, image, sizeof image);
#else
    void *p = mmap((void *)IMAGE_BASE, 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (p != (void *)IMAGE_BASE)
        return -1;
    memcpy(p, image, sizeof image);
#endif
    return 0;
}

static void *checks(void *unused)
{
    uint8_t *m = scratch;
    int32_t k;

    (void)unused;
    CHECK(T_add3(1, 2, 3) == 6);
    CHECK(T_add3(-5, 2, 1) == -2);
    CHECK(T_max2(3, 9) == 9);
    CHECK(T_max2(9, 3) == 9);
    CHECK(T_max2(-4, -9) == -4);
    CHECK(T_likely(0) == 7);   /* the branch-likely is taken: its delay slot runs */
    CHECK(T_likely(5) == 6);   /* not taken: the delay slot is skipped */

    CHECK(T_store_load(m, 0x12345678) == 0x12345678);
    CHECK(*(int32_t *)(m + 4) == 0x12345678);
    m[16] = 0xF0;
    CHECK(T_ld_b(m + 16) == -16);
    CHECK(T_ld_bu(m + 16) == 240);
    m[24] = 0x80;
    m[25] = 0xFF;
    CHECK(T_ld_h(m + 24) == -128);
    CHECK(T_ld_hu(m + 24) == 65408);

    CHECK(T_sum9(1, 2, 3, 4, 5, 6, 7, 8, 9) == 45);   /* the ninth argument comes through the stack */
    for (k = 0; k < 3; k++)
        CHECK(T_switch3(k) == 10 * (k + 1));
    CHECK(T_switch3(3) == -1);
    CHECK(T_switch3(99) == -1);

    CHECK(T_fadd(1.5f, 2.25f) == 3.75f);
    CHECK(T_fmax2(1.0f, 2.0f) == 2.0f);
    CHECK(T_fmax2(2.0f, 1.0f) == 2.0f);
    CHECK(T_ftoi(3.9f) == 3);
    CHECK(T_ftoi(-3.9f) == -3);
    CHECK(T_ftoi(1e20f) == 0x7fffffff);   /* the EE saturates where x86 gives 0x80000000 */
    CHECK(T_itof(7) == 7.0f);
    CHECK(T_itof(-3) == -3.0f);
    CHECK(T_mul(-7, 6) == -42);
    CHECK(T_rem(17, 5) == 2);
    CHECK(T_rem(-17, 5) == -2);

    CHECK(T_call_add3(4) == 15);
    CHECK(T_call_ptr((int32_t)P4_FN_H2G(twice), 21) == 42);
    CHECK(T_thunk(1, 2, 3) == 6);   /* a tail-call thunk hands every argument on */
    CHECK(T_forward(10) == 115);    /* its first argument is only passed through */

    *(int32_t *)(m + 0x810) = 0x5a5a1234;
    CHECK(T_gp_load() == 0x5a5a1234);
    return NULL;
}

int main(void)
{
#ifdef P4_GUEST64
    pthread_attr_t attr;
    pthread_t thread;

    p4_guest_base = mmap(NULL, P4_GUEST_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p4_guest_base == MAP_FAILED) {
        perror("mmap");
        return 2;
    }
    load_image();
    scratch = p4_guest_base + 0x00300000;
    g_gp = P4_H2G(scratch) + 0x800;   /* gp + 0x10 is scratch + 0x810 */
    pthread_attr_init(&attr);
    pthread_attr_setstack(&attr, p4_guest_base + P4_GUEST_STACKS, 0x400000);
    if (pthread_create(&thread, &attr, checks, NULL) != 0)
        return 2;
    pthread_join(thread, NULL);
#else
    static uint8_t block[0x1000] __attribute__((aligned(16)));

    if (load_image() != 0) {
        fprintf(stderr, "mips2c_ee_run: cannot map the image at %08x\n", IMAGE_BASE);
        return 2;
    }
    scratch = block;
    g_gp = P4_H2G(scratch) + 0x800;
    checks(NULL);
#endif
    if (fails)
        return 1;
    printf("mips2c_ee_run: ok\n");
    return 0;
}
