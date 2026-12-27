/* The rectangle a destination-alpha-test model draw copies (engine/src/render/p4gl_date_rect.h) against the pixels its triangles can cover. For random cameras, viewports, target
 * sizes and boxes in front of the camera, every point of the box (the corners, the edges' interior, random interior points) is projected the way the vertex stage and the
 * rasteriser do (clip, divide by w, viewport transform; the pixel containing the point is floor of the window position) and its pixel must lie inside the rectangle, clamped to the
 * target: a rectangle that is too small would make the shader read a texel the copy did not write, so this fails first. A box that reaches the camera plane, an invalid box or
 * viewport must give "copy everything" (0). */
#include <math.h>
#include <stdio.h>
#include <stdint.h>

#include "p4gl_date_rect.h"

static uint32_t sSeed = 0x12345678u;
static uint32_t rnd(void)
{
    sSeed = sSeed * 1664525u + 1013904223u;
    return sSeed >> 8;
}
static float frand(float lo, float hi)
{
    return lo + (hi - lo) * ((float)(rnd() & 0xffffu) / 65535.0f);
}

/* A perspective view-projection looking down +z from a random position/yaw, column-major like the shader's uD[0..3]. */
static void camera(float m[16], float *nearW)
{
    const float f = frand(0.8f, 3.0f), aspect = frand(0.75f, 2.4f), n = frand(0.05f, 5.0f), fa = n * frand(50.0f, 4000.0f);
    const float yaw = frand(-0.9f, 0.9f), pitch = frand(-0.4f, 0.4f), tx = frand(-50, 50), ty = frand(-50, 50), tz = frand(-50, 50);
    const float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
    float v[4][4], p[4][4], r[4][4];
    int i, j, k;

    /* view = R_pitch * R_yaw * T(-t), row-major rows (x, y, z, w) */
    float ry[4][4] = {{cy, 0, -sy, 0}, {0, 1, 0, 0}, {sy, 0, cy, 0}, {0, 0, 0, 1}};
    float rp[4][4] = {{1, 0, 0, 0}, {0, cp, -sp, 0}, {0, sp, cp, 0}, {0, 0, 0, 1}};
    float t[4][4] = {{1, 0, 0, -tx}, {0, 1, 0, -ty}, {0, 0, 1, -tz}, {0, 0, 0, 1}};
    float a[4][4];
    for (i = 0; i < 4; i++) for (j = 0; j < 4; j++) { a[i][j] = 0; for (k = 0; k < 4; k++) a[i][j] += rp[i][k] * ry[k][j]; }
    for (i = 0; i < 4; i++) for (j = 0; j < 4; j++) { v[i][j] = 0; for (k = 0; k < 4; k++) v[i][j] += a[i][k] * t[k][j]; }
    for (i = 0; i < 4; i++) for (j = 0; j < 4; j++) p[i][j] = 0;
    p[0][0] = f / aspect; p[1][1] = f; p[2][2] = (fa + n) / (fa - n); p[2][3] = -2 * fa * n / (fa - n); p[3][2] = 1.0f; /* w = z */
    for (i = 0; i < 4; i++) for (j = 0; j < 4; j++) { r[i][j] = 0; for (k = 0; k < 4; k++) r[i][j] += p[i][k] * v[k][j]; }
    for (j = 0; j < 4; j++) for (i = 0; i < 4; i++) m[j * 4 + i] = r[i][j];
    *nearW = n;
}

static void clip(const float m[16], const float x[3], float c[4])
{
    int i;
    for (i = 0; i < 4; i++) c[i] = m[i] * x[0] + m[4 + i] * x[1] + m[8 + i] * x[2] + m[12 + i];
}

int main(void)
{
    int checked = 0, full = 0, empty = 0, tight = 0, fail = 0, iter;

    for (iter = 0; iter < 60000; iter++) {
        float m[16], n, bmin[3], bmax[3], c[4];
        const int tw = 64 + (int)(rnd() % 2000), th = 64 + (int)(rnd() % 1500);
        const int vx = (rnd() % 4 == 0) ? (int)(rnd() % 40) : 0, vy = (rnd() % 4 == 0) ? (int)(rnd() % 40) : 0;
        const int vw = tw - vx - (int)(rnd() % 16), vh = th - vy - (int)(rnd() % 16);
        int rect[4], k, p, ok, allFront = 1, e;

        camera(m, &n);
        for (k = 0; k < 3; k++) {
            const float a = frand(-80.0f, 80.0f), b = frand(0.0f, rnd() % 5 == 0 ? 200.0f : 12.0f);
            bmin[k] = a; bmax[k] = a + b;
        }
        for (e = 0; e < 8; e++) {
            const float corner[3] = {(e & 1) ? bmax[0] : bmin[0], (e & 2) ? bmax[1] : bmin[1], (e & 4) ? bmax[2] : bmin[2]};
            clip(m, corner, c);
            if (!(c[3] > P4GL_DATE_RECT_MIN_W)) allFront = 0;
        }
        ok = p4gl_date_rect(m, bmin, bmax, vx, vy, vw, vh, tw, th, rect);
        if (!allFront) {
            if (ok) { fail++; if (fail < 5) printf("FAIL box behind the plane got a rectangle\n"); }
            full++;
            continue;
        }
        if (!ok) { fail++; if (fail < 5) printf("FAIL front box got no rectangle\n"); continue; }
        if (rect[0] < 0 || rect[1] < 0 || rect[2] > tw || rect[3] > th) { fail++; if (fail < 5) printf("FAIL rect outside the target\n"); }
        if (rect[2] <= rect[0] || rect[3] <= rect[1]) empty++;
        if ((rect[2] - rect[0]) * (rect[3] - rect[1]) < tw * th / 4) tight++;
        checked++;
        for (p = 0; p < 40; p++) {
            float x[3], sx, sy;
            int px, py;

            for (k = 0; k < 3; k++) x[k] = p < 8 ? ((p >> k) & 1 ? bmax[k] : bmin[k]) : bmin[k] + (bmax[k] - bmin[k]) * frand(0.0f, 1.0f);
            clip(m, x, c);
            sx = (float)vx + (c[0] / c[3] * 0.5f + 0.5f) * (float)vw;
            sy = (float)vy + (c[1] / c[3] * 0.5f + 0.5f) * (float)vh;
            if (sx < 0 || sy < 0 || sx >= (float)tw || sy >= (float)th) continue; /* outside the target: no pixel */
            px = (int)floorf(sx); py = (int)floorf(sy);
            if (px < rect[0] || px >= rect[2] || py < rect[1] || py >= rect[3]) {
                fail++;
                if (fail < 5) printf("FAIL pixel (%d,%d) outside rect %d,%d-%d,%d\n", px, py, rect[0], rect[1], rect[2], rect[3]);
            }
        }
    }
    {
        /* invalid input */
        float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0} /* clip = (x, y, z, w = z) */, bmin[3] = {-1, -1, 1}, bmax[3] = {1, 1, 2};
        int rect[4];
        const float nanv = 0.0f / 0.0f;
        float bad[3] = {nanv, 0, 1};

        if (p4gl_date_rect(m, bmin, bmax, 0, 0, 0, 100, 100, 100, rect) != 0) { fail++; printf("FAIL zero viewport\n"); }
        if (p4gl_date_rect(m, bad, bmax, 0, 0, 100, 100, 100, 100, rect) != 0) { fail++; printf("FAIL NaN bounds\n"); }
        if (p4gl_date_rect(m, bmin, bmax, 0, 0, 100, 100, 100, 100, rect) != 1 || rect[0] != 0 || rect[2] != 100) { fail++; printf("FAIL w=z box\n"); }
        bmin[2] = -1.0f; /* reaches the plane (w = z <= 0) */
        if (p4gl_date_rect(m, bmin, bmax, 0, 0, 100, 100, 100, 100, rect) != 0) { fail++; printf("FAIL box behind the camera plane\n"); }
    }
    printf("date_rect: %d front boxes checked (%d tight under a quarter of the target, %d empty), %d near-plane boxes sent to the full copy, %d failures\n", checked, tight, empty, full, fail);
    return fail != 0;
}
