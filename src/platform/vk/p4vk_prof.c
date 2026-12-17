/* p4vk: GPU timestamps per planner item (P4PC_VK_PROF=1): a bottom-of-pipe timestamp after every render pass, upload batch, transfer and the present, so the
 * time between two of them is that item's GPU time. Items of one kind and size are summed; the table is printed every 600 frames. A measurement tool: it adds
 * a query write per item and reads the results when the slot's fence has passed. */
#include "p4vk_int.h"

#define PROF_MAXQ 1280
#define PROF_CLASSES 400

typedef struct {
    char kind;
    uint32_t w, h;
    int nsub, draws, extra;
    uint64_t id;
    uint32_t fl;
} Meta;

typedef struct {
    VkQueryPool pool;
    uint32_t n;
    int armed;
    Meta meta[PROF_MAXQ];
} Slot;

typedef struct {
    char kind;
    uint32_t w, h;
    int nsub;
    uint64_t id;
    uint32_t fl;
    uint64_t count, draws, ticks;
} Class;

static Slot sSlot[P4VK_FRAMES];
static Class sCl[PROF_CLASSES];
static int sNCl, sOn = -1, sMode;
static uint64_t sFrames, sTotalTicks;

int p4vk_prof_on(void)
{
    if (sOn < 0) {
        const char *v = getenv("P4PC_VK_PROF");

        sOn = v != NULL && (v[0] == '1' || v[0] == '2') && P4V.hasTimestamps;
        sMode = sOn ? v[0] - '0' : 0;
    }
    return sOn;
}

static int ensure_pool(Slot *s)
{
    VkQueryPoolCreateInfo qi = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};

    if (s->pool != VK_NULL_HANDLE) {
        return 1;
    }
    qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
    qi.queryCount = PROF_MAXQ;
    return vkCreateQueryPool(P4V.dev, &qi, NULL, &s->pool) == VK_SUCCESS;
}

/* before an item: the first one of the frame resets the pool and writes the baseline */
void p4vk_prof_begin(VkCommandBuffer cb)
{
    Slot *s = &sSlot[P4V.cur];

    if (!p4vk_prof_on() || s->armed || !ensure_pool(s)) {
        return;
    }
    vkCmdResetQueryPool(cb, s->pool, 0, PROF_MAXQ);
    vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, s->pool, 0);
    s->n = 1;
    s->armed = 1;
}

void p4vk_prof_end(VkCommandBuffer cb, char kind, uint32_t w, uint32_t h, int nsub, int draws)
{
    Slot *s = &sSlot[P4V.cur];

    if (!p4vk_prof_on() || !s->armed || s->n >= PROF_MAXQ) {
        return;
    }
    vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, s->pool, s->n);
    s->meta[s->n].kind = kind;
    s->meta[s->n].w = w;
    s->meta[s->n].h = h;
    s->meta[s->n].nsub = nsub;
    s->meta[s->n].draws = draws;
    s->n++;
}

int p4vk_prof_draws(void)
{
    return p4vk_prof_on() && sMode == 2;
}

/* PROF=2: a stamp after every draw (meaningful with TU_DEBUG=sysmem, where a draw runs when it is recorded), classed by pack program and state */
void p4vk_prof_draw(VkCommandBuffer cb, uint64_t progKey, uint32_t fl, uint32_t w, uint32_t h, int count)
{
    Slot *s = &sSlot[P4V.cur];

    if (!s->armed || s->n >= PROF_MAXQ) {
        return;
    }
    vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, s->pool, s->n);
    s->meta[s->n].kind = 'D';
    s->meta[s->n].w = w;
    s->meta[s->n].h = h;
    s->meta[s->n].nsub = 0;
    s->meta[s->n].draws = count;
    s->meta[s->n].id = progKey;
    s->meta[s->n].fl = fl;
    s->n++;
}

static void print_table(void)
{
    const double ms = (double)P4V.props.limits.timestampPeriod * 1e-6;
    int i, j;
    Class tmp;

    for (i = 0; i < sNCl; i++) {
        for (j = i + 1; j < sNCl; j++) {
            if (sCl[j].ticks > sCl[i].ticks) {
                tmp = sCl[i];
                sCl[i] = sCl[j];
                sCl[j] = tmp;
            }
        }
    }
    fprintf(stderr, "p4vk-prof: %llu frames, GPU %.3f ms/frame (timestamp period %.1f ns)\n", (unsigned long long)sFrames,
            (double)sTotalTicks * ms / (double)(sFrames ? sFrames : 1), (double)P4V.props.limits.timestampPeriod);
    for (i = 0; i < sNCl && i < (sMode == 2 ? 60 : 24); i++) {
        const Class *c = &sCl[i];

        if (c->kind == 'D') {
            fprintf(stderr, "p4vk-prof:   D %016llx fl=%02x %4ux%-4u %7.2f draws/f %7.3f ms/f %5.1f%%  (%.4f ms per draw, %.0f verts avg)\n", (unsigned long long)c->id, c->fl, c->w, c->h,
                    (double)c->count / (double)(sFrames ? sFrames : 1), (double)c->ticks * ms / (double)(sFrames ? sFrames : 1),
                    100.0 * (double)c->ticks / (double)(sTotalTicks ? sTotalTicks : 1), (double)c->ticks * ms / (double)(c->count ? c->count : 1),
                    (double)c->draws / (double)(c->count ? c->count : 1));
            continue;
        }

        fprintf(stderr, "p4vk-prof:   %c %4ux%-4u sub%d  %6.2f items/f %7.1f draws/f  %6.3f ms/f  %5.1f%%  (%.3f ms per item)\n", c->kind, c->w, c->h, c->nsub,
                (double)c->count / (double)(sFrames ? sFrames : 1), (double)c->draws / (double)(sFrames ? sFrames : 1),
                (double)c->ticks * ms / (double)(sFrames ? sFrames : 1), 100.0 * (double)c->ticks / (double)(sTotalTicks ? sTotalTicks : 1),
                (double)c->ticks * ms / (double)(c->count ? c->count : 1));
    }
}

/* the frame in slot `slot` has finished on the GPU: read its stamps */
void p4vk_prof_collect(int slot)
{
    Slot *s = &sSlot[slot];
    uint64_t t[PROF_MAXQ];
    uint32_t i;

    if (!p4vk_prof_on() || !s->armed) {
        return;
    }
    s->armed = 0;
    if (s->n < 2 || vkGetQueryPoolResults(P4V.dev, s->pool, 0, s->n, sizeof(uint64_t) * s->n, t, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT) != VK_SUCCESS) {
        return;
    }
    for (i = 1; i < s->n; i++) {
        const Meta *m = &s->meta[i];
        const uint64_t d = t[i] - t[i - 1];
        int k;

        for (k = 0; k < sNCl; k++) {
            if (sCl[k].kind == m->kind && sCl[k].w == m->w && sCl[k].h == m->h && sCl[k].nsub == m->nsub && sCl[k].id == m->id && sCl[k].fl == m->fl) {
                break;
            }
        }
        if (k == sNCl) {
            if (sNCl >= PROF_CLASSES) {
                continue;
            }
            memset(&sCl[sNCl], 0, sizeof sCl[sNCl]);
            sCl[sNCl].kind = m->kind;
            sCl[sNCl].w = m->w;
            sCl[sNCl].h = m->h;
            sCl[sNCl].nsub = m->nsub;
            sCl[sNCl].id = m->id;
            sCl[sNCl].fl = m->fl;
            sNCl++;
        }
        sCl[k].count++;
        sCl[k].draws += (uint64_t)m->draws;
        sCl[k].ticks += d;
        sTotalTicks += d;
    }
    sFrames++;
    if (sFrames % 600 == 0) {
        print_table();
    }
}

void p4vk_prof_shutdown(void)
{
    uint32_t i;

    if (sFrames > 0 && sFrames % 600 != 0) {
        print_table();
    }
    for (i = 0; i < P4VK_FRAMES; i++) {
        if (sSlot[i].pool != VK_NULL_HANDLE) {
            vkDestroyQueryPool(P4V.dev, sSlot[i].pool, NULL);
            sSlot[i].pool = VK_NULL_HANDLE;
        }
    }
}

