/* The native route of the clean RenderWare layer's VU0 transform (src/rwclean/rwc_vu0.c rwcVuTransform: vector multiplies and adds of the host in the EE float mode)
 * against the exact emulation it replaces (rwcVuTransformSlow: one double-precision VU0 operation at a time, rwc.h), bit for bit, in the EE float mode (round toward zero,
 * flush to zero, denormals are zero: the game thread's). The operands are drawn to hit every corner of the argument: zeros of both signs, denormals, infinities and
 * NaNs (which the native route must refuse: the VU0 reads them as the largest float), the largest and smallest normal floats, exponents spread over the whole range and
 * clustered (so that sums cancel and products underflow), operands built to cancel exactly, and trailing-zero mantissas. A case counts as native when the route was taken;
 * the test insists a large share was, then that the rejected ones (an exponent of all ones) really are refused and that outside the EE mode nothing takes the route. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "p4pc/hostmath.h"
#include "p4pc/vu0.h"
#include "rwclean/rwc_vu0.c"

P4Vu0State p4pc_vu0;

#if defined(__SSE2__) || defined(__aarch64__)
#if defined(__SSE2__)
static void mode_nearest(void) { _mm_setcsr(_mm_getcsr() & ~P4PC_MXCSR_EE); }
static void mode_ee(void) { _mm_setcsr(_mm_getcsr() | P4PC_MXCSR_EE); }
#else
static void mode_nearest(void) { p4pc_fpcr_set(p4pc_fpcr_get() & ~P4PC_FPCR_EE); }
static void mode_ee(void) { p4pc_fpcr_set(p4pc_fpcr_get() | P4PC_FPCR_EE); }
#endif

static uint64_t sRng = 0x2545F4914F6CDD1Dull;

static uint32_t rnd(void)
{
    sRng ^= sRng << 13;
    sRng ^= sRng >> 7;
    sRng ^= sRng << 17;
    return (uint32_t)(sRng >> 16);
}

static float bitsf(uint32_t u)
{
    float f;

    memcpy(&f, &u, sizeof f);
    return f;
}

static uint32_t fbits(float f)
{
    uint32_t u;

    memcpy(&u, &f, sizeof u);
    return u;
}

static int sCluster = 127; /* the exponent field the clustered operands gather around */
static int sAllowSpecial = 1;

static float operand(void)
{
    const uint32_t sign = (rnd() & 1u) << 31;
    const uint32_t kind = rnd() % 16u;
    uint32_t e, m = rnd() & 0x007FFFFFu;

    switch (kind) {
    case 0: return bitsf(sign);                                    /* a zero */
    case 1: return bitsf(sign | m);                                 /* a denormal (or zero) */
    case 2:
        if (sAllowSpecial) return bitsf(sign | 0x7F800000u | (rnd() % 4u == 0 ? m : 0u)); /* infinity, NaN */
        return bitsf(sign | 0x3F800000u);
    case 3: return bitsf(sign | 0x7F7FFFFFu);                       /* the largest */
    case 4: return bitsf(sign | 0x00800000u | (rnd() % 2u ? m : 0u)); /* the smallest normal */
    case 5: return bitsf(sign | 0x3F800000u);
    case 6: return (float)((int)(rnd() % 2001u) - 1000) / 64.0f;
    case 7: case 8: case 9:
        e = (uint32_t)(sCluster + (int)(rnd() % 9u) - 4);
        if (e > 254u) e = 254u;
        return bitsf(sign | (e << 23) | m);
    case 10: return bitsf(sign | ((rnd() % 255u) << 23) | (m & 0x00FF0000u)); /* few mantissa bits */
    default:
        e = rnd() % 255u;
        return bitsf(sign | (e << 23) | m);
    }
}

static int same3(const RwV3d *a, const RwV3d *b)
{
    return fbits(a->x) == fbits(b->x) && fbits(a->y) == fbits(b->y) && fbits(a->z) == fbits(b->z);
}

static unsigned long long sNative, sRefused, sCases;

static int check(const RwMatrix *m, RwReal x, RwReal y, RwReal z, int point)
{
    RwV3d outS = {1, 2, 3}, accS = {4, 5, 6}, outN = {7, 8, 9}, accN = {10, 11, 12};
    const int native = rwcVuNativeMatrix(m);
    const int scalarsOk = ((rwcVuMaxExp(x) | rwcVuMaxExp(y) | rwcVuMaxExp(z)) & 0x80000000u) == 0;

    rwcVuTransformSlow(&outS, &accS, x, y, z, m, point);
    rwcVuTransform(&outN, &accN, x, y, z, m, point, native);
    sCases++;
    if (native && scalarsOk) {
        sNative++;
    } else {
        sRefused++;
    }
    if (!same3(&outS, &outN) || !same3(&accS, &accN)) {
        printf("rwc_vu0_fast_test: point %d native %d: x %08x y %08x z %08x\n  right %08x %08x %08x up %08x %08x %08x at %08x %08x %08x pos %08x %08x %08x\n"
               "  slow out %08x %08x %08x acc %08x %08x %08x\n  fast out %08x %08x %08x acc %08x %08x %08x\n",
               point, native, fbits(x), fbits(y), fbits(z), fbits(m->right.x), fbits(m->right.y), fbits(m->right.z), fbits(m->up.x), fbits(m->up.y), fbits(m->up.z),
               fbits(m->at.x), fbits(m->at.y), fbits(m->at.z), fbits(m->pos.x), fbits(m->pos.y), fbits(m->pos.z), fbits(outS.x), fbits(outS.y), fbits(outS.z),
               fbits(accS.x), fbits(accS.y), fbits(accS.z), fbits(outN.x), fbits(outN.y), fbits(outN.z), fbits(accN.x), fbits(accN.y), fbits(accN.z));
        return 1;
    }
    return 0;
}

static void random_matrix(RwMatrix *m)
{
    float *f = (float *)m;
    int i;

    for (i = 0; i < 16; i++) {
        f[i] = (i % 4 == 3) ? bitsf(rnd()) : operand();
    }
}

/* The point and vector transforms are handed matrices at any 4-byte aligned address (a battle camera function passed a local it had laid out at 8 mod 16, and the
 * build's aligned vector memory operand faulted): they give the same bits for a matrix at offsets 4, 8 and 12 of a 16-byte boundary as for an aligned one. (The matrix
 * product copies its operands as whole aligned structures and is only ever given 16-byte aligned ones.) */
static int misaligned_check(void)
{
    static unsigned char bufA[160] __attribute__((aligned(16)));
    static RwMatrix ma __attribute__((aligned(16)));
    RwV3d in[4] = {{1.0f, 2.0f, 3.0f}, {-4.0f, 5.5f, 0.25f}, {7.0f, -8.0f, 9.0f}, {0.5f, 0.5f, 0.5f}}, o1[4], o2[4];
    /* through volatile pointers: out-of-line calls, as the game makes them, whatever this unit's optimiser would inline */
    RwV3d *(*volatile point)(RwV3d *, const RwV3d *, const RwMatrix *) = rwcVu0TransformPoint;
    RwV3d *(*volatile vector)(RwV3d *, const RwV3d *, const RwMatrix *) = rwcVu0TransformVector;
    RwV3d *(*volatile points)(RwV3d *, const RwV3d *, RwInt32, const RwMatrix *) = rwcVu0TransformPoints;
    unsigned off;
    int i;

    for (i = 0; i < 16; i++) {
        ((float *)&ma)[i] = (float)(i + 1) * 0.5f - 3.0f;
    }
    point(&o1[0], &in[0], &ma);
    vector(&o1[1], &in[1], &ma);
    points(o1 + 2, in + 2, 1, &ma);
    for (off = 4; off <= 12; off += 4) {
        const RwMatrix *pa = (const RwMatrix *)(const void *)(bufA + off);

        memcpy(bufA + off, &ma, sizeof ma);
        point(&o2[0], &in[0], pa);
        vector(&o2[1], &in[1], pa);
        points(o2 + 2, in + 2, 1, pa);
        if (memcmp(&o1[0], &o2[0], sizeof o1[0]) != 0 || memcmp(&o1[1], &o2[1], sizeof o1[1]) != 0 || memcmp(&o1[2], &o2[2], sizeof o1[2]) != 0) {
            printf("rwc_vu0_fast_test: a transform differs for a matrix at offset %u of a 16-byte boundary\n", off);
            return 1;
        }
    }
    return 0;
}

int main(void)
{
    static RwMatrix m __attribute__((aligned(16)));
    unsigned long long n;
    int bad = 0;

    if (!p4pc_fpu_ee_mode()) {
        puts("rwc_vu0_fast_test: no EE float mode on this target (skipped)");
        return 0;
    }
    mode_ee();
    for (n = 0; n < 6000000ull && !bad; n++) {
        RwReal x, y, z;

        sCluster = 20 + (int)(rnd() % 215u);
        sAllowSpecial = (n % 8u) == 0; /* most cases have no all-ones exponent, so that the route is taken */
        random_matrix(&m);
        x = operand();
        y = operand();
        z = operand();
        switch (n % 6u) {
        case 1: /* a cancelling pair: up.x * y = -(right.x * x) as nearly as the operands allow, in every lane */
            if (fbits(y) != 0u && fbits(y) != 0x80000000u) {
                m.up.x = -(m.right.x * x) / y;
                m.up.y = -(m.right.y * x) / y;
                m.up.z = -(m.right.z * x) / y;
            }
            break;
        case 2: /* the at term cancels the first two */
            if (fbits(z) != 0u && fbits(z) != 0x80000000u) {
                m.at.x = -(m.right.x * x + m.up.x * y) / z;
                m.at.y = -(m.right.y * x + m.up.y * y) / z;
                m.at.z = -(m.right.z * x + m.up.z * y) / z;
            }
            break;
        case 3: /* the position cancels everything */
            m.pos.x = -(m.right.x * x + m.up.x * y + m.at.x * z);
            m.pos.y = -(m.right.y * x + m.up.y * y + m.at.y * z);
            m.pos.z = -(m.right.z * x + m.up.z * y + m.at.z * z);
            break;
        case 4: /* small operands: products and sums below the smallest normal */
            x = bitsf((fbits(x) & 0x80000000u) | ((rnd() % 70u) << 23) | (rnd() & 0x7FFFFFu));
            y = bitsf((fbits(y) & 0x80000000u) | ((rnd() % 70u) << 23) | (rnd() & 0x7FFFFFu));
            break;
        default:
            break;
        }
        bad |= check(&m, x, y, z, 0);
        bad |= check(&m, x, y, z, 1);
    }
    if (!bad && sNative < sCases / 4) {
        printf("rwc_vu0_fast_test: only %llu of %llu cases took the native route\n", sNative, sCases);
        bad = 1;
    }
    if (!bad) { /* a matrix with an all-ones exponent anywhere is refused, whatever the lane */
        float *f = (float *)&m;
        int i;

        for (i = 0; i < 16 && !bad; i++) {
            const int used = (i % 4) != 3;
            RwMatrix t;

            memset(&t, 0, sizeof t);
            ((float *)&t)[i] = bitsf(0x7F800000u);
            if (used && rwcVuNativeMatrix(&t)) {
                printf("rwc_vu0_fast_test: infinity in word %d was accepted\n", i);
                bad = 1;
            }
            if (!used && !rwcVuNativeMatrix(&t)) {
                printf("rwc_vu0_fast_test: the flags/padding word %d was refused\n", i);
                bad = 1;
            }
        }
        (void)f;
        mode_nearest();
        memset(&m, 0, sizeof m);
        if (rwcVuNativeMatrix(&m)) {
            puts("rwc_vu0_fast_test: the native route is taken outside the EE float mode");
            bad = 1;
        }
        mode_ee();
    }
    if (!bad) {
        bad = misaligned_check();
    }
    if (!bad) {
        printf("rwc_vu0_fast_test: ok (%llu cases, %llu native, %llu refused or slow)\n", sCases, sNative, sRefused);
    }
    return bad;
}
#else
int main(void)
{
    puts("rwc_vu0_fast_test: no EE float mode on this target (skipped)");
    return 0;
}
#endif
