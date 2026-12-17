/* Animation retargeting. See p4model_retarget.h. */
#include "p4model_retarget.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BIPED_FIRST 1000
#define BIPED_LAST 1099

static int fail(char *error, size_t size, const char *format, ...)
{
    if (error && size) {
        va_list args;
        va_start(args, format);
        vsnprintf(error, size, format, args);
        va_end(args);
    }
    return -1;
}

/* ------------------------------------------------------------------------------------------------
 * Small matrix and quaternion helpers (column-vector convention, 3x3 row-major) */

static void mm(const double *a, const double *b, double *r)
{
    double t[9];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) t[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j];
    memcpy(r, t, sizeof t);
}

static void mt(const double *a, double *r)
{
    double t[9];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) t[i * 3 + j] = a[j * 3 + i];
    memcpy(r, t, sizeof t);
}

static void mv(const double *a, const double *v, double *r)
{
    double t[3];
    for (int i = 0; i < 3; ++i) t[i] = a[i * 3] * v[0] + a[i * 3 + 1] * v[1] + a[i * 3 + 2] * v[2];
    memcpy(r, t, sizeof t);
}

static void q_norm(double q[4])
{
    double n = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (n == 0.0) n = 1.0;
    for (int i = 0; i < 4; ++i) q[i] /= n;
}

void p4_quat_to_m(const double qin[4], double m[9])
{
    double q[4] = {qin[0], qin[1], qin[2], qin[3]};
    q_norm(q);
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    m[0] = 1 - 2 * (y * y + z * z); m[1] = 2 * (x * y - z * w); m[2] = 2 * (x * z + y * w);
    m[3] = 2 * (x * y + z * w); m[4] = 1 - 2 * (x * x + z * z); m[5] = 2 * (y * z - x * w);
    m[6] = 2 * (x * z - y * w); m[7] = 2 * (y * z + x * w); m[8] = 1 - 2 * (x * x + y * y);
}

void p4_m_to_quat(const double m[9], double q[4])
{
    const double t = m[0] + m[4] + m[8];
    if (t > 0) {
        double s = sqrt(t + 1) * 2;
        q[0] = (m[7] - m[5]) / s; q[1] = (m[2] - m[6]) / s; q[2] = (m[3] - m[1]) / s; q[3] = s / 4;
    } else if (m[0] > m[4] && m[0] > m[8]) {
        double s = sqrt(1 + m[0] - m[4] - m[8]) * 2;
        q[0] = s / 4; q[1] = (m[1] + m[3]) / s; q[2] = (m[2] + m[6]) / s; q[3] = (m[7] - m[5]) / s;
    } else if (m[4] > m[8]) {
        double s = sqrt(1 + m[4] - m[0] - m[8]) * 2;
        q[0] = (m[1] + m[3]) / s; q[1] = s / 4; q[2] = (m[5] + m[7]) / s; q[3] = (m[2] - m[6]) / s;
    } else {
        double s = sqrt(1 + m[8] - m[0] - m[4]) * 2;
        q[0] = (m[2] + m[6]) / s; q[1] = (m[5] + m[7]) / s; q[2] = s / 4; q[3] = (m[3] - m[1]) / s;
    }
    q_norm(q);
}

static void slerp(const double *a, const double *bin, double u, double *out)
{
    double b[4] = {bin[0], bin[1], bin[2], bin[3]};
    double d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    if (d < 0) {
        for (int i = 0; i < 4; ++i) b[i] = -b[i];
        d = -d;
    }
    if (d > 0.9995) {
        for (int i = 0; i < 4; ++i) out[i] = a[i] + u * (b[i] - a[i]);
        q_norm(out);
        return;
    }
    const double th = acos(d), s = sin(th), wa = sin((1 - u) * th) / s, wb = sin(u * th) / s;
    for (int i = 0; i < 4; ++i) out[i] = wa * a[i] + wb * b[i];
    q_norm(out);
}

/* RenderWare's row-vector 4x4 of a rigid transform */
static void m4mul(const double *a, const double *b, double *r)
{
    double t[16];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            double s = 0;
            for (int k = 0; k < 4; ++k) s += a[i * 4 + k] * b[k * 4 + j];
            t[i * 4 + j] = s;
        }
    memcpy(r, t, sizeof t);
}

static void ltm4(const double (*wq)[9], const double (*wp)[3], uint32_t fi, double *m)
{
    for (int j = 0; j < 3; ++j) {
        for (int k = 0; k < 3; ++k) m[j * 4 + k] = wq[fi][k * 3 + j];
        m[j * 4 + 3] = 0;
    }
    m[12] = wp[fi][0]; m[13] = wp[fi][1]; m[14] = wp[fi][2]; m[15] = 1;
}

static void m4inv_rigid(const double *m, double *r)
{
    double t[16];
    for (int j = 0; j < 3; ++j) {
        for (int k = 0; k < 3; ++k) t[j * 4 + k] = m[k * 4 + j];
        t[j * 4 + 3] = 0;
    }
    for (int j = 0; j < 3; ++j) t[12 + j] = -(m[12] * m[j * 4] + m[13] * m[j * 4 + 1] + m[14] * m[j * 4 + 2]);
    t[15] = 1;
    memcpy(r, t, sizeof t);
}

/* ------------------------------------------------------------------------------------------------
 * Rigs */

void p4_rig_free(P4Rig *rig)
{
    if (!rig) return;
    free(rig->parent);
    free(rig->bindR);
    free(rig->bindT);
    free(rig->order);
    free(rig->nodeId);
    free(rig->nodeFrame);
    free(rig->frameNode);
    memset(rig, 0, sizeof *rig);
}

int p4_rig_alloc(P4Rig *rig, uint32_t frames, uint32_t nodes)
{
    memset(rig, 0, sizeof *rig);
    rig->frames = frames;
    rig->nodes = nodes;
    rig->parent = calloc(frames ? frames : 1, sizeof *rig->parent);
    rig->bindR = calloc(frames ? frames : 1, sizeof *rig->bindR);
    rig->bindT = calloc(frames ? frames : 1, sizeof *rig->bindT);
    rig->order = calloc(frames ? frames : 1, sizeof *rig->order);
    rig->nodeId = calloc(nodes ? nodes : 1, sizeof *rig->nodeId);
    rig->nodeFrame = calloc(nodes ? nodes : 1, sizeof *rig->nodeFrame);
    rig->frameNode = calloc(frames ? frames : 1, sizeof *rig->frameNode);
    if (!rig->parent || !rig->bindR || !rig->bindT || !rig->order || !rig->nodeId || !rig->nodeFrame || !rig->frameNode) {
        p4_rig_free(rig);
        return -1;
    }
    for (uint32_t i = 0; i < frames; ++i) rig->frameNode[i] = -1;
    return 0;
}

int p4_rig_finish(P4Rig *rig)
{
    uint8_t *seen = calloc(rig->frames ? rig->frames : 1, 1);
    uint32_t n = 0;
    if (!seen) return -1;
    for (uint32_t i = 0; i < rig->frames; ++i) {
        uint32_t chain[4096], depth = 0, f = i;
        while (!seen[f]) {
            if (depth >= 4096) {
                free(seen);
                return -1;
            }
            chain[depth++] = f;
            const int32_t p = rig->parent[f];
            if (p < 0 || p == (int32_t)f) break;
            f = (uint32_t)p;
        }
        while (depth) {
            const uint32_t g = chain[--depth];
            if (seen[g]) continue;
            seen[g] = 1;
            rig->order[n++] = g;
        }
    }
    free(seen);
    for (uint32_t i = 0; i < rig->nodes; ++i) rig->frameNode[rig->nodeFrame[i]] = (int32_t)i;
    return n == rig->frames ? 0 : -1;
}

int p4_rig_from_rmd(const P4Rmd *rmd, P4Rig *rig)
{
    if (p4_rig_alloc(rig, rmd->frameCount, rmd->nodeCount)) return -1;
    for (uint32_t i = 0; i < rmd->frameCount; ++i) {
        const P4RmdFrame *f = &rmd->frames[i];
        rig->parent[i] = f->parent == (int32_t)i ? -1 : f->parent;
        double rows[9];
        for (int k = 0; k < 9; ++k) rows[k] = f->rotation[k];
        mt(rows, rig->bindR[i]);
        for (int k = 0; k < 3; ++k) rig->bindT[i][k] = f->position[k];
    }
    for (uint32_t n = 0; n < rmd->nodeCount; ++n) {
        rig->nodeId[n] = rmd->nodeId[n];
        rig->nodeFrame[n] = rmd->nodeFrame[n];
    }
    if (p4_rig_finish(rig)) {
        p4_rig_free(rig);
        return -1;
    }
    return 0;
}

int32_t p4_rig_node_of_id(const P4Rig *rig, int32_t nodeId)
{
    for (uint32_t i = 0; i < rig->nodes; ++i)
        if (rig->nodeId[i] == nodeId) return (int32_t)i;
    return -1;
}

/* Local rotations/translations -> world rotations and positions. `hasQ`/`hasT` say which frames use the given local
 * value instead of their bind. */
static void rig_fk(const P4Rig *rig, const double (*lq)[9], const double (*lt)[3], const uint8_t *hasQ, const uint8_t *hasT,
                   double (*wq)[9], double (*wp)[3])
{
    for (uint32_t k = 0; k < rig->frames; ++k) {
        const uint32_t fi = rig->order[k];
        const double *q = hasQ && hasQ[fi] ? lq[fi] : rig->bindR[fi];
        const double *t = hasT && hasT[fi] ? lt[fi] : rig->bindT[fi];
        const int32_t p = rig->parent[fi];
        if (p < 0) {
            memcpy(wq[fi], q, 9 * sizeof(double));
            memcpy(wp[fi], t, 3 * sizeof(double));
        } else {
            mm(wq[p], q, wq[fi]);
            for (int j = 0; j < 3; ++j) wp[fi][j] = wp[p][j] + wq[p][j * 3] * t[0] + wq[p][j * 3 + 1] * t[1] + wq[p][j * 3 + 2] * t[2];
        }
    }
}

double p4_rig_bind_world_y(const P4Rig *rig, int32_t nodeId)
{
    const int32_t n = p4_rig_node_of_id(rig, nodeId);
    double (*wq)[9] = calloc(rig->frames ? rig->frames : 1, sizeof *wq);
    double (*wp)[3] = calloc(rig->frames ? rig->frames : 1, sizeof *wp);
    double y = 0;
    if (wq && wp && n >= 0) {
        rig_fk(rig, NULL, NULL, NULL, NULL, wq, wp);
        y = wp[rig->nodeFrame[n]][1];
    }
    free(wq);
    free(wp);
    return y;
}

/* ------------------------------------------------------------------------------------------------
 * Retargeting */

static void sample(const P4RmdTrack *track, double t, double q[4], double tr[3])
{
    const P4RmdKey *k = track->keys;
    const uint32_t n = track->count;
    if (t <= k[0].time) {
        memcpy(q, k[0].q, 4 * sizeof(double));
        memcpy(tr, k[0].t, 3 * sizeof(double));
        return;
    }
    if (t >= k[n - 1].time) {
        memcpy(q, k[n - 1].q, 4 * sizeof(double));
        memcpy(tr, k[n - 1].t, 3 * sizeof(double));
        return;
    }
    uint32_t lo = 0, hi = n - 1;
    while (hi - lo > 1) {
        const uint32_t mid = (lo + hi) / 2;
        if (k[mid].time <= t) lo = mid;
        else hi = mid;
    }
    const double u = k[hi].time > k[lo].time ? (t - k[lo].time) / (k[hi].time - k[lo].time) : 0.0;
    slerp(k[lo].q, k[hi].q, u, q);
    for (int i = 0; i < 3; ++i) tr[i] = k[lo].t[i] + u * (k[hi].t[i] - k[lo].t[i]);
}

static int time_order(const void *a, const void *b)
{
    const double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

static double round6(double v)
{
    return floor(v * 1e6 + 0.5) / 1e6;
}

static void drive_grip(const P4Rig *host, const P4Rig *donor, const P4Grip *grip, const double (*dwq)[9], const double (*dwp)[3],
                       double (*ylq)[9], double (*ylt)[3], uint8_t *hasQ, uint8_t *hasT, double (*ywq)[9], double (*ywp)[3])
{
    const int32_t dh = p4_rig_node_of_id(donor, grip->donorHandId), hh = p4_rig_node_of_id(host, grip->hostHandId),
                  gn = p4_rig_node_of_id(host, grip->hostNodeId);
    double ww[16], tmp[16], inv[16], rel[16], tgt[16];
    ltm4(dwq, dwp, grip->donorFrame, tmp);
    m4mul(grip->matrix, tmp, ww);
    ltm4(dwq, dwp, donor->nodeFrame[dh], tmp);
    m4inv_rigid(tmp, inv);
    m4mul(ww, inv, rel);
    rig_fk(host, (const double (*)[9])ylq, (const double (*)[3])ylt, hasQ, hasT, ywq, ywp);
    ltm4(ywq, ywp, host->nodeFrame[hh], tmp);
    m4mul(rel, tmp, tgt);
    const uint32_t gfi = host->nodeFrame[gn];
    const int32_t par = host->parent[gfi];
    double wq[9];
    for (int j = 0; j < 3; ++j)
        for (int k = 0; k < 3; ++k) wq[j * 3 + k] = tgt[k * 4 + j];
    double pt[9];
    if (par < 0) {
        memcpy(ylq[gfi], wq, sizeof wq);
        for (int j = 0; j < 3; ++j) ylt[gfi][j] = tgt[12 + j];
    } else {
        mt(ywq[par], pt);
        mm(pt, wq, ylq[gfi]);
        const double d[3] = {tgt[12] - ywp[par][0], tgt[13] - ywp[par][1], tgt[14] - ywp[par][2]};
        mv(pt, d, ylt[gfi]);
    }
    hasQ[gfi] = hasT[gfi] = 1;
}

/* Keys the player cannot see: a key that the linear/spherical interpolation of the kept keys around it reproduces to within
 * 0.04 degrees and 0.015 units is dropped (the retargeted clip carries every donor key time on every node, most of them
 * redundant for a node the donor leaves nearly still), which keeps a kit's animations the size of retail ones. */
#define REDUCE_ROTATION 6.98e-4 /* 0.04 degrees, in radians */
#define REDUCE_TRANSLATION 0.015

static int reduction_holds(const P4RmdKey *k, uint32_t a, uint32_t e)
{
    for (uint32_t i = a + 1; i < e; ++i) {
        const double u = (k[i].time - k[a].time) / (k[e].time - k[a].time);
        double q[4];
        slerp(k[a].q, k[e].q, u, q);
        double dot = fabs(q[0] * k[i].q[0] + q[1] * k[i].q[1] + q[2] * k[i].q[2] + q[3] * k[i].q[3]);
        if (dot > 1) dot = 1;
        if (2 * acos(dot) > REDUCE_ROTATION) return 0;
        for (int c = 0; c < 3; ++c)
            if (fabs(k[a].t[c] + u * (k[e].t[c] - k[a].t[c]) - k[i].t[c]) > REDUCE_TRANSLATION) return 0;
    }
    return 1;
}

static void reduce_track(P4RmdTrack *tr)
{
    if (tr->count <= 2) return;
    P4RmdKey *k = tr->keys;
    uint32_t kept = 1, anchor = 0;
    for (uint32_t e = 2; e < tr->count; ++e) {
        if (k[e].time > k[anchor].time && reduction_holds(k, anchor, e)) continue;
        k[kept++] = k[e - 1];
        anchor = e - 1;
    }
    k[kept++] = k[tr->count - 1];
    tr->count = kept;
}

int p4_retarget_clip(const P4Rig *host, const P4Rig *donor, const P4RmdClip *clip, const P4RetargetOptions *options,
                     P4RmdClip *out, char *error, size_t error_size)
{
    memset(out, 0, sizeof *out);
    if (clip->nodes != donor->nodes) return fail(error, error_size, "the clip has %u tracks for %u donor nodes", (unsigned)clip->nodes, (unsigned)donor->nodes);
    const uint32_t hn = host->nodes, dn = donor->nodes, hf = host->frames, df = donor->frames;
    for (uint32_t i = 0; i < dn; ++i)
        if (!clip->tracks[i].count) return fail(error, error_size, "donor node %d has no keys", (int)donor->nodeId[i]);
    /* key times: every donor key time, 0 and the duration */
    size_t total = 2;
    for (uint32_t i = 0; i < dn; ++i) total += clip->tracks[i].count;
    double *times = malloc(total * sizeof *times);
    if (!times) return fail(error, error_size, "out of memory");
    size_t nt = 0;
    times[nt++] = 0.0;
    for (uint32_t i = 0; i < dn; ++i)
        for (uint32_t k = 0; k < clip->tracks[i].count; ++k) times[nt++] = round6(clip->tracks[i].keys[k].time);
    qsort(times, nt, sizeof *times, time_order);
    size_t u = 0;
    for (size_t i = 0; i < nt; ++i)
        if (!u || times[i] != times[u - 1]) times[u++] = times[i];
    nt = u;
    if (times[0] != 0.0) { /* a negative key time: times[0] sorts first */
        memmove(times + 1, times, nt * sizeof *times);
        times[0] = 0.0;
        ++nt;
    }
    if (fabs(times[nt - 1] - clip->duration) > 1e-4) {
        times = realloc(times, (nt + 1) * sizeof *times);
        times[nt++] = clip->duration;
    }
    /* A driven grip's chain (hand to dummy) also gets a key at every 60th of a second: the donor's weapon chain turns through
     * several nodes, each interpolated on its own keys, so between two keys the composite is not the grip's own interpolation,
     * and at 30 or 60 flips a second those are the poses that show. */
    uint8_t *main_time = NULL;
    size_t nm = nt;
    if (options->grip) {
        const size_t ticks = (size_t)floor(clip->duration * 60.0 + 1e-6) + 1;
        double *wide = malloc((nt + ticks) * sizeof *wide);
        main_time = malloc(nt + ticks);
        if (!wide || !main_time) {
            free(wide);
            free(main_time);
            free(times);
            return fail(error, error_size, "out of memory");
        }
        nm = 0;
        size_t a = 0, k = 0;
        while (a < nt || k < ticks) {
            const double tick = (double)k / 60.0;
            if (a < nt && (k >= ticks || times[a] <= tick + 1e-6)) {
                if (k < ticks && fabs(times[a] - tick) <= 1e-6) ++k; /* a key at a tick: one time */
                wide[nm] = times[a++];
                main_time[nm++] = 1;
            } else {
                wide[nm] = tick;
                main_time[nm++] = 0;
                ++k;
            }
        }
        free(times);
        times = wide;
    }
    /* shared biped nodes: host node -> donor node */
    int32_t *donor_of = malloc(hn * sizeof *donor_of);
    P4RmdTrack *tracks = calloc(hn, sizeof *tracks);
    double (*dlq)[9] = calloc(df ? df : 1, sizeof *dlq), (*dlt)[3] = calloc(df ? df : 1, sizeof *dlt);
    double (*dwq)[9] = calloc(df ? df : 1, sizeof *dwq), (*dwp)[3] = calloc(df ? df : 1, sizeof *dwp);
    double (*dwq0)[9] = calloc(df ? df : 1, sizeof *dwq0), (*dwp0)[3] = calloc(df ? df : 1, sizeof *dwp0);
    double (*ylq)[9] = calloc(hf ? hf : 1, sizeof *ylq), (*ylt)[3] = calloc(hf ? hf : 1, sizeof *ylt);
    double (*ywq)[9] = calloc(hf ? hf : 1, sizeof *ywq), (*ywp)[3] = calloc(hf ? hf : 1, sizeof *ywp);
    double (*ywq0)[9] = calloc(hf ? hf : 1, sizeof *ywq0), (*ywp0)[3] = calloc(hf ? hf : 1, sizeof *ywp0);
    uint8_t *dhas = malloc(df ? df : 1), *hasQ = calloc(hf ? hf : 1, 1), *hasT = calloc(hf ? hf : 1, 1);
    int result = -1;
    if (!donor_of || !tracks || !dlq || !dlt || !dwq || !dwp || !dwq0 || !dwp0 || !ylq || !ylt || !ywq || !ywp || !ywq0 || !ywp0 ||
        !dhas || !hasQ || !hasT) {
        fail(error, error_size, "out of memory");
        goto done;
    }
    for (uint32_t i = 0; i < hn; ++i) {
        donor_of[i] = -1;
        const int32_t id = host->nodeId[i];
        if (id >= BIPED_FIRST && id <= BIPED_LAST) donor_of[i] = p4_rig_node_of_id(donor, id);
        tracks[i].keys = malloc(nm * sizeof(P4RmdKey));
        if (!tracks[i].keys) {
            fail(error, error_size, "out of memory");
            goto done;
        }
    }
    rig_fk(donor, NULL, NULL, NULL, NULL, dwq0, dwp0);
    rig_fk(host, NULL, NULL, NULL, NULL, ywq0, ywp0);
    memset(dhas, 1, df ? df : 1);
    /* the nodes of the weapon's chain, hand to grip dummy, take the in-between keys: the dummy's pose is relative to them */
    uint8_t *dense = calloc(hn ? hn : 1, 1);
    if (!dense) {
        fail(error, error_size, "out of memory");
        goto done;
    }
    if (options->grip) {
        int32_t f = (int32_t)host->nodeFrame[p4_rig_node_of_id(host, options->grip->hostNodeId)];
        const int32_t hand_frame = (int32_t)host->nodeFrame[p4_rig_node_of_id(host, options->grip->hostHandId)];
        while (f >= 0) {
            if (host->frameNode[f] >= 0) dense[host->frameNode[f]] = 1;
            if (f == hand_frame) break;
            f = host->parent[f];
        }
    }
    for (size_t ti = 0; ti < nm; ++ti) {
        const double t = times[ti];
        for (uint32_t i = 0; i < dn; ++i) {
            double q[4], tr[3];
            sample(&clip->tracks[i], t, q, tr);
            const uint32_t fi = donor->nodeFrame[i];
            p4_quat_to_m(q, dlq[fi]);
            memcpy(dlt[fi], tr, sizeof tr);
        }
        /* frames that are not donor nodes keep their bind */
        {
            uint8_t *isnode = calloc(df, 1);
            if (!isnode) {
                fail(error, error_size, "out of memory");
                goto done;
            }
            for (uint32_t i = 0; i < dn; ++i) isnode[donor->nodeFrame[i]] = 1;
            rig_fk(donor, (const double (*)[9])dlq, (const double (*)[3])dlt, isnode, isnode, dwq, dwp);
            free(isnode);
        }
        memset(hasQ, 0, hf ? hf : 1);
        memset(hasT, 0, hf ? hf : 1);
        for (uint32_t k = 0; k < hf; ++k) {
            const uint32_t fi = host->order[k];
            const int32_t hn_i = host->frameNode[fi];
            const int32_t p = host->parent[fi];
            const int32_t dn_i = hn_i >= 0 ? donor_of[hn_i] : -1;
            if (dn_i >= 0) {
                const uint32_t dfi = donor->nodeFrame[dn_i];
                double target[9], local[9], pt[9];
                if (options->delta) {
                    double tmp[9], tdt[9];
                    mt(dwq0[dfi], tdt);
                    mm(dwq[dfi], tdt, tmp);
                    mm(tmp, ywq0[fi], target);
                } else {
                    memcpy(target, dwq[dfi], sizeof target);
                }
                if (p >= 0) {
                    mt(ywq[p], pt);
                    mm(pt, target, local);
                } else {
                    memcpy(local, target, sizeof local);
                }
                memcpy(ylq[fi], local, sizeof local);
                hasQ[fi] = 1;
                const int32_t dp = donor->parent[dfi];
                double dd[3];
                for (int a = 0; a < 3; ++a) dd[a] = dlt[dfi][a] - donor->bindT[dfi][a];
                if (fmax(fmax(fabs(dd[0]), fabs(dd[1])), fabs(dd[2])) > 1e-3 && dp >= 0) {
                    double w[3], loc[3];
                    mv(dwq[dp], dd, w);
                    for (int a = 0; a < 3; ++a) w[a] *= options->scale;
                    if (p >= 0) {
                        mt(ywq[p], pt);
                        mv(pt, w, loc);
                    } else {
                        memcpy(loc, w, sizeof loc);
                    }
                    for (int a = 0; a < 3; ++a) ylt[fi][a] = host->bindT[fi][a] + loc[a];
                    hasT[fi] = 1;
                }
                if (p < 0) memcpy(ywq[fi], target, sizeof target);
                else mm(ywq[p], local, ywq[fi]);
            } else if (p < 0) {
                memcpy(ywq[fi], host->bindR[fi], 9 * sizeof(double));
            } else {
                mm(ywq[p], host->bindR[fi], ywq[fi]);
            }
        }
        if (options->grip) drive_grip(host, donor, options->grip, dwq, dwp, ylq, ylt, hasQ, hasT, ywq, ywp);
        for (uint32_t i = 0; i < hn; ++i) {
            if (main_time && !main_time[ti] && !dense[i]) continue;
            const uint32_t fi = host->nodeFrame[i];
            P4RmdKey *k = &tracks[i].keys[tracks[i].count++];
            k->time = t;
            p4_m_to_quat(hasQ[fi] ? ylq[fi] : host->bindR[fi], k->q);
            memcpy(k->t, hasT[fi] ? ylt[fi] : host->bindT[fi], 3 * sizeof(double));
        }
    }
    /* sign continuity, constant tracks */
    for (uint32_t i = 0; i < hn; ++i) {
        P4RmdTrack *tr = &tracks[i];
        for (uint32_t k = 1; k < tr->count; ++k) {
            const double *a = tr->keys[k - 1].q;
            double *b = tr->keys[k].q;
            if (a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0)
                for (int c = 0; c < 4; ++c) b[c] = -b[c];
        }
        int constant = 1;
        for (uint32_t k = 1; k < tr->count && constant; ++k) {
            for (int c = 0; c < 4; ++c)
                if (fabs(tr->keys[k].q[c] - tr->keys[0].q[c]) >= 1e-5) constant = 0;
            for (int c = 0; c < 3; ++c)
                if (fabs(tr->keys[k].t[c] - tr->keys[0].t[c]) >= 1e-4) constant = 0;
        }
        if (constant) {
            tr->keys[1] = tr->keys[tr->count - 1];
            tr->keys[1].time = clip->duration;
            tr->count = 2;
        } else {
            reduce_track(tr);
        }
    }
    out->duration = clip->duration;
    out->flags = 0;
    out->nodes = hn;
    out->tracks = tracks;
    tracks = NULL;
    result = 0;
done:
    if (tracks) {
        for (uint32_t i = 0; i < hn; ++i) free(tracks[i].keys);
        free(tracks);
    }
    free(times);
    free(main_time);
    free(dense);
    free(donor_of);
    free(dlq); free(dlt); free(dwq); free(dwp); free(dwq0); free(dwp0);
    free(ylq); free(ylt); free(ywq); free(ywp); free(ywq0); free(ywp0);
    free(dhas); free(hasQ); free(hasT);
    return result;
}
