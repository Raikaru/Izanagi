/* CPU skinning kernels of the atomic renderer (p4gl_atomic.c skin_upload), scalar and SIMD, as pure functions so a test can run both on the same data.
 *
 * The SIMD kernels do the same IEEE operations in the same order as the scalar ones, one result per lane: every product and sum is an individual rounded
 * multiply or add (the build is -ffp-contract=off, no FMA), so under any rounding mode the thread is in (the EE float mode: round toward zero, flush to zero,
 * denormals are zero, or the host's) a lane holds exactly the bits the scalar expression gives. A vertex's x, y, z are the lanes of one vector:
 *     acc.xyz += w * (((p.x * m.row0 + p.y * m.row1) + p.z * m.row2) + m.row3)     (scalar: w * (p0*m[0+c] + p1*m[4+c] + p2*m[8+c] + m[12+c]))
 * The fourth lane is a zero from the bone matrices' padding and is never stored. tests/skin_simd_test.c compares the two paths bit for bit.
 *
 * A bone matrix here is 16 floats (an RwMatrix: right, up, at, pos rows of four), the fourth column zero. */
#ifndef P4GL_SKIN_H
#define P4GL_SKIN_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if defined(__SSE2__) || defined(__aarch64__)
#define P4GL_SKIN_SIMD 1
typedef float P4SkinV4 __attribute__((vector_size(16), aligned(4), may_alias)); /* unaligned loads and stores allowed */
#else
#define P4GL_SKIN_SIMD 0
#endif

/* out = a * b for RwMatrix (row vectors: right, up, at, pos rows of 16 bytes). */
static inline void p4gl_skin_mat_mul_scalar(const float *a, const float *b, float *out)
{
    int r;
    int c;

    for (r = 0; r < 4; r++) {
        for (c = 0; c < 3; c++) {
            out[r * 4 + c] = a[r * 4 + 0] * b[0 * 4 + c] + a[r * 4 + 1] * b[1 * 4 + c] + a[r * 4 + 2] * b[2 * 4 + c] +
                             (r == 3 ? b[3 * 4 + c] : 0.0f);
        }
        out[r * 4 + 3] = 0.0f;
    }
}

/* bones[i] = skinToBone[i] * nodes[i] for i < usable. */
static inline void p4gl_skin_bones_scalar(const float *skinToBone, const float *nodes, int32_t usable, float (*bones)[16])
{
    int32_t i;

    for (i = 0; i < usable; i++) {
        p4gl_skin_mat_mul_scalar(skinToBone + 16 * i, nodes + 16 * i, bones[i]);
    }
}

/* One skinned vertex pair per vertex: out + i * stride holds pos[3] at +0 and nrm[3] at +12 (P4AtomicVertex). verts and normals are 12 bytes per vertex
 * (normals may be NULL: zero), weights four floats and indices four bone bytes per vertex. A weight of 0 or a bone index >= usable is skipped; with no
 * weight at all the vertex keeps its position and normal. haveNormals 0 leaves a blended normal at zero. */
static inline void p4gl_skin_verts_scalar(uint8_t *out, size_t stride, const uint8_t *verts, const uint8_t *normals, const float *weights, const uint32_t *indices,
                                          const float (*bones)[16], int32_t usable, int32_t numVertices, int haveNormals)
{
    int32_t i;
    int32_t k;

    for (i = 0; i < numVertices; i++) {
        float p[3];
        float n[3] = {0.0f, 0.0f, 0.0f};
        float acc[3] = {0.0f, 0.0f, 0.0f};
        float nb[3] = {0.0f, 0.0f, 0.0f};
        float wsum = 0.0f;
        float w[4];

        memcpy(p, verts + (size_t)i * 12u, 12);
        if (normals != NULL) {
            memcpy(n, normals + (size_t)i * 12u, 12);
        }
        memcpy(w, weights + 4 * i, sizeof w);
        for (k = 0; k < 4; k++) {
            const uint32_t bi = (indices[i] >> (8 * k)) & 0xFFu;
            const float *m;

            if (w[k] == 0.0f || (int32_t)bi >= usable) {
                continue;
            }
            m = bones[bi];
            acc[0] += w[k] * (p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12]);
            acc[1] += w[k] * (p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13]);
            acc[2] += w[k] * (p[0] * m[2] + p[1] * m[6] + p[2] * m[10] + m[14]);
            if (haveNormals) {
                nb[0] += w[k] * (n[0] * m[0] + n[1] * m[4] + n[2] * m[8]);
                nb[1] += w[k] * (n[0] * m[1] + n[1] * m[5] + n[2] * m[9]);
                nb[2] += w[k] * (n[0] * m[2] + n[1] * m[6] + n[2] * m[10]);
            }
            wsum += w[k];
        }
        if (wsum > 0.0f) {
            acc[0] /= wsum;
            acc[1] /= wsum;
            acc[2] /= wsum;
            if (haveNormals) {
                nb[0] /= wsum;
                nb[1] /= wsum;
                nb[2] /= wsum;
            }
            memcpy(out + (size_t)i * stride, acc, 12);
            memcpy(out + (size_t)i * stride + 12, nb, 12);
        } else {
            memcpy(out + (size_t)i * stride, p, 12);
            memcpy(out + (size_t)i * stride + 12, n, 12);
        }
    }
}

#if P4GL_SKIN_SIMD

static inline void p4gl_skin_bones_simd(const float *skinToBone, const float *nodes, int32_t usable, float (*bones)[16])
{
    const P4SkinV4 zero = {0.0f, 0.0f, 0.0f, 0.0f};
    int32_t i;

    for (i = 0; i < usable; i++) {
        const float *a = skinToBone + 16 * i;
        const P4SkinV4 *bp = (const P4SkinV4 *)(nodes + 16 * i);
        P4SkinV4 b0 = bp[0], b1 = bp[1], b2 = bp[2], b3 = bp[3];
        int r;

        b0[3] = 0.0f; /* the matrix's fourth column (flags words in a frame's matrix) takes no part */
        b1[3] = 0.0f;
        b2[3] = 0.0f;
        b3[3] = 0.0f;
        for (r = 0; r < 4; r++) {
            P4SkinV4 t = (P4SkinV4){a[r * 4 + 0], a[r * 4 + 0], a[r * 4 + 0], a[r * 4 + 0]} * b0;

            t = t + (P4SkinV4){a[r * 4 + 1], a[r * 4 + 1], a[r * 4 + 1], a[r * 4 + 1]} * b1;
            t = t + (P4SkinV4){a[r * 4 + 2], a[r * 4 + 2], a[r * 4 + 2], a[r * 4 + 2]} * b2;
            t = t + (r == 3 ? b3 : zero);
            t[3] = 0.0f;
            *(P4SkinV4 *)(bones[i] + r * 4) = t;
        }
    }
}

static inline void p4gl_skin_verts_simd(uint8_t *out, size_t stride, const uint8_t *verts, const uint8_t *normals, const float *weights, const uint32_t *indices,
                                        const float (*bones)[16], int32_t usable, int32_t numVertices, int haveNormals)
{
    int32_t i;
    int32_t k;

    for (i = 0; i < numVertices; i++) {
        float p[3];
        float n[3] = {0.0f, 0.0f, 0.0f};
        P4SkinV4 acc = {0.0f, 0.0f, 0.0f, 0.0f};
        P4SkinV4 nb = {0.0f, 0.0f, 0.0f, 0.0f};
        float wsum = 0.0f;
        float w[4];
        const uint32_t packed = indices[i];

        memcpy(p, verts + (size_t)i * 12u, 12);
        if (normals != NULL) {
            memcpy(n, normals + (size_t)i * 12u, 12);
        }
        memcpy(w, weights + 4 * i, sizeof w);
        for (k = 0; k < 4; k++) {
            const uint32_t bi = (packed >> (8 * k)) & 0xFFu;
            const P4SkinV4 *m;
            P4SkinV4 t;
            const float wk = w[k];

            if (wk == 0.0f || (int32_t)bi >= usable) {
                continue;
            }
            m = (const P4SkinV4 *)bones[bi];
            t = (P4SkinV4){p[0], p[0], p[0], p[0]} * m[0];
            t = t + (P4SkinV4){p[1], p[1], p[1], p[1]} * m[1];
            t = t + (P4SkinV4){p[2], p[2], p[2], p[2]} * m[2];
            t = t + m[3];
            acc = acc + (P4SkinV4){wk, wk, wk, wk} * t;
            if (haveNormals) {
                t = (P4SkinV4){n[0], n[0], n[0], n[0]} * m[0];
                t = t + (P4SkinV4){n[1], n[1], n[1], n[1]} * m[1];
                t = t + (P4SkinV4){n[2], n[2], n[2], n[2]} * m[2];
                nb = nb + (P4SkinV4){wk, wk, wk, wk} * t;
            }
            wsum += wk;
        }
        if (wsum > 0.0f) {
            const P4SkinV4 d = {wsum, wsum, wsum, wsum};

            acc = acc / d;
            memcpy(out + (size_t)i * stride, &acc, 12);
            if (haveNormals) {
                nb = nb / d;
            }
            memcpy(out + (size_t)i * stride + 12, &nb, 12);
        } else {
            memcpy(out + (size_t)i * stride, p, 12);
            memcpy(out + (size_t)i * stride + 12, n, 12);
        }
    }
}

#endif /* P4GL_SKIN_SIMD */

#endif /* P4GL_SKIN_H */
