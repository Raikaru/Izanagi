/* The world-space bounds of a posed skinned mesh that GPU skinning hands the destination-alpha rectangle (p4gl_skin.h p4gl_skin_bind_boxes / p4gl_skin_posed_bounds): every
 * vertex the CPU skinner (the round-to-nearest mode) and a fused-multiply-add blend (what a GPU's vertex shader may compute) place must lie inside them, on random bone matrices,
 * meshes, weights (zeros, denormals, unnormalised sums, bone indices past the usable count, vertices with no usable influence). A negative, infinite or NaN weight must refuse the
 * bounds, and the rectangle must stay tight: the box volume may not exceed a loose multiple of the vertices' own on a rigid pose. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "p4gl_skin.h"

static uint64_t sRng = 0x243F6A8885A308D3ull;

static uint32_t rnd(void)
{
    sRng ^= sRng << 13;
    sRng ^= sRng >> 7;
    sRng ^= sRng << 17;
    return (uint32_t)(sRng >> 16);
}

static float rf(float lo, float hi)
{
    return lo + (hi - lo) * ((float)(rnd() % 100001u) / 100000.0f);
}

enum { MAXV = 400, MAXB = 40 };

static float sSkinToBone[MAXB * 16], sNodes[MAXB * 16], sWeights[MAXV * 4], sVerts[MAXV * 3];
static float sCanon[MAXV * 4];
static uint32_t sIndices[MAXV];
static float sBones[MAXB][16] __attribute__((aligned(16)));
static uint8_t sOut[MAXV * 44];
static P4SkinBoxes sBoxes;

/* the vertex shader's blend with every product-sum fused, in the order of the scalar kernel */
static void blend_fused(const float p[3], const float w[4], uint32_t packed, int32_t usable, float out[3])
{
    float acc[3] = {0.0f, 0.0f, 0.0f};
    float wsum = 0.0f;
    int k, c;

    for (k = 0; k < 4; k++) {
        const uint32_t bi = (packed >> (8 * k)) & 0xFFu;
        const float *m;

        if (w[k] == 0.0f || (int32_t)bi >= usable) {
            continue;
        }
        m = sBones[bi];
        for (c = 0; c < 3; c++) {
            const float s = fmaf(p[2], m[8 + c], fmaf(p[1], m[4 + c], p[0] * m[c])) + m[12 + c];

            acc[c] = fmaf(w[k], s, acc[c]);
        }
        wsum += w[k];
    }
    if (wsum > 0.0f) {
        for (c = 0; c < 3; c++) {
            out[c] = acc[c] / wsum;
        }
    } else {
        memcpy(out, p, 12);
    }
}

static int run_case(int rigid)
{
    const int32_t numVertices = 1 + (int32_t)(rnd() % MAXV);
    const int32_t numBones = 1 + (int32_t)(rnd() % MAXB);
    const int32_t usable = 1 + (int32_t)(rnd() % (uint32_t)numBones);
    float lo[3], hi[3];
    int32_t i;
    int k;

    for (i = 0; i < numBones; i++) {
        float *a = sSkinToBone + 16 * i, *b = sNodes + 16 * i;

        for (k = 0; k < 16; k++) {
            a[k] = (k % 4 == 3) ? 0.0f : rf(-1.5f, 1.5f);
            b[k] = (k % 4 == 3) ? 0.0f : rf(-3.0f, 3.0f);
        }
        if (rigid) { /* an identity skin-to-bone and a translation: a rigid pose, to see how tight the box is */
            memset(a, 0, 16 * sizeof *a);
            a[0] = a[5] = a[10] = 1.0f;
            memset(b, 0, 16 * sizeof *b);
            b[0] = b[5] = b[10] = 1.0f;
            b[12] = rf(-5.0f, 5.0f);
            b[13] = rf(-5.0f, 5.0f);
            b[14] = rf(-5.0f, 5.0f);
        }
        a[15] = b[15] = 0.0f;
    }
    for (i = 0; i < numVertices; i++) {
        for (k = 0; k < 3; k++) {
            sVerts[i * 3 + k] = rf(-40.0f, 60.0f);
        }
        for (k = 0; k < 4; k++) {
            const uint32_t kind = rnd() % 10u;

            sWeights[i * 4 + k] = kind < 3 ? 0.0f : kind == 3 ? 1e-40f : rf(0.0f, 1.0f) * (kind == 4 ? 3.0f : 1.0f);
        }
        sIndices[i] = (rnd() % (uint32_t)(numBones + 2)) | ((rnd() % (uint32_t)(numBones + 2)) << 8) | ((rnd() % (uint32_t)(numBones + 2)) << 16) |
                      ((rnd() % (uint32_t)(numBones + 2)) << 24);
    }
    p4gl_skin_bones_scalar(sSkinToBone, sNodes, usable, sBones);
    p4gl_skin_bind_boxes(&sBoxes, (const uint8_t *)sVerts, sWeights, sIndices, usable, numVertices);
    if (!sBoxes.convex) {
        printf("skin_bounds_test: a non-negative mesh was not convex\n");
        return 1;
    }
    if (!p4gl_skin_posed_bounds(&sBoxes, (const float (*)[16])sBones, usable, lo, hi)) {
        /* nothing influences any vertex and every vertex is unweighted: the rest box exists then */
        printf("skin_bounds_test: no bounds for %d vertices, %d bones\n", (int)numVertices, (int)usable);
        return 1;
    }
    memset(sOut, 0, sizeof sOut);
    for (i = 0; i < numVertices * 4; i++) {
        sCanon[i] = p4gl_skin_weight_canon(sWeights[i]); /* the EE float mode reads a denormal weight as zero; this host mode does not */
    }
    p4gl_skin_verts_scalar(sOut, 44, (const uint8_t *)sVerts, NULL, sCanon, sIndices, (const float (*)[16])sBones, usable, numVertices, 0);
    for (i = 0; i < numVertices; i++) {
        float cpu[3], fused[3], w[4];
        const float *p = sVerts + i * 3;

        memcpy(cpu, sOut + i * 44, 12);
        for (k = 0; k < 4; k++) {
            w[k] = p4gl_skin_weight_canon(sWeights[i * 4 + k]);
        }
        blend_fused(p, w, sIndices[i], usable, fused);
        for (k = 0; k < 3; k++) {
            if (!(cpu[k] >= lo[k] && cpu[k] <= hi[k]) || !(fused[k] >= lo[k] && fused[k] <= hi[k])) {
                printf("skin_bounds_test: vertex %d axis %d outside [%g, %g]: cpu %.9g fused %.9g (vertices %d, usable %d)\n", (int)i, k, (double)lo[k], (double)hi[k],
                       (double)cpu[k], (double)fused[k], (int)numVertices, (int)usable);
                return 1;
            }
        }
    }
    return 0;
}

int main(void)
{
    int bad = 0;
    unsigned n;
    float lo[3], hi[3], vol, tight;
    int32_t i;
    int k;

    for (n = 0; n < 20000u && !bad; n++) {
        bad |= run_case(0);
    }
    for (n = 0; n < 5000u && !bad; n++) {
        bad |= run_case(1);
    }
    if (bad) {
        return 1;
    }
    /* a negative, an infinite and a NaN weight refuse the bounds; a denormal one is a zero */
    for (n = 0; n < 3u; n++) {
        const float bad_w[3] = {-0.25f, INFINITY, NAN};

        memset(sBones, 0, sizeof sBones);
        sBones[0][0] = sBones[0][5] = sBones[0][10] = 1.0f;
        sVerts[0] = sVerts[1] = sVerts[2] = 1.0f;
        sWeights[0] = bad_w[n];
        sWeights[1] = sWeights[2] = sWeights[3] = 0.0f;
        sIndices[0] = 0;
        p4gl_skin_bind_boxes(&sBoxes, (const uint8_t *)sVerts, sWeights, sIndices, 1, 1);
        if (sBoxes.convex || p4gl_skin_posed_bounds(&sBoxes, (const float (*)[16])sBones, 1, lo, hi)) {
            printf("skin_bounds_test: weight %g did not refuse the bounds\n", (double)bad_w[n]);
            return 1;
        }
    }
    sWeights[0] = 1e-40f;
    p4gl_skin_bind_boxes(&sBoxes, (const uint8_t *)sVerts, sWeights, sIndices, 1, 1);
    if (!sBoxes.convex || sBoxes.used[0] || !sBoxes.restUsed || p4gl_skin_weight_canon(1e-40f) != 0.0f) {
        printf("skin_bounds_test: a denormal weight is not a zero\n");
        return 1;
    }
    /* tightness on a rigid pose: one bone moves the whole mesh, the bounds are the mesh's own box (plus the slack) */
    memset(sBones, 0, sizeof sBones);
    sBones[0][0] = sBones[0][5] = sBones[0][10] = 1.0f;
    sBones[0][12] = 7.0f;
    for (i = 0; i < 50; i++) {
        for (k = 0; k < 3; k++) {
            sVerts[i * 3 + k] = rf(-10.0f, 10.0f);
        }
        sWeights[i * 4] = 1.0f;
        sWeights[i * 4 + 1] = sWeights[i * 4 + 2] = sWeights[i * 4 + 3] = 0.0f;
        sIndices[i] = 0;
    }
    p4gl_skin_bind_boxes(&sBoxes, (const uint8_t *)sVerts, sWeights, sIndices, 1, 50);
    if (!p4gl_skin_posed_bounds(&sBoxes, (const float (*)[16])sBones, 1, lo, hi)) {
        printf("skin_bounds_test: rigid pose has no bounds\n");
        return 1;
    }
    vol = (hi[0] - lo[0]) * (hi[1] - lo[1]) * (hi[2] - lo[2]);
    tight = 20.0f * 20.0f * 20.0f;
    if (vol > tight * 1.01f) {
        printf("skin_bounds_test: rigid pose bounds too loose: volume %g of at most %g\n", (double)vol, (double)tight);
        return 1;
    }
    puts("skin_bounds_test: ok");
    return 0;
}
