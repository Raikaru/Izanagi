/* Kit donor from Golden: the human Teddie of Golden's battle model (model/pack/bc008_c12.pac, "kumanakami") as the
 * source of the claws set. Golden's bones are named, not numbered, and its axes are mirrored (z) and rotated about the
 * vertical against the PS2 rig, so:
 *   - bone names become PS2 HAnim ids through Golden's own protagonist (bc001): each Golden Yu bone takes the id of the
 *     PS2 Yu node at the same bind position (z mirrored), and a donor bone takes the id of the Yu bone of its name;
 *   - the retarget copies the donor's world rotation delta from its bind pose onto the host's bind pose
 *     (P4RetargetOptions.delta), in PS2 axes (F = diag(-1, 1, -1) conjugation);
 *   - the clip of slot k is Golden motion k (a battle model's motions are the PS2 slots, in order);
 *   - the weapon sits in the hand by the PS2 Teddie's attach entry, collapsed onto the hand node (a static grip).
 * Hit timing comes from Golden's MODEL.TBL row of the unit (the same +0x1A / +0x3C layout, 382 bytes a row).
 * Pure C over the clean-room Golden model parser (include/p4pc/golden_model.h). */
#include "p4model_donor.h"
#include "p4pc/golden_model.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NONE P4_GOLDEN_MODEL_NONE

static uint32_t u32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static float f32(const uint8_t *p)
{
    uint32_t v = u32(p);
    float f;
    memcpy(&f, &v, 4);
    return f;
}

typedef struct GBone {
    uint32_t node;
    int32_t parent;
    double R[9], T[3];  /* local bind, PS2 axes, column convention */
    char name[64];
} GBone;

typedef struct GRig {
    P4GoldenModel model;
    P4GoldenMotions motions;
    GBone *bones;
    uint32_t count;
    uint32_t firstModel;   /* the GMO node whose motions are the battle slots */
} GRig;

static void grig_free(GRig *g)
{
    free(g->bones);
    p4_golden_model_motions_free(&g->motions);
    p4_golden_model_free(&g->model);
    memset(g, 0, sizeof *g);
}

/* Z * Y * X Euler matrix (radians), column convention. */
static void euler_to_m(const double e[3], double m[9])
{
    const double cx = cos(e[0]), sx = sin(e[0]), cy = cos(e[1]), sy = sin(e[1]), cz = cos(e[2]), sz = sin(e[2]);
    const double rx[9] = {1, 0, 0, 0, cx, -sx, 0, sx, cx}, ry[9] = {cy, 0, sy, 0, 1, 0, -sy, 0, cy}, rz[9] = {cz, -sz, 0, sz, cz, 0, 0, 0, 1};
    double t[9];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) t[i * 3 + j] = ry[i * 3] * rx[j] + ry[i * 3 + 1] * rx[3 + j] + ry[i * 3 + 2] * rx[6 + j];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) m[i * 3 + j] = rz[i * 3] * t[j] + rz[i * 3 + 1] * t[3 + j] + rz[i * 3 + 2] * t[6 + j];
}

/* Golden -> PS2 axes: F M F with F = diag(-1, 1, -1) */
static void conj_f(const double *m, double *r)
{
    static const double s[9] = {1, -1, 1, -1, 1, -1, 1, -1, 1}; /* F_ii * F_jj */
    for (int i = 0; i < 9; ++i) r[i] = m[i] * s[i];
}

static int grig_load(GRig *g, const uint8_t *bytes, size_t size, char *error, size_t error_size)
{
    memset(g, 0, sizeof *g);
    if (p4_golden_model_parse(bytes, size, &g->model, error, error_size)) return -1;
    const P4GoldenModel *m = &g->model;
    uint32_t count = 0;
    for (uint32_t i = 0; i < m->count; ++i) count += m->nodes[i].type == 4;
    g->bones = calloc(count ? count : 1, sizeof *g->bones);
    if (!g->bones || !count) {
        snprintf(error, error_size, "a Golden model without bones");
        grig_free(g);
        return -1;
    }
    for (uint32_t i = 0; i < m->count; ++i) {
        if (m->nodes[i].type != 4) continue;
        GBone *b = &g->bones[g->count];
        b->node = i;
        b->parent = -1;
        double euler[3] = {0, 0, 0}, quat[4] = {0, 0, 0, 0};
        int have_quat = 0;
        const uint8_t *name = m->bytes + m->nodes[i].name;
        snprintf(b->name, sizeof b->name, "%.*s", (int)(m->nodes[i].name_size < 63 ? m->nodes[i].name_size : 63), (const char *)name);
        double t[3] = {0, 0, 0};
        for (uint32_t c = m->nodes[i].first; c != NONE; c = m->nodes[c].next) {
            const uint8_t *p = m->bytes + m->nodes[c].args;
            switch (m->nodes[c].type) {
            case 0x8041: b->parent = (int32_t)(u32(p) & 0xFFF); break;
            case 0x8048: for (int k = 0; k < 3; ++k) t[k] = f32(p + 4 * k); break;
            case 0x8049: for (int k = 0; k < 3; ++k) euler[k] = f32(p + 4 * k); break;
            case 0x804b: for (int k = 0; k < 4; ++k) quat[k] = f32(p + 4 * k); have_quat = 1; break;
            default: break;
            }
        }
        double r[9];
        if (have_quat) p4_quat_to_m(quat, r);
        else euler_to_m(euler, r);
        conj_f(r, b->R);
        b->T[0] = -t[0]; b->T[1] = t[1]; b->T[2] = -t[2];
        if (b->parent == (int32_t)g->count) b->parent = -1;
        ++g->count;
    }
    for (uint32_t i = 0; i < g->count; ++i)
        if (g->bones[i].parent >= (int32_t)i) {
            snprintf(error, error_size, "a Golden bone's parent does not precede it");
            grig_free(g);
            return -1;
        }
    if (p4_golden_model_motions(m, &g->motions, error, error_size)) {
        grig_free(g);
        return -1;
    }
    g->firstModel = g->motions.clip_count ? g->motions.clips[0].model : NONE;
    return 0;
}

/* The Golden bones as a rig; node ids from `ids` (one per bone), negative = unmapped. */
static int grig_rig(const GRig *g, const int32_t *ids, P4Rig *rig)
{
    if (p4_rig_alloc(rig, g->count, g->count)) return -1;
    for (uint32_t i = 0; i < g->count; ++i) {
        rig->parent[i] = g->bones[i].parent;
        memcpy(rig->bindR[i], g->bones[i].R, sizeof g->bones[i].R);
        memcpy(rig->bindT[i], g->bones[i].T, sizeof g->bones[i].T);
        rig->nodeId[i] = ids ? ids[i] : -1000 - (int32_t)i;
        rig->nodeFrame[i] = i;
    }
    if (p4_rig_finish(rig)) {
        p4_rig_free(rig);
        return -1;
    }
    return 0;
}

static void world_bind(const P4Rig *rig, double (*wp)[3])
{
    double (*wq)[9] = calloc(rig->frames, sizeof *wq);
    if (!wq) return;
    for (uint32_t k = 0; k < rig->frames; ++k) {
        const uint32_t fi = rig->order[k];
        const int32_t p = rig->parent[fi];
        if (p < 0) {
            memcpy(wq[fi], rig->bindR[fi], 9 * sizeof(double));
            memcpy(wp[fi], rig->bindT[fi], 3 * sizeof(double));
        } else {
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j)
                    wq[fi][i * 3 + j] = wq[p][i * 3] * rig->bindR[fi][j] + wq[p][i * 3 + 1] * rig->bindR[fi][3 + j] + wq[p][i * 3 + 2] * rig->bindR[fi][6 + j];
                wp[fi][i] = wp[p][i] + wq[p][i * 3] * rig->bindT[fi][0] + wq[p][i * 3 + 1] * rig->bindT[fi][1] + wq[p][i * 3 + 2] * rig->bindT[fi][2];
            }
        }
    }
    free(wq);
}

/* Golden bone name -> PS2 id: each Golden bone of the protagonist takes the PS2 Yu node at its bind position. */
static int build_idmap(const GRig *goldenYu, const P4Rig *hostRig, int32_t *ids)
{
    P4Rig grig;
    if (grig_rig(goldenYu, NULL, &grig)) return -1;
    double (*gp)[3] = calloc(grig.frames, sizeof *gp), (*hp)[3] = calloc(hostRig->frames, sizeof *hp);
    uint8_t *used = calloc(hostRig->nodes ? hostRig->nodes : 1, 1);
    if (!gp || !hp || !used) {
        free(gp); free(hp); free(used);
        p4_rig_free(&grig);
        return -1;
    }
    world_bind(&grig, gp);
    world_bind(hostRig, hp);
    for (uint32_t i = 0; i < goldenYu->count; ++i) {
        ids[i] = -1;
        double best = 0;
        int32_t pick = -1;
        for (uint32_t n = 0; n < hostRig->nodes; ++n) {
            if (used[n]) continue;
            const double *cp = hp[hostRig->nodeFrame[n]];
            const double d = sqrt((cp[0] - gp[i][0]) * (cp[0] - gp[i][0]) + (cp[1] - gp[i][1]) * (cp[1] - gp[i][1]) + (cp[2] - gp[i][2]) * (cp[2] - gp[i][2]));
            if (pick < 0 || d < best) {
                best = d;
                pick = (int32_t)n;
            }
        }
        if (pick >= 0 && best < 1.5) {
            ids[i] = hostRig->nodeId[pick];
            used[pick] = 1;
        }
    }
    free(gp); free(hp); free(used);
    p4_rig_free(&grig);
    return 0;
}

typedef struct Curve {
    uint32_t keys, dims;
    float *data;   /* keys x (1 + dims): time, values */
} Curve;

static void curve_free(Curve *c)
{
    free(c->data);
    memset(c, 0, sizeof *c);
}

static int curve_read(const P4GoldenModel *m, uint32_t node, Curve *c)
{
    memset(c, 0, sizeof *c);
    if (node == NONE || m->nodes[node].type != 12) return -1;
    const uint8_t *a = m->bytes + m->nodes[node].args;
    c->dims = u32(a + 4);
    c->keys = u32(a + 8);
    if (!c->keys || c->dims > 4) return -1;
    c->data = malloc((size_t)c->keys * (1 + c->dims) * sizeof *c->data);
    if (!c->data) return -1;
    for (uint32_t k = 0; k < c->keys; ++k) {
        float time, v[4] = {0, 0, 0, 0};
        if (p4_golden_model_curve_key(m, node, k, &time, v)) {
            curve_free(c);
            return -1;
        }
        c->data[k * (1 + c->dims)] = time;
        for (uint32_t j = 0; j < c->dims; ++j) c->data[k * (1 + c->dims) + 1 + j] = v[j];
    }
    return 0;
}

static void slerp4(const double *a, const double *b0, double u, double *out)
{
    double b[4] = {b0[0], b0[1], b0[2], b0[3]};
    double d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    if (d < 0) {
        for (int i = 0; i < 4; ++i) b[i] = -b[i];
        d = -d;
    }
    if (d > 0.9995) {
        for (int i = 0; i < 4; ++i) out[i] = a[i] + u * (b[i] - a[i]);
    } else {
        const double th = acos(d), s = sin(th), wa = sin((1 - u) * th) / s, wb = sin(u * th) / s;
        for (int i = 0; i < 4; ++i) out[i] = wa * a[i] + wb * b[i];
    }
    double n = sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2] + out[3] * out[3]);
    if (n == 0) n = 1;
    for (int i = 0; i < 4; ++i) out[i] /= n;
}

/* A curve at frame tf: clamped at its ends, spherical for rotations, linear for translations; in PS2 axes. */
static void curve_eval(const Curve *c, double tf, int rotation, double *out)
{
    const uint32_t stride = 1 + c->dims;
    const double *row[2];
    double u = 0;
    double a[4] = {0, 0, 0, 0}, b[4] = {0, 0, 0, 0};
    const uint32_t keys = c->keys;
    uint32_t lo = 0, hi = 0;
    if (keys == 1 || tf <= c->data[0]) {
        lo = hi = 0;
    } else if (tf >= c->data[(keys - 1) * stride]) {
        lo = hi = keys - 1;
    } else {
        hi = 0;
        while (c->data[hi * stride] < tf) ++hi; /* searchsorted: the first key >= tf */
        if (hi == 0) hi = 1;
        lo = hi - 1;
        const double t0 = c->data[lo * stride], t1 = c->data[hi * stride];
        u = t1 > t0 ? (tf - t0) / (t1 - t0) : 0.0;
    }
    (void)row;
    for (uint32_t j = 0; j < c->dims; ++j) {
        a[j] = c->data[lo * stride + 1 + j];
        b[j] = c->data[hi * stride + 1 + j];
    }
    if (rotation) {
        double q[4], m[9], r[9];
        slerp4(a, b, u, q);
        p4_quat_to_m(q, m);
        conj_f(m, r);
        p4_m_to_quat(r, out);
    } else {
        const double v[3] = {a[0] + u * (b[0] - a[0]), a[1] + u * (b[1] - a[1]), a[2] + u * (b[2] - a[2])};
        out[0] = -v[0]; out[1] = v[1]; out[2] = -v[2];
    }
}

typedef struct GoldenDonor {
    const GRig *rig;
} GoldenDonor;

static int golden_clip(void *user, uint32_t slot, P4RmdClip *out, char *error, size_t error_size)
{
    const GRig *g = ((GoldenDonor *)user)->rig;
    memset(out, 0, sizeof *out);
    /* the model's physical motions: the slots, in order */
    uint32_t seen = 0, clip = NONE;
    for (uint32_t i = 0; i < g->motions.clip_count && clip == NONE; ++i)
        if (g->motions.clips[i].model == g->firstModel && seen++ == slot) clip = i;
    if (clip == NONE) return 1;
    const P4GoldenMotion *mo = &g->motions.clips[clip];
    const double fps = mo->fps, start = mo->start, duration = ((double)mo->end - mo->start) / fps;
    Curve *rot = calloc(g->count, sizeof *rot), *trn = calloc(g->count, sizeof *trn);
    P4RmdTrack *tracks = calloc(g->count, sizeof *tracks);
    int result = -1;
    if (!rot || !trn || !tracks) {
        snprintf(error, error_size, "out of memory");
        goto done;
    }
    for (uint32_t c = 0; c < mo->count; ++c) {
        const P4GoldenChannel *ch = &g->motions.channels[mo->first + c];
        if ((ch->reference >> 16) != 4 || ch->reference == 0xFFFFFFFFu) continue;
        const uint32_t bone = ch->reference & 0xFFF;
        if (bone >= g->count) continue;
        Curve *into = ch->command == 0x4B ? &rot[bone] : ch->command == 0x48 ? &trn[bone] : NULL;
        if (!into) continue;
        curve_free(into);
        if (curve_read(&g->model, ch->curve, into)) {
            snprintf(error, error_size, "motion %u has an unreadable curve", (unsigned)slot);
            goto done;
        }
    }
    for (uint32_t i = 0; i < g->count; ++i) {
        double bq[4];
        p4_m_to_quat(g->bones[i].R, bq);
        size_t n = 0, cap = 4 + (rot[i].data ? rot[i].keys : 0) + (trn[i].data ? trn[i].keys : 0);
        double *times = malloc(cap * sizeof *times);
        if (!times) {
            snprintf(error, error_size, "out of memory");
            goto done;
        }
        const Curve *cs[2] = {rot[i].data ? &rot[i] : NULL, trn[i].data ? &trn[i] : NULL};
        for (int k = 0; k < 2; ++k)
            for (uint32_t j = 0; cs[k] && j < cs[k]->keys; ++j) {
                const double t = cs[k]->data[j * (1 + cs[k]->dims)];
                size_t at = 0;
                while (at < n && times[at] < t) ++at;
                if (at < n && times[at] == t) continue;
                memmove(times + at + 1, times + at, (n - at) * sizeof *times);
                times[at] = t;
                ++n;
            }
        if (!n) {
            times[0] = start;
            times[1] = mo->end;
            n = 2;
            if (times[1] == times[0]) n = 1;
        }
        P4RmdKey *keys = malloc((n + 2) * sizeof *keys);
        if (!keys) {
            free(times);
            snprintf(error, error_size, "out of memory");
            goto done;
        }
        size_t kc = 0;
        for (size_t j = 0; j < n; ++j) {
            P4RmdKey *k = &keys[kc++];
            k->time = (times[j] - start) / fps;
            if (rot[i].data) curve_eval(&rot[i], times[j], 1, k->q);
            else memcpy(k->q, bq, sizeof bq);
            if (trn[i].data) curve_eval(&trn[i], times[j], 0, k->t);
            else memcpy(k->t, g->bones[i].T, sizeof k->t);
        }
        free(times);
        if (keys[0].time > 1e-6) {
            memmove(keys + 1, keys, kc * sizeof *keys);
            keys[0].time = 0;
            ++kc;
        }
        if (keys[kc - 1].time < duration - 1e-6) {
            keys[kc] = keys[kc - 1];
            keys[kc].time = duration;
            ++kc;
        }
        tracks[i].keys = keys;
        tracks[i].count = (uint32_t)kc;
    }
    out->duration = duration;
    out->nodes = g->count;
    out->tracks = tracks;
    tracks = NULL;
    result = 0;
done:
    for (uint32_t i = 0; rot && i < g->count; ++i) curve_free(&rot[i]);
    for (uint32_t i = 0; trn && i < g->count; ++i) curve_free(&trn[i]);
    free(rot);
    free(trn);
    if (tracks) {
        for (uint32_t i = 0; i < g->count; ++i) free(tracks[i].keys);
        free(tracks);
    }
    return result;
}

/* The weapon grip collapsed onto the hand node: the donor's attach entry 500 times the local frames from its node up to
 * (excluding) the hand. */
int p4_kit_static_grip(const P4Rmd *donor, int32_t handId, int32_t *node, float matrix[12], char *error, size_t error_size)
{
    const P4RmdAttach *entry = p4_rmd_attach(donor, 500);
    if (!entry) {
        snprintf(error, error_size, "the grip donor has no attach entry 500");
        return -1;
    }
    int32_t f = -1;
    for (uint32_t i = 0; i < donor->frameCount; ++i)
        if (donor->frames[i].nodeId == entry->node) {
            f = (int32_t)i;
            break;
        }
    double tg[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    while (f >= 0 && donor->frames[f].nodeId != handId) {
        const P4RmdFrame *fr = &donor->frames[f];
        const double l[16] = {fr->rotation[0], fr->rotation[1], fr->rotation[2], 0, fr->rotation[3], fr->rotation[4], fr->rotation[5], 0,
                              fr->rotation[6], fr->rotation[7], fr->rotation[8], 0, fr->position[0], fr->position[1], fr->position[2], 1};
        double t[16];
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) {
                double s = 0;
                for (int k = 0; k < 4; ++k) s += tg[i * 4 + k] * l[k * 4 + j];
                t[i * 4 + j] = s;
            }
        memcpy(tg, t, sizeof tg);
        f = donor->frames[f].parent;
    }
    if (f < 0) {
        snprintf(error, error_size, "the grip donor's weapon node %d has no ancestor %d", (int)entry->node, (int)handId);
        return -1;
    }
    const float *m = entry->matrix;
    const double md[16] = {m[0], m[1], m[2], 0, m[4], m[5], m[6], 0, m[8], m[9], m[10], 0, m[12], m[13], m[14], 1};
    double my[16];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            double s = 0;
            for (int k = 0; k < 4; ++k) s += md[i * 4 + k] * tg[k * 4 + j];
            my[i * 4 + j] = s;
        }
    *node = handId;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 3; ++j) matrix[i * 3 + j] = (float)my[i * 4 + j];
    return 0;
}

int p4_kit_cook_golden_donor(const P4KitGoldenDonor *in, uint8_t **blob, size_t *size, char *error, size_t error_size)
{
    P4Rmd host, gripRmd;
    P4Rig hostRig, donorRig;
    GRig goldenYu, donor;
    int32_t *yuIds = NULL, *ids = NULL;
    int result = -1, haveGrip = 0, haveGoldenYu = 0, haveDonor = 0, haveDonorRig = 0;
    memset(&host, 0, sizeof host);
    memset(&gripRmd, 0, sizeof gripRmd);
    memset(&hostRig, 0, sizeof hostRig);
    memset(&donorRig, 0, sizeof donorRig);
    memset(&goldenYu, 0, sizeof goldenYu);
    memset(&donor, 0, sizeof donor);
    if (p4_rmd_parse(in->host, in->hostSize, &host, error, error_size)) return -1;
    if (p4_rig_from_rmd(&host, &hostRig)) {
        snprintf(error, error_size, "the host skeleton is malformed");
        p4_rmd_free(&host);
        return -1;
    }
    if (p4_rmd_parse(in->gripRmd, in->gripRmdSize, &gripRmd, error, error_size)) goto done;
    haveGrip = 1;
    if (grig_load(&goldenYu, in->goldenHost, in->goldenHostSize, error, error_size)) goto done;
    haveGoldenYu = 1;
    if (grig_load(&donor, in->donor, in->donorSize, error, error_size)) goto done;
    haveDonor = 1;
    yuIds = malloc(goldenYu.count * sizeof *yuIds);
    ids = malloc(donor.count * sizeof *ids);
    if (!yuIds || !ids || build_idmap(&goldenYu, &hostRig, yuIds)) {
        snprintf(error, error_size, "cannot map Golden's bones onto the host skeleton");
        goto done;
    }
    for (uint32_t i = 0; i < donor.count; ++i) {
        ids[i] = -1000 - (int32_t)i;
        for (uint32_t k = 0; k < goldenYu.count; ++k)
            if (yuIds[k] >= 0 && !strcmp(donor.bones[i].name, goldenYu.bones[k].name)) {
                ids[i] = yuIds[k];
                break;
            }
    }
    if (grig_rig(&donor, ids, &donorRig)) {
        snprintf(error, error_size, "the Golden donor skeleton is malformed");
        goto done;
    }
    haveDonorRig = 1;
    const double hostHeight = p4_rig_bind_world_y(&hostRig, 1000), donorHeight = p4_rig_bind_world_y(&donorRig, 1000);
    if (!(hostHeight > 1.0) || !(donorHeight > 1.0)) {
        snprintf(error, error_size, "the Golden donor has no pelvis (HAnim 1000) above the ground");
        goto done;
    }
    GoldenDonor user = {&donor};
    P4KitInput input;
    memset(&input, 0, sizeof input);
    input.host = &host;
    input.hostRig = &hostRig;
    input.donorRig = &donorRig;
    input.clip = golden_clip;
    input.user = &user;
    input.options.scale = hostHeight / donorHeight;
    input.options.delta = 1;
    input.unit = in->unit;
    input.source = in->source;
    input.gripMode = P4_KIT_GRIP_STATIC;
    int32_t gripNode;
    if (p4_kit_static_grip(&gripRmd, 1075, &gripNode, input.gripMatrix, error, error_size)) goto done;
    input.gripNode = gripNode;
    uint8_t row[P4_KIT_ROW_BYTES];
    if (in->row) {
        /* Golden's row: 17 hit intervals, then ten-byte motion records (32 of them; the PS2 row holds 27) */
        memcpy(row, in->row + P4_KIT_ROW_FIRST, sizeof row);
        input.row = row;
    }
    result = p4_kit_cook(&input, blob, size, error, error_size);
done:
    (void)haveGrip; (void)haveGoldenYu; (void)haveDonor;
    if (haveDonorRig) p4_rig_free(&donorRig);
    p4_rig_free(&hostRig);
    p4_rmd_free(&host);
    p4_rmd_free(&gripRmd);
    grig_free(&goldenYu);
    grig_free(&donor);
    free(yuIds);
    free(ids);
    return result;
}
