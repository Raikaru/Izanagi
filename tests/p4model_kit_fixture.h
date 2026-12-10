/* Synthetic RMD fixtures for the animation kit tests (p4model_kit_test.c, mod_anim_boot_test.c): a skeleton of HAnim nodes with
 * identity bind rotations, one animation chunk in slot 0 and an attach entry 500. No retail bytes. */
#ifndef P4PC_TESTS_P4MODEL_KIT_FIXTURE_H
#define P4PC_TESTS_P4MODEL_KIT_FIXTURE_H
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct Buf {
    uint8_t *p;
    size_t n, cap;
} Buf;

static void put(Buf *b, const void *d, size_t n)
{
    if (b->n + n > b->cap) {
        b->cap = (b->n + n) * 2;
        b->p = realloc(b->p, b->cap);
    }
    memcpy(b->p + b->n, d, n);
    b->n += n;
}

static void p32(Buf *b, uint32_t v) { put(b, &v, 4); }
static void pf(Buf *b, float v) { put(b, &v, 4); }
static void p16(Buf *b, uint16_t v) { put(b, &v, 2); }

static size_t begin(Buf *b, uint32_t kind)
{
    p32(b, kind);
    size_t at = b->n;
    p32(b, 0);
    p32(b, 0x1C020037u);
    return at;
}

static void finish(Buf *b, size_t at)
{
    uint32_t size = (uint32_t)(b->n - at - 8);
    memcpy(b->p + at, &size, 4);
}

typedef struct Frame {
    int32_t id, parent;
    float pos[3];
} Frame;

/* An RMD with `frames` (identity bind rotations; frame 0 is the root and lists every node), one animation chunk in slot 0
 * (the caller's body: `keys` scheme-1 keyframes for `nodes` nodes) and an attach table entry 500 -> `attach_node`. */
static void rmd(Buf *out, const Frame *frames, uint32_t nframes, const float *anim_keys, uint32_t nkeys, float duration,
                int32_t attach_node, const float attach_pos[3], const float *prev)
{
    memset(out, 0, sizeof *out);
    size_t clump = begin(out, 0x10);
    size_t st = begin(out, 0x01);
    p32(out, 0);
    finish(out, st);
    size_t fl = begin(out, 0x0E);
    st = begin(out, 0x01);
    p32(out, nframes);
    for (uint32_t i = 0; i < nframes; ++i) {
        const float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        for (int k = 0; k < 9; ++k) pf(out, rot[k]);
        for (int k = 0; k < 3; ++k) pf(out, frames[i].pos[k]);
        p32(out, (uint32_t)frames[i].parent);
        p32(out, 0);
    }
    finish(out, st);
    for (uint32_t i = 0; i < nframes; ++i) {
        size_t ext = begin(out, 0x03);
        size_t hanim = begin(out, 0x11E);
        p32(out, 0x100);
        p32(out, (uint32_t)frames[i].id);
        p32(out, i == 0 ? nframes : 0);
        if (i == 0) {
            p32(out, 0);
            p32(out, 36);
            for (uint32_t k = 0; k < nframes; ++k) {
                p32(out, (uint32_t)frames[k].id);
                p32(out, k);
                p32(out, 0);
            }
        }
        finish(out, hanim);
        finish(out, ext);
    }
    finish(out, fl);
    finish(out, clump);
    size_t an = begin(out, 0x1B);
    p32(out, 0x100);
    p32(out, 1);
    p32(out, nkeys);
    p32(out, 0);
    pf(out, duration);
    for (uint32_t k = 0; k < nkeys; ++k) {
        for (int c = 0; c < 8; ++c) pf(out, anim_keys[k * 8 + c]);
        p32(out, (uint32_t)(int32_t)prev[k]);
    }
    finish(out, an);
    size_t at = begin(out, 0xF0F00006u);
    p16(out, 1);
    p32(out, 500);
    p32(out, (uint32_t)attach_node);
    const float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, attach_pos[0], attach_pos[1], attach_pos[2], 0};
    for (int k = 0; k < 16; ++k) pf(out, m[k]);
    finish(out, at);
    p32(out, 0);
    p32(out, 0);
    p32(out, 0);
}

static void quat_y(double angle, float q[4])
{
    q[0] = 0;
    q[1] = (float)sin(angle / 2);
    q[2] = 0;
    q[3] = (float)cos(angle / 2);
}


/* The host and donor RMDs of the tests: host pelvis 90 above the ground with a hand 1075 and the free dummy 5023 under it; donor
 * pelvis 100 with a hand and a grip dummy 5019. The donor's pelvis yaws 90 degrees and rises 10, its hand turns 45, its dummy 30. */
static const Frame kit_host_frames[] = {{9000, -1, {0, 0, 0}}, {1000, 0, {0, 90, 0}}, {1075, 1, {10, 0, 0}}, {5023, 2, {0, 0, 0}}};
static const Frame kit_donor_frames[] = {{9000, -1, {0, 0, 0}}, {1000, 0, {0, 100, 0}}, {1075, 1, {12, 0, 0}}, {5019, 2, {0, 5, 0}}};
static const float kit_grip_position[3] = {0, 2, 3};

static void kit_fixture_pair(Buf *host, Buf *donor)
{
    float hk[8 * 8], hp[8] = {0}, dk[8 * 8], dp[8] = {0};
    const double yaw[4] = {0, M_PI / 2, M_PI / 4, M_PI / 6};
    for (int n = 0; n < 4; ++n)
        for (int t = 0; t < 2; ++t) {
            float *k = hk + (t * 4 + n) * 8, *d = dk + (t * 4 + n) * 8;
            memset(k, 0, 8 * sizeof(float));
            k[0] = (float)t;
            k[4] = 1;
            k[5] = kit_host_frames[n].pos[0]; k[6] = kit_host_frames[n].pos[1]; k[7] = kit_host_frames[n].pos[2];
            d[0] = (float)t;
            quat_y(t ? yaw[n] : 0, d + 1);
            d[5] = kit_donor_frames[n].pos[0]; d[6] = kit_donor_frames[n].pos[1] + (n == 1 && t ? 10.0f : 0.0f); d[7] = kit_donor_frames[n].pos[2];
        }
    const float none[3] = {0, 0, 0};
    rmd(host, kit_host_frames, 4, hk, 8, 1.0f, 1075, none, hp);
    rmd(donor, kit_donor_frames, 4, dk, 8, 1.0f, 5019, kit_grip_position, dp);
}

#endif
