/* p4vk: the planner. p4vk_plan_flush takes the frame's command list (p4vk_ir.h), cuts it into render passes and transfers, decides each pass's attachment ops
 * and subpass layout with the rules of p4vk_passrules.h, then records everything into the frame's command buffer.
 *   - a pass is a run of draws and clears on one (colour, depth) pair; a transfer (upload, copy, blit, readback, image init) ends it
 *   - Rule C (Turnip LRZ): a depth-writing blended or partly masked draw after opaque 3D draws starts a new pass
 *   - leading clears fold into the loadOp; a clear after draws is an in-pass vkCmdClearAttachments
 *   - depth is not stored when nothing reads it later: a depth image no API call can read back, cleared in this frame, with no later pass that loads it, no later
 *     blit or copy from it and no later draw that samples it
 *   - a pass whose draws read the colour attachment (exact blend, DATE) gets two subpasses: the draws before the first such read run in a clean subpass 0, the
 *     rest in subpass 1 (colour GENERAL + input attachment, BY_REGION barriers between destination reads: T1) */
#include "p4vk_gl_int.h"
#include "p4vk_ir.h"

typedef struct Pass {
    size_t first, end; /* command range [first, end) */
    P4VkImg *c, *d;
    int loadC, loadD, storeD, nsub;
    size_t firstFetch; /* index of the first destination-reading draw, or (size_t)-1 */
    size_t bodyFrom;   /* first command after the leading clears */
    float cc[4], cd;
    int lrzSplit;
} Pass;

typedef struct Item {
    int isPass;
    size_t idx; /* pass index, or command index */
} Item;

static P4VkFold sFold;
static int sFoldValid;
static int sOpen;
static int sFrameEnd; /* the flush is the swap: nothing after it in this frame can read a depth image the list leaves */

void p4vk_pass_end(void)
{
    if (sOpen) {
        vkCmdEndRenderPass(p4vk_cur_cb());
        sOpen = 0;
    }
}

static void draw_facts(const P4VkDrawCmd *d, P4VkDrawFacts *df)
{
    memset(df, 0, sizeof *df);
    df->depthWrite = (uint8_t)d->key.dwrite;
    df->blend = (uint8_t)d->key.blend;
    df->colorMaskFull = d->key.cmask == 0xF;
    df->readsDest = (uint8_t)d->readsDest;
    df->opaque3d = (uint8_t)(d->key.dtest && d->key.dwrite && !d->key.blend && d->key.cmask == 0xF);
}

/* does this command read the depth image `im` (so a pass that wrote it must keep its contents)? */
static int cmd_reads_image(const P4VkCmd *c, const P4VkImg *im)
{
    int i;

    switch (c->kind) {
    case P4C_DRAW:
        for (i = 0; i < c->u.draw.nSamp; i++) {
            if (c->u.draw.samp[i].im == im) {
                return 1;
            }
        }
        return 0;
    case P4C_COPY: return c->u.copy.src == im;
    case P4C_BLIT: return c->u.blit.src == im;
    case P4C_READ: return c->u.read.src == im;
    default: return 0;
    }
}

/* ---- snapshot copies nobody reads ---- */
/* The game copies the pixels a destination-alpha draw covers into a snapshot texture before the draw (glCopyTexSubImage2D). A program that reads the colour attachment
 * itself (subpass 1) never looks at it, and every copy ends the render pass. A copy into a texture is dead when another copy into the same image (the game makes
 * one before each consumer) comes before any draw that reads the snapshot or any other command that touches the image; the last copy of a list stays (its
 * consumer may be recorded after a flush). */
static void elide_dead_copies(P4VkCmd *cmds, size_t n)
{
    P4VkImg *dst[8];
    size_t pend[8];
    int np = 0, k;
    size_t i;

    for (i = 0; i < n; i++) {
        P4VkCmd *c = &cmds[i];

        switch (c->kind) {
        case P4C_COPY:
            for (k = 0; k < np && dst[k] != c->u.copy.dst; k++) {
            }
            if (k == np) {
                if (np == 8) { /* table full: the oldest pending copy stays live */
                    memmove(dst, dst + 1, 7 * sizeof dst[0]);
                    memmove(pend, pend + 1, 7 * sizeof pend[0]);
                    np = 7;
                }
                k = np++;
            } else {
                const P4VkCopyCmd *o = &cmds[pend[k]].u.copy, *nw = &c->u.copy;

                if (o->level == nw->level && nw->dstX <= o->dstX && nw->dstY <= o->dstY && nw->dstX + nw->w >= o->dstX + o->w && nw->dstY + nw->h >= o->dstY + o->h) {
                    cmds[pend[k]].kind = P4C_NOP; /* the new copy covers every texel of the old one */
                    P4S.copiesElided++;
                }
            }
            dst[k] = c->u.copy.dst;
            pend[k] = i;
            break;
        case P4C_DRAW:
            if (c->u.draw.needsSnap) { /* a program that reads the snapshot: the texture it has bound is live */
                for (k = 0; k < np; k++) {
                    int j, hit = 0;

                    for (j = 0; j < c->u.draw.nSamp; j++) {
                        hit |= c->u.draw.samp[j].im == dst[k];
                    }
                    if (hit) {
                        dst[k] = dst[--np];
                        pend[k] = pend[np];
                        k--;
                    }
                }
            }
            break;
        case P4C_UPLOAD:
        case P4C_BLIT:
        case P4C_READ:
            np = 0; /* anything else that may touch an image: every pending copy is live */
            break;
        default: break;
        }
    }
}

/* ---- snapshot copies of disjoint draws, taken together ---- */
/* A run of (copy, draw that reads the snapshot) pairs, one per destination-alpha draw, every copy of the same target into the same snapshot texture: each copy ends the
 * render pass, and a tiler pays a full store and load of the tiles for it. The game copies exactly the rectangle its draw's triangles can reach (p4gl_date_rect.h: a draw
 * reads the snapshot at the window position of its own fragments, and writes nothing outside the rectangle), so when the next pair's rectangle is disjoint from every
 * rectangle of the pairs before it in the run, its copy sees the same pixels before the earlier draws as after them, and takes its place with the first copy:
 * copy1 draw1 copy2 draw2 ... becomes copy1 copy2 ... draw1 draw2 ..., one pass split for the run. Anything else between two pairs ends the run. */
static int copy_rect_hit(const P4VkCopyCmd *a, const P4VkCopyCmd *b)
{
    return a->dstX < b->dstX + b->w && b->dstX < a->dstX + a->w && a->dstY < b->dstY + b->h && b->dstY < a->dstY + a->h;
}

static void hoist_snapshot_copies(P4VkCmd *cmds, size_t n)
{
    size_t i = 0;

    while (i < n) {
        size_t pos[64];
        int k = 0, ok = 1, a, b;

        if (cmds[i].kind != P4C_COPY || cmds[i].u.copy.srcX != cmds[i].u.copy.dstX || cmds[i].u.copy.srcY != cmds[i].u.copy.dstY || cmds[i].u.copy.level != 0) {
            i++;
            continue;
        }
        {   /* collect the run starting at i */
            size_t j = i;
            const P4VkCopyCmd first = cmds[i].u.copy;

            while (k < 32 && ok) {
                size_t jc = j, jd;
                const P4VkCopyCmd *cp;

                while (jc < n && cmds[jc].kind == P4C_NOP) {
                    jc++;
                }
                if (jc >= n || cmds[jc].kind != P4C_COPY) {
                    break;
                }
                cp = &cmds[jc].u.copy;
                if (cp->src != first.src || cp->dst != first.dst || cp->level != 0 || cp->srcX != cp->dstX || cp->srcY != cp->dstY) {
                    break;
                }
                for (a = 0; a < k; a++) {
                    if (copy_rect_hit(&cmds[pos[2 * a]].u.copy, cp)) {
                        ok = 0;
                    }
                }
                if (!ok) {
                    break;
                }
                jd = jc + 1;
                while (jd < n && cmds[jd].kind == P4C_NOP) {
                    jd++;
                }
                if (jd >= n || cmds[jd].kind != P4C_DRAW || !cmds[jd].u.draw.needsSnap || cmds[jd].u.draw.c != first.src) {
                    break;
                }
                b = 0;
                for (a = 0; a < cmds[jd].u.draw.nSamp; a++) {
                    b |= cmds[jd].u.draw.samp[a].im == first.dst;
                }
                if (!b) {
                    break;
                }
                pos[2 * k] = jc;
                pos[2 * k + 1] = jd;
                k++;
                j = jd + 1;
            }
        }
        if (k >= 2) {
            P4VkCmd tmp[64];

            for (a = 0; a < k; a++) {
                tmp[a] = cmds[pos[2 * a]];         /* the copies, in order */
                tmp[k + a] = cmds[pos[2 * a + 1]]; /* then the draws */
            }
            for (a = 0; a < 2 * k; a++) {
                cmds[pos[a]] = tmp[a];
            }
            P4S.copyRuns++;
            P4S.copyRunPairs += (uint64_t)k;
            i = pos[2 * k - 1] + 1;
        } else {
            i++;
        }
    }
}

/* does a command of [from, to) use image `im` (as a target or a sampled texture)? */
static int range_uses_image(const P4VkCmd *cmds, size_t from, size_t to, const P4VkImg *im)
{
    size_t m;
    int k;

    for (m = from; m < to; m++) {
        const P4VkCmd *c = &cmds[m];

        if (c->kind == P4C_DRAW) {
            if (c->u.draw.c == im || c->u.draw.d == im) {
                return 1;
            }
            for (k = 0; k < c->u.draw.nSamp; k++) {
                if (c->u.draw.samp[k].im == im) {
                    return 1;
                }
            }
        } else if (c->kind == P4C_CLEAR && (c->u.clear.c == im || c->u.clear.d == im)) {
            return 1;
        }
    }
    return 0;
}

static int hoistable(const P4VkCmd *cmds, size_t passFirst, size_t at, const P4VkCmd *c)
{
    const P4VkImg *im = c->kind == P4C_INIT ? c->u.init : c->u.up.im;

    return !range_uses_image(cmds, passFirst, at, im);
}

/* ---- cutting the list into passes ---- */
static size_t build(const P4VkCmd *cmds, size_t n, Pass **passes, Item **items, size_t *nItems)
{
    static Pass *sPs;
    static Item *sIt;
    static size_t sCap;
    Pass *ps;
    Item *it;
    size_t np = 0, ni = 0, i;
    P4VkPassFacts facts;
    int open = 0;

    if (sCap < n + 1) { /* the arrays live across frames: no allocation on the steady-state path */
        sCap = (n + 1) * 2;
        sPs = (Pass *)realloc(sPs, sCap * sizeof *sPs);
        sIt = (Item *)realloc(sIt, sCap * sizeof *sIt);
    }
    ps = sPs;
    it = sIt;
    memset(ps, 0, (n + 1) * sizeof *ps);
    memset(it, 0, (n + 1) * sizeof *it);
    memset(&facts, 0, sizeof facts);
    for (i = 0; i < n; i++) {
        const P4VkCmd *c = &cmds[i];

        if (c->kind == P4C_NOP) {
            continue;
        }
        if (c->kind == P4C_DRAW || c->kind == P4C_CLEAR) {
            P4VkImg *pc = c->kind == P4C_DRAW ? c->u.draw.c : c->u.clear.c, *pd = c->kind == P4C_DRAW ? c->u.draw.d : c->u.clear.d;
            int lrz = 0;

            if (open && c->kind == P4C_DRAW) {
                P4VkDrawFacts df;

                draw_facts(&c->u.draw, &df);
                lrz = ps[np - 1].c == pc && ps[np - 1].d == pd && p4vk_rule_split_before_draw(&facts, &df, &P4V.rules);
            }
            if (open && c->kind == P4C_CLEAR && c->u.clear.doDepth && P4V.rules.lrzGuard && facts.draws > 0 && ps[np - 1].c == pc && ps[np - 1].d == pd) {
                lrz = 1; /* a depth clear after draws: vkCmdClearAttachments would end Turnip's LRZ for the rest of the pass, a new pass folds it into its loadOp (and the old one need not store depth) */
            }
            if (!open || ps[np - 1].c != pc || ps[np - 1].d != pd || lrz) {
                Pass *p = &ps[np];

                p->first = i;
                p->c = pc;
                p->d = pd;
                p->firstFetch = (size_t)-1;
                p->lrzSplit = lrz;
                it[ni].isPass = 1;
                it[ni++].idx = np++;
                open = 1;
                memset(&facts, 0, sizeof facts);
            }
            ps[np - 1].end = i + 1;
            if (c->kind == P4C_DRAW) {
                P4VkDrawFacts df;

                draw_facts(&c->u.draw, &df);
                facts.draws++;
                facts.opaque3d += df.opaque3d;
                facts.depthWriters += df.depthWrite;
                facts.readDestDraws += df.readsDest;
                if (df.readsDest && ps[np - 1].firstFetch == (size_t)-1) {
                    ps[np - 1].firstFetch = i;
                }
            }
        } else {
            if (open && (c->kind == P4C_INIT || c->kind == P4C_UPLOAD) && hoistable(cmds, ps[np - 1].first, i, c)) {
                /* a texture made or filled in the middle of a pass that has not touched it: done before the pass instead, which stays one pass (a split
                 * here is a render-target store and load: megabytes of DRAM traffic on a tiler) */
                it[ni] = it[ni - 1];
                it[ni - 1].isPass = 0;
                it[ni - 1].idx = i;
                ni++;
                P4S.hoisted++;
                continue;
            }
            open = 0;
            it[ni].isPass = 0;
            it[ni++].idx = i;
        }
    }
    *passes = ps;
    *items = it;
    *nItems = ni;
    return np;
}

/* ---- attachment ops, subpass layout ---- */
static int pass_reads_image(const P4VkCmd *cmds, const Pass *q, const P4VkImg *im)
{
    size_t m;

    for (m = q->bodyFrom; m < q->end; m++) {
        if (cmd_reads_image(&cmds[m], im)) {
            return 1;
        }
    }
    return 0;
}

static void decide(const P4VkCmd *cmds, Pass *ps, size_t np, const Item *it, size_t ni)
{
    size_t k, j, m;

    for (k = 0; k < np; k++) { /* load ops and layout */
        Pass *p = &ps[k];
        size_t i = p->first;
        int fullClearC = 0, fullClearD = 0;

        while (i < p->end && cmds[i].kind == P4C_CLEAR) { /* leading clears fold into the load ops */
            const P4VkClearCmd *cl = &cmds[i].u.clear;

            if (cl->doColor) {
                fullClearC = 1;
                memcpy(p->cc, cl->color, 16);
            }
            if (cl->doDepth && p->d != NULL) {
                fullClearD = 1;
                p->cd = cl->depth;
            }
            i++;
        }
        p->bodyFrom = i;
        p->loadC = p4vk_rule_load_op(fullClearC, 0) == P4VK_LOAD_CLEAR;
        p->loadD = p4vk_rule_load_op(fullClearD, 0) == P4VK_LOAD_CLEAR;
        p->nsub = 1;
        if (p->d != NULL && !p->loadD) { /* a colour-only pass (no draw tests or writes depth, no depth clear): no depth attachment, so no depth load or store and half the tile bins on a tiler */
            int usesDepth = 0;

            for (m = p->bodyFrom; m < p->end && !usesDepth; m++) {
                usesDepth = (cmds[m].kind == P4C_DRAW && (cmds[m].u.draw.key.dtest || cmds[m].u.draw.key.dwrite)) || (cmds[m].kind == P4C_CLEAR && cmds[m].u.clear.doDepth);
            }
            if (!usesDepth) {
                p->d = NULL;
                P4S.colourOnly++;
            }
        }
        for (m = p->bodyFrom; m < p->end; m++) {
            if (cmds[m].kind == P4C_DRAW) {
                P4VkDrawFacts df;
                P4VkPassFacts pf;

                draw_facts(&cmds[m].u.draw, &df);
                memset(&pf, 0, sizeof pf);
                if (p4vk_rule_two_subpass(&pf, &df, &P4V.rules)) {
                    p->nsub = 2;
                    break;
                }
            }
        }
        if (p->d != NULL && p->loadD) {
            p->d->clearFrame = P4S.frames + 1;
        }
    }
    for (k = 0; k < np; k++) { /* depth store: only when something can still read it */
        Pass *p = &ps[k];

        p->storeD = 1;
        if (sFrameEnd && p->d != NULL && p->d->transient && p->d->clearFrame == P4S.frames + 1) {
            int readLater = 0;

            for (j = 0; j < ni && !(it[j].isPass && it[j].idx == k); j++) {
            }
            for (j++; j < ni && !readLater; j++) {
                if (it[j].isPass) {
                    const Pass *q = &ps[it[j].idx];

                    readLater = (q->d == p->d && !q->loadD) || pass_reads_image(cmds, q, p->d);
                } else {
                    readLater = cmd_reads_image(&cmds[it[j].idx], p->d);
                }
            }
            p->storeD = p4vk_rule_store_op(readLater, 0);
            if (!p->storeD) {
                P4S.depthStoreSkipped++;
            }
        }
    }
}

/* ---- recording: transfers ---- */
static void record_transfer(const P4VkCmd *c)
{
    VkCommandBuffer cb;

    p4vk_cb_begin();
    cb = p4vk_cur_cb();
    switch (c->kind) {
    case P4C_INIT:
        p4vk_img_barrier(c->u.init, VK_IMAGE_LAYOUT_UNDEFINED, p4vk_rest_layout(c->u.init), 0, c->u.init->levels);
        break;
    case P4C_UPLOAD: {
        const P4VkUploadCmd *u = &c->u.up;
        VkBufferImageCopy bc;

        p4vk_img_barrier(u->im, p4vk_rest_layout(u->im), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, u->level, 1);
        memset(&bc, 0, sizeof bc);
        bc.bufferOffset = u->off;
        bc.imageSubresource.aspectMask = u->im->aspect;
        bc.imageSubresource.mipLevel = u->level;
        bc.imageSubresource.layerCount = 1;
        bc.imageOffset.x = u->x;
        bc.imageOffset.y = u->y;
        bc.imageExtent.width = u->w;
        bc.imageExtent.height = u->h;
        bc.imageExtent.depth = 1;
        vkCmdCopyBufferToImage(cb, u->buf, u->im->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bc);
        p4vk_img_barrier(u->im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, p4vk_rest_layout(u->im), u->level, 1);
        break;
    }
    case P4C_COPY: {
        const P4VkCopyCmd *k = &c->u.copy;
        VkImageCopy cp;

        p4vk_img_barrier(k->src, p4vk_rest_layout(k->src), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 0, 1);
        p4vk_img_barrier(k->dst, p4vk_rest_layout(k->dst), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, (uint32_t)k->level, 1);
        memset(&cp, 0, sizeof cp);
        cp.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        cp.srcSubresource.layerCount = 1;
        cp.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        cp.dstSubresource.mipLevel = (uint32_t)k->level;
        cp.dstSubresource.layerCount = 1;
        cp.srcOffset.x = k->srcX;
        cp.srcOffset.y = k->srcY;
        cp.dstOffset.x = k->dstX;
        cp.dstOffset.y = k->dstY;
        cp.extent.width = (uint32_t)k->w;
        cp.extent.height = (uint32_t)k->h;
        cp.extent.depth = 1;
        vkCmdCopyImage(cb, k->src->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, k->dst->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &cp);
        p4vk_img_barrier(k->src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, p4vk_rest_layout(k->src), 0, 1);
        p4vk_img_barrier(k->dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, p4vk_rest_layout(k->dst), (uint32_t)k->level, 1);
        break;
    }
    case P4C_BLIT: {
        const P4VkBlitCmd *b = &c->u.blit;
        VkImageBlit bl;

        p4vk_img_barrier(b->src, p4vk_rest_layout(b->src), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 0, 1);
        p4vk_img_barrier(b->dst, p4vk_rest_layout(b->dst), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, 1);
        memset(&bl, 0, sizeof bl);
        bl.srcSubresource.aspectMask = b->src->aspect;
        bl.srcSubresource.layerCount = 1;
        bl.dstSubresource.aspectMask = b->dst->aspect;
        bl.dstSubresource.layerCount = 1;
        bl.srcOffsets[0].x = b->s[0];
        bl.srcOffsets[0].y = b->s[1];
        bl.srcOffsets[1].x = b->s[2];
        bl.srcOffsets[1].y = b->s[3];
        bl.srcOffsets[1].z = 1;
        bl.dstOffsets[0].x = b->d[0];
        bl.dstOffsets[0].y = b->d[1];
        bl.dstOffsets[1].x = b->d[2];
        bl.dstOffsets[1].y = b->d[3];
        bl.dstOffsets[1].z = 1;
        vkCmdBlitImage(cb, b->src->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, b->dst->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bl,
                       b->linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
        p4vk_img_barrier(b->src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, p4vk_rest_layout(b->src), 0, 1);
        p4vk_img_barrier(b->dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, p4vk_rest_layout(b->dst), 0, 1);
        break;
    }
    case P4C_READ: {
        const P4VkReadCmd *r = &c->u.read;
        VkBufferImageCopy bc;

        p4vk_img_barrier(r->src, p4vk_rest_layout(r->src), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 0, 1);
        memset(&bc, 0, sizeof bc);
        bc.bufferOffset = r->off;
        bc.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        bc.imageSubresource.layerCount = 1;
        bc.imageOffset.x = r->x;
        bc.imageOffset.y = r->y;
        bc.imageExtent.width = (uint32_t)r->w;
        bc.imageExtent.height = (uint32_t)r->h;
        bc.imageExtent.depth = 1;
        vkCmdCopyImageToBuffer(cb, r->src->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, P4V.readback.buf, 1, &bc);
        p4vk_img_barrier(r->src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, p4vk_rest_layout(r->src), 0, 1);
        break;
    }
    default: break;
    }
}

/* ---- recording: a run of image creations and uploads: one barrier in, the copies, one barrier out (no ALL_COMMANDS: a tiler need not drain) ---- */
static void record_upload_batch(const P4VkCmd *cmds, const Item *it, size_t a, size_t b)
{
    static VkImageMemoryBarrier *sBar;
    static P4VkImg **sIms;
    static size_t sCapBar;
    VkCommandBuffer cb;
    size_t i, nb = 0;
    int k;

    p4vk_cb_begin();
    p4vk_pass_end();
    cb = p4vk_cur_cb();
    if (sCapBar < b - a + 1) {
        sCapBar = (b - a + 1) * 2;
        sBar = (VkImageMemoryBarrier *)realloc(sBar, sCapBar * sizeof *sBar);
        sIms = (P4VkImg **)realloc(sIms, sCapBar * sizeof *sIms);
    }
    for (i = a; i < b; i++) { /* the images of the run, once each: made (UNDEFINED) or at rest */
        const P4VkCmd *c = &cmds[it[i].idx];
        P4VkImg *im = c->kind == P4C_INIT ? c->u.init : c->u.up.im;
        VkImageMemoryBarrier *bar;

        for (k = 0; k < (int)nb && sIms[k] != im; k++) {
        }
        if (k < (int)nb) {
            if (c->kind == P4C_INIT) {
                sBar[k].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED; /* made in this run after being used: cannot happen, but never read stale texels */
            }
            continue;
        }
        sIms[nb] = im;
        bar = &sBar[nb++];
        memset(bar, 0, sizeof *bar);
        bar->sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        bar->oldLayout = c->kind == P4C_INIT ? VK_IMAGE_LAYOUT_UNDEFINED : p4vk_rest_layout(im);
        bar->newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        bar->srcAccessMask = c->kind == P4C_INIT ? 0 : VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        bar->dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        bar->srcQueueFamilyIndex = bar->dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        bar->image = im->image;
        bar->subresourceRange.aspectMask = im->aspect;
        bar->subresourceRange.levelCount = im->levels;
        bar->subresourceRange.layerCount = 1;
    }
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                 VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, (uint32_t)nb, sBar);
    for (i = a; i < b; i++) {
        const P4VkCmd *c = &cmds[it[i].idx];

        if (c->kind == P4C_UPLOAD) {
            const P4VkUploadCmd *u = &c->u.up;
            VkBufferImageCopy bc;

            memset(&bc, 0, sizeof bc);
            bc.bufferOffset = u->off;
            bc.imageSubresource.aspectMask = u->im->aspect;
            bc.imageSubresource.mipLevel = u->level;
            bc.imageSubresource.layerCount = 1;
            bc.imageOffset.x = u->x;
            bc.imageOffset.y = u->y;
            bc.imageExtent.width = u->w;
            bc.imageExtent.height = u->h;
            bc.imageExtent.depth = 1;
            vkCmdCopyBufferToImage(cb, u->buf, u->im->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bc);
        }
    }
    for (k = 0; k < (int)nb; k++) {
        sBar[k].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        sBar[k].newLayout = p4vk_rest_layout(sIms[k]);
        sBar[k].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        sBar[k].dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                                VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT |
                                VK_ACCESS_TRANSFER_WRITE_BIT;
    }
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                             VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0, 0, NULL, 0, NULL, (uint32_t)nb, sBar);
}

/* ---- recording: passes ---- */
typedef struct RecState {
    VkPipeline bound;
    int vp[4];
    float bc[4];
    int vpSet;
    int noDepth;
    int pend; /* colour channels written since the last destination-read barrier of subpass 1 */
    P4VkPipeKey key;
    int haveKey;
    VkBuffer vb[P4VK_MAX_ATTRIBS];
    VkDeviceSize vo[P4VK_MAX_ATTRIBS];
    int nvb;
    VkBuffer ib; /* what the last draw left bound: a call is made only for what changes (every Vulkan call costs driver time, 400 draws a frame) */
    VkDeviceSize ioff;
    VkIndexType itype;
    VkDescriptorSet set0;
    uint32_t dyn[2];
    int nPush;
    uint32_t pushBind[P4VK_MAX_SAMP];
    VkSampler pushSamp[P4VK_MAX_SAMP];
    VkImageView pushView[P4VK_MAX_SAMP];
    VkImageLayout pushLayout[P4VK_MAX_SAMP];
} RecState;

static void record_draw(VkCommandBuffer cb, const P4VkDrawCmd *d, int nsub, int subpass, RecState *rs, int firstInSubpass1, VkDescriptorSet set0)
{
    P4VkPipeKey k = d->key;
    VkPipeline pipe;
    VkWriteDescriptorSet wr[P4VK_MAX_SAMP];
    VkDescriptorImageInfo ii[P4VK_MAX_SAMP];
    int i;

    k.nsub = nsub;
    k.subpass = subpass;
    k.roaa = 0;
    if (rs->noDepth) { /* the pass has no depth attachment */
        k.df = (int)VK_FORMAT_UNDEFINED;
        k.dtest = k.dwrite = 0;
        k.dfunc = (int)VK_COMPARE_OP_ALWAYS;
    }
    if (rs->haveKey && rs->bound != VK_NULL_HANDLE && !memcmp(&rs->key, &k, sizeof k)) {
        pipe = rs->bound; /* the same state as the draw before: no lookup */
    } else {
        pipe = p4vk_pipe_get(&k);
        rs->key = k;
        rs->haveKey = 1;
    }
    if (pipe != rs->bound) {
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
        rs->bound = pipe;
    }
    if (!rs->vpSet || memcmp(rs->vp, d->vp, sizeof rs->vp) != 0 || memcmp(rs->bc, d->blendConst, sizeof rs->bc) != 0) {
        VkViewport vp;
        VkRect2D sc;

        if (d->vp[2] <= 0 || d->vp[3] <= 0) { /* no viewport yet: the GL default is the whole drawable */
            vp.x = vp.y = 0.0f;
            vp.width = (float)d->c->w;
            vp.height = (float)d->c->h;
        } else {
            vp.x = (float)d->vp[0];
            vp.y = (float)d->vp[1];
            vp.width = (float)d->vp[2];
            vp.height = (float)d->vp[3];
        }
        vp.minDepth = 0.0f;
        vp.maxDepth = 1.0f;
        sc.offset.x = sc.offset.y = 0;
        sc.extent.width = d->c->w;
        sc.extent.height = d->c->h;
        vkCmdSetViewport(cb, 0, 1, &vp);
        vkCmdSetScissor(cb, 0, 1, &sc);
        vkCmdSetBlendConstants(cb, d->blendConst);
        memcpy(rs->vp, d->vp, sizeof rs->vp);
        memcpy(rs->bc, d->blendConst, sizeof rs->bc);
        rs->vpSet = 1;
    }
    if (rs->set0 != set0 || rs->dyn[0] != d->dynOff[0] || rs->dyn[1] != d->dynOff[1]) {
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, P4V.pl, 0, 1, &set0, 2, d->dynOff); /* the uniform block and the bone palette: two offsets */
        rs->set0 = set0;
        rs->dyn[0] = d->dynOff[0];
        rs->dyn[1] = d->dynOff[1];
    }
    if (d->nSamp > 0) {
        int same = rs->nPush == d->nSamp;

        for (i = 0; same && i < d->nSamp; i++) {
            same = rs->pushBind[i] == d->samp[i].binding && rs->pushSamp[i] == d->samp[i].sampler && rs->pushView[i] == d->samp[i].view && rs->pushLayout[i] == d->samp[i].layout;
        }
        if (!same) {
            for (i = 0; i < d->nSamp; i++) {
                rs->pushBind[i] = d->samp[i].binding;
                rs->pushSamp[i] = d->samp[i].sampler;
                rs->pushView[i] = d->samp[i].view;
                rs->pushLayout[i] = d->samp[i].layout;
            }
            rs->nPush = d->nSamp;
            memset(wr, 0, sizeof wr);
            for (i = 0; i < d->nSamp; i++) {
                memset(&ii[i], 0, sizeof ii[i]);
                ii[i].sampler = d->samp[i].sampler;
                ii[i].imageView = d->samp[i].view;
                ii[i].imageLayout = d->samp[i].layout;
                wr[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                wr[i].dstBinding = d->samp[i].binding;
                wr[i].descriptorCount = 1;
                wr[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                wr[i].pImageInfo = &ii[i];
            }
            p4vk_cmdPushDescriptorSet(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, P4V.pl, 1, (uint32_t)d->nSamp, wr);
        }
    }
    if (rs->nvb != k.nattr || memcmp(rs->vb, d->vbuf, (size_t)k.nattr * sizeof d->vbuf[0]) != 0 || memcmp(rs->vo, d->voff, (size_t)k.nattr * sizeof d->voff[0]) != 0) {
        vkCmdBindVertexBuffers(cb, 0, (uint32_t)k.nattr, d->vbuf, d->voff); /* one call, and none when they are the last draw's */
        memcpy(rs->vb, d->vbuf, (size_t)k.nattr * sizeof d->vbuf[0]);
        memcpy(rs->vo, d->voff, (size_t)k.nattr * sizeof d->voff[0]);
        rs->nvb = k.nattr;
    }
    if (firstInSubpass1) {
        rs->pend = 0;
    }
    if (d->readsDest && !firstInSubpass1 && (d->alphaOnly ? (rs->pend & 8) : (rs->pend & 15)) != 0) { /* T1: this read must see the draws before it, per pixel (the first read of subpass 1 is covered by the 0 -> 1 dependency) */
        VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};

        mb.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        mb.dstAccessMask = VK_ACCESS_INPUT_ATTACHMENT_READ_BIT;
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_DEPENDENCY_BY_REGION_BIT, 1, &mb, 0, NULL, 0, NULL);
    }
    if (d->readsDest && !firstInSubpass1 && (d->alphaOnly ? (rs->pend & 8) : (rs->pend & 15)) == 0) {
        P4S.barriersSkipped++;
    }
    if (d->readsDest && (d->alphaOnly ? (rs->pend & 8) : (rs->pend & 15)) != 0) {
        rs->pend = 0;
    }
    rs->pend |= k.cmask; /* what this draw writes of the colour attachment, for the next destination read */
    if (d->useIdx) {
        if (rs->ib != d->ibuf || rs->ioff != d->ioff || rs->itype != d->itype) {
            vkCmdBindIndexBuffer(cb, d->ibuf, d->ioff, d->itype);
            rs->ib = d->ibuf;
            rs->ioff = d->ioff;
            rs->itype = d->itype;
        }
        vkCmdDrawIndexed(cb, (uint32_t)d->nIdx, (uint32_t)d->instances, 0, 0, 0);
    } else {
        vkCmdDraw(cb, (uint32_t)d->count, (uint32_t)d->instances, (uint32_t)d->first, 0);
    }
}

/* The number of draws from which a pass is rendered without tiles (see p4vk_rp_get): 16 on a Qualcomm GPU, none elsewhere; P4PC_VK_SYSDRAWS=<n> chooses, 0 never. */
static int untiled_draws(void)
{
    static int v = -1;

    if (v < 0) {
        const char *e = getenv("P4PC_VK_SYSDRAWS");

        v = e != NULL ? atoi(e) : (P4V.rules.lrzGuard ? 16 : 0);
    }
    return v;
}

static void record_pass(const P4VkCmd *cmds, const Pass *p)
{
    VkCommandBuffer cb;
    VkClearValue cv[2];
    VkRenderPassBeginInfo bi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    const VkFormat df = p->d != NULL ? p->d->fmt : VK_FORMAT_UNDEFINED;
    VkRenderPass rp, rp0;
    RecState rs;
    VkDescriptorSet set0;
    int subpass = 0, firstThisSub = 0, untiled = 0, untiledBarrier = 0;
    size_t i;

    if (untiled_draws() > 0) {
        int draws = 0;

        for (i = p->bodyFrom; i < p->end; i++) {
            draws += cmds[i].kind == P4C_DRAW;
        }
        untiled = untiledBarrier = draws >= untiled_draws();
    }
    p4vk_cb_begin();
    cb = p4vk_cur_cb();
    memset(cv, 0, sizeof cv);
    memcpy(cv[0].color.float32, p->cc, 16);
    cv[1].depthStencil.depth = p->loadD ? p->cd : 1.0f;
    rp = p4vk_rp_get(p->c->fmt, df, p->nsub, untiled ? 2 : 0, p->loadC, p->loadD, p->storeD);
    rp0 = p4vk_rp_get(p->c->fmt, df, p->nsub, 0, 0, 0, 1);
    bi.renderPass = rp;
    bi.framebuffer = p4vk_fb_get(p->c, p->d, p->nsub, rp0);
    bi.renderArea.extent.width = p->c->w;
    bi.renderArea.extent.height = p->c->h;
    bi.clearValueCount = p->d != NULL ? 2 : 1;
    bi.pClearValues = cv;
    vkCmdBeginRenderPass(cb, &bi, VK_SUBPASS_CONTENTS_INLINE);
    sOpen = 1;
    if (p4vk_prof_draws()) {
        p4vk_prof_draw(cb, 0, 0x80u, p->c->w, p->c->h, 0); /* the pass begin: its tile loads end here */
    }
    set0 = VK_NULL_HANDLE; /* made at the first draw of the exactness core's layout */
    memset(&rs, 0, sizeof rs);
    rs.noDepth = p->d == NULL;
    P4S.passes++;
    if (p->nsub == 2) {
        P4S.passesTwo++;
    }
    for (i = p->bodyFrom; i < p->end; i++) {
        const P4VkCmd *c = &cmds[i];

        if (c->kind == P4C_DRAW) {
            if (p->nsub == 2 && subpass == 0 && i >= p->firstFetch) {
                vkCmdNextSubpass(cb, VK_SUBPASS_CONTENTS_INLINE);
                subpass = 1;
                firstThisSub = 1;
                rs.bound = VK_NULL_HANDLE;
            }
            if (set0 == VK_NULL_HANDLE) {
                set0 = p4vk_set0_get(p->c);
            }
            if (untiledBarrier && subpass == p->nsub - 1) {
                vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL, 0, NULL);
                untiledBarrier = 0;
            }
            record_draw(cb, &c->u.draw, p->nsub, subpass, &rs, firstThisSub, set0);
            if (p4vk_prof_draws()) {
                const P4VkDrawCmd *dd = &c->u.draw;
                const uint32_t fl = (dd->key.blend ? 1u : 0u) | (dd->readsDest ? 2u : 0u) | (dd->needsSnap ? 4u : 0u) | (dd->key.dtest ? 8u : 0u) | (dd->key.dwrite ? 16u : 0u) | (subpass ? 32u : 0u);

                p4vk_prof_draw(cb, dd->progKey, fl, p->c->w, p->c->h, dd->count);
            }
            firstThisSub = 0;
        } else if (c->kind == P4C_CLEAR) { /* a clear after draws: inside the pass */
            VkClearAttachment ca[2];
            VkClearRect cr;
            int n = 0;

            memset(ca, 0, sizeof ca);
            cr.baseArrayLayer = 0;
            cr.layerCount = 1;
            cr.rect.offset.x = cr.rect.offset.y = 0;
            cr.rect.extent.width = p->c->w;
            cr.rect.extent.height = p->c->h;
            if (c->u.clear.doColor) {
                ca[n].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                memcpy(ca[n].clearValue.color.float32, c->u.clear.color, 16);
                n++;
            }
            if (c->u.clear.doDepth) {
                ca[n].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
                ca[n].clearValue.depthStencil.depth = c->u.clear.depth;
                n++;
            }
            if (n > 0) {
                vkCmdClearAttachments(cb, (uint32_t)n, ca, 1, &cr);
            }
        }
    }
    vkCmdEndRenderPass(cb);
    sOpen = 0;
}

/* ---- the present blit folded into the swap ----
 * The game ends a frame with a clear of the default framebuffer (the bars around the picture) and one glBlitFramebuffer of its picture into it, then swaps. The default
 * framebuffer is then drawn into the window's image again by the present pass. When these two commands are the only ones that touch the default framebuffer in the list
 * and the blit is the list's last command, the blit and the clear are dropped and the present pass draws the blit's rectangle of the picture itself (clearing the bars
 * with its loadOp): one window-sized pass instead of a clear pass, a blit and a present pass (on a tiler each of them stores the whole window). The default
 * framebuffer's image keeps its old contents: the game redraws it in full each frame. A list that does anything else with it (a draw after the blit, an overlay, a
 * readback of the window) is recorded as before. */
static int cmd_touches(const P4VkCmd *c, const P4VkImg *im)
{
    int i;

    switch (c->kind) {
    case P4C_DRAW:
        if (c->u.draw.c == im || c->u.draw.d == im) {
            return 1;
        }
        for (i = 0; i < c->u.draw.nSamp; i++) {
            if (c->u.draw.samp[i].im == im) {
                return 1;
            }
        }
        return 0;
    case P4C_CLEAR: return c->u.clear.c == im || c->u.clear.d == im;
    case P4C_INIT: return c->u.init == im;
    case P4C_UPLOAD: return c->u.up.im == im;
    case P4C_COPY: return c->u.copy.src == im || c->u.copy.dst == im;
    case P4C_BLIT: return c->u.blit.src == im || c->u.blit.dst == im;
    case P4C_READ: return c->u.read.src == im;
    default: return 0;
    }
}

static void fold_present(P4VkCmd *cmds, size_t n)
{
    P4VkImg *const w = P4G_fb0c;
    size_t b = n, i;
    const P4VkBlitCmd *bl;
    float color[4] = {0, 0, 0, 1};
    int clears = 0, covers;
    size_t ci[8];

    if (w == NULL || !p4vk_swapchain_fold_ok()) {
        return;
    }
    while (n > 0 && cmds[n - 1].kind == P4C_NOP) {
        n--;
    }
    if (n == 0 || cmds[n - 1].kind != P4C_BLIT || cmds[n - 1].u.blit.dst != w) {
        return;
    }
    b = n - 1;
    bl = &cmds[b].u.blit;
    if (bl->src == w || bl->src->isDepth || bl->src->w == 0 || bl->src->h == 0 || (int)w->w != P4G_fb0W || (int)w->h != P4G_fb0H) {
        return;
    }
    if (bl->d[0] < 0 || bl->d[1] < 0 || bl->d[0] >= bl->d[2] || bl->d[1] >= bl->d[3] || bl->d[2] > (int)w->w || bl->d[3] > (int)w->h ||
        bl->s[0] < 0 || bl->s[1] < 0 || bl->s[0] >= bl->s[2] || bl->s[1] >= bl->s[3] || bl->s[2] > (int)bl->src->w || bl->s[3] > (int)bl->src->h) {
        return;
    }
    for (i = 0; i < b; i++) {
        const P4VkCmd *c = &cmds[i];

        if (!cmd_touches(c, w)) {
            continue;
        }
        if (c->kind != P4C_CLEAR || c->u.clear.c != w || !c->u.clear.doColor || clears == 8) {
            return;
        }
        ci[clears++] = i;
    }
    covers = bl->d[0] == 0 && bl->d[1] == 0 && bl->d[2] == (int)w->w && bl->d[3] == (int)w->h;
    if (clears > 0) {
        memcpy(color, cmds[ci[clears - 1]].u.clear.color, sizeof color);
    } else if (!covers) {
        return; /* bars nobody cleared: the old contents show */
    }
    sFold.src = bl->src;
    memcpy(sFold.s, bl->s, sizeof sFold.s);
    memcpy(sFold.d, bl->d, sizeof sFold.d);
    sFold.ww = (int)w->w;
    sFold.wh = (int)w->h;
    sFold.linear = bl->linear;
    sFold.bars = !covers;
    memcpy(sFold.color, color, sizeof color);
    sFoldValid = 1;
    cmds[b].kind = P4C_NOP;
    for (i = 0; i < (size_t)clears; i++) {
        cmds[ci[i]].kind = P4C_NOP;
    }
    P4S.folds++;
}

int p4vk_plan_take_fold(P4VkFold *out)
{
    if (!sFoldValid) {
        return 0;
    }
    *out = sFold;
    sFoldValid = 0;
    return 1;
}

void p4vk_plan_flush(void)
{
    const size_t n = p4vk_ir_count();
    P4VkCmd *cmds = p4vk_ir_cmds();
    Pass *ps = NULL;
    Item *it = NULL;
    size_t np, ni = 0, k;
    uint64_t t0;

    if (n == 0) {
        return;
    }
    t0 = p4vk_now_ns();
    if (sFrameEnd) {
        fold_present(cmds, n);
    }
    if (getenv("P4VK_NOELIDE") == NULL) {
        elide_dead_copies(cmds, n);
    }
    if (getenv("P4VK_NOHOIST") == NULL) {
        hoist_snapshot_copies(cmds, n);
    }
    np = build(cmds, n, &ps, &it, &ni);
    decide(cmds, ps, np, it, ni);
    for (k = 0; k < ni; k++) {
        if (it[k].isPass) {
            const Pass *p = &ps[it[k].idx];

            if (p->lrzSplit) {
                p4vk_counters_pass(1);
            } else if (k > 0 && it[k - 1].isPass) {
                p4vk_counters_pass(0); /* target change: a split in the sense of the old counter */
            }
            if (p4vk_prof_on()) {
                p4vk_cb_begin();
                p4vk_prof_begin(p4vk_cur_cb());
            }
            record_pass(cmds, p);
            if (p4vk_prof_on()) {
                p4vk_prof_end(p4vk_cur_cb(), 'P', p->c->w, p->c->h, p->nsub, (int)(p->end - p->first));
            }
        } else if (cmds[it[k].idx].kind == P4C_INIT || cmds[it[k].idx].kind == P4C_UPLOAD) {
            size_t e = k + 1;

            while (e < ni && !it[e].isPass && (cmds[it[e].idx].kind == P4C_INIT || cmds[it[e].idx].kind == P4C_UPLOAD)) {
                e++;
            }
            if (p4vk_prof_on()) {
                p4vk_cb_begin();
                p4vk_prof_begin(p4vk_cur_cb());
            }
            record_upload_batch(cmds, it, k, e);
            if (p4vk_prof_on()) {
                p4vk_prof_end(p4vk_cur_cb(), 'U', 0, 0, 0, (int)(e - k));
            }
            k = e - 1;
        } else {
            if (p4vk_prof_on()) {
                p4vk_cb_begin();
                p4vk_prof_begin(p4vk_cur_cb());
            }
            record_transfer(&cmds[it[k].idx]);
            if (p4vk_prof_on()) {
                p4vk_prof_end(p4vk_cur_cb(), 'T', 0, 0, 0, 1);
            }
        }
    }
    p4vk_ir_reset();
    P4S.planNs += p4vk_now_ns() - t0;
}

void p4vk_plan_flush_frame_end(void)
{
    sFoldValid = 0;
    sFrameEnd = 1;
    p4vk_plan_flush();
    sFrameEnd = 0;
}
