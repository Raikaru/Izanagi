/* The started engine: ovdiff -X runs the retail engine start-up on the interpreter once, before any case, so a function under test sees the
 * module records, free lists, provider slots and error module a running game has (RwEngineInit / RwEngineOpen / RwEngineStart equivalents).
 * Included by ovdiff.c.
 *
 * Everything the boot builds lives outside the memory a case regenerates (the arena, its stack and its allocator pool): in the retail data
 * (module records, the engine block at 0x008873E8..) and in a boot heap of its own (BOOT_BASE..BOOT_END). Each function's child starts
 * from that state; the dirty-page tracker restores it between cases, so every case of every function sees the same started engine.
 * The boot allocator hands out zeroed memory in order and never frees (the engine's own free lists recycle).
 *
 * Only retail code runs while booting (the interpreter over the whole image): no native is involved, so the state is retail's. */

#define BOOT_BASE 0x01A00000u
#define BOOT_END  0x01BF0000u
#define BOOT_RES_ARENA 0x00080000u      /* the game passes 0x800000; the arena only has to exist */

static int g_boot_trace;

#include <dirent.h>

/* Retail code the interpreter must not run: the sky driver's device open (0x003fe700), start (0x003ff5b0) and 0x0040d110 set up the GS and the DMA channels;
 * memcpy, memset, sinf and cosf stay the port's (logged, as on the native side), see run_interp. */
static const uint32_t g_boot_hooked[] = { 0x003fe700u, 0x003ff5b0u, 0x0040d110u, 0x0043f810u, 0x0043f9c8u, 0x0044b7b0u, 0x0044b610u };
/* The addresses the RenderWare clean layer owns (the `// FUN_xxxxxxxx` markers of src/rwclean) that have a native in this build: a cold-start scenario's
 * native pass interprets the program and calls these as natives (g_hyb_active), so the clean code runs in the program's own boot with everything else retail. */
#define CLEAN_MAX 512
static uint32_t g_clean[CLEAN_MAX];
static unsigned g_nclean;
static int g_hyb_active;
static void load_clean_addrs(void) {
    char dir[700];
    const char *base = getenv("P4_MIPSDIFF_DIR") ? getenv("P4_MIPSDIFF_DIR") : "tools/mipsdiff";
    snprintf(dir, sizeof dir, "%s/../../src/rwclean", base);
    DIR *d = opendir(dir);
    struct dirent *e;
    g_nclean = 0;
    while (d && (e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (l < 3 || strcmp(e->d_name + l - 2, ".c")) continue;
        char path[900], line[512];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        FILE *f = fopen(path, "r");
        while (f && fgets(line, sizeof line, f)) {
            unsigned a;
            if (sscanf(line, "// FUN_%8x", &a) == 1 && find_native(a) && g_nclean < CLEAN_MAX && !(find_sig(a) && strchr(find_sig(a)->args, '?'))) g_clean[g_nclean++] = a;      /* an aggregate boundary (_rwerror's variadic call) stays retail */
        }
        if (f) fclose(f);
    }
    if (d) closedir(d);
}

static int boot_hook(R5900 *c, uint32_t t, void *user) {
    if (t == 0x003fe700u || t == 0x003ff5b0u || t == 0x0040d110u) { c->r[2] = 1; c->r[3] = 0; return 1; }
    return interp_hook(c, t, user);
}

/* One interpreted call over the whole image. The hook serves host words (the boot allocator callbacks). Returns the R5900 status. */
static int boot_call(const char *what, uint32_t entry, const uint32_t a[8], uint32_t *v0) {
    R5900 *c = calloc(1, sizeof *c);
    c->vf[0][3] = 0x3F800000u;
    for (int i = 0; i < 8; i++) c->r[4 + i] = (uint64_t)(int64_t)(int32_t)a[i];     /* the EE passes eight arguments in registers */
    c->r[29] = STACK_TOP;
    c->r[28] = 0x007690F0u;
    c->max_steps = 400000000ul;
    c->lo_pc = RAM_LO;
    c->hi_pc = RAM_HI;
    c->hook = boot_hook;
    static uint32_t hooked_buf[sizeof g_boot_hooked / sizeof g_boot_hooked[0] + CLEAN_MAX];
    c->hooked = g_boot_hooked;
    c->nhooked = sizeof g_boot_hooked / sizeof g_boot_hooked[0];
    if (g_hyb_active) {      /* the clean functions run as natives wherever the interpreted program calls them */
        memcpy(hooked_buf, g_boot_hooked, sizeof g_boot_hooked);
        memcpy(hooked_buf + c->nhooked, g_clean, g_nclean * sizeof g_clean[0]);
        c->hooked = hooked_buf;
        c->nhooked += g_nclean;
    }
    c->trace_calls = g_boot_trace;
    g_stub_seq = 0;
    g_why = NULL;
    vu_reset_host();
    vu_from_host(c);
    int rc = r5900_call(c, entry);
    if (v0) *v0 = (uint32_t)c->r[2];
    if (rc != R5900_OK)
        fprintf(stderr, "engine boot: %s (0x%08x) stopped: %s at pc 0x%08x word 0x%08x address 0x%08x (%s) after %lu steps; why: %s\n", what, entry, rc_name(rc), c->bad_pc ? c->bad_pc : c->pc_now,
                c->bad_word, c->fault_addr, c->fault_why ? c->fault_why : "-", c->steps, g_why ? g_why : "-");
    else if (g_boot_trace) fprintf(stderr, "engine boot: %s -> 0x%08x (%lu steps)\n", what, (uint32_t)c->r[2], c->steps);
    free(c);
    return rc;
}

static int engine_boot(void) {
    g_boot_trace = getenv("P4_ENGINE_TRACE") != NULL;
    g_pool = BOOT_BASE;
    g_pool_end = BOOT_END;
    g_pool_maxblock = BOOT_END - BOOT_BASE;
    uint32_t mf = pool_alloc(64);
    ov_install_slots((uint32_t *)GH(mf));
    uint32_t v0 = 0;
    uint32_t a[8] = { mf, 0, BOOT_RES_ARENA, 0, 0, 0, 0, 0 };
    int rc = boot_call("RwEngineInit", 0x003e8c60u, a, &v0);
    if (rc != R5900_OK) return 1;
    uint32_t op = pool_alloc(16);     /* the game's engine open parameters: one zero word */
    uint32_t b[8] = { op, 0, 0, 0, 0, 0, 0, 0 };
    rc = boot_call("RwEngineOpen", 0x003e8b10u, b, &v0);
    if (rc != R5900_OK) return 1;
    uint32_t z[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    rc = boot_call("RwEngineStart", 0x003e8a50u, z, &v0);
    g_pool_end = POOL_END;
    g_pool_maxblock = 0x20000;
    g_nlog = 0;
    if (rc != R5900_OK) return 1;
    if (g_boot_trace) fprintf(stderr, "engine boot: RwEngineInit returned %u, boot heap used 0x%x\n", v0, g_pool - BOOT_BASE);
    return 0;
}

/* ovdiff -X --probe <addr> [a0 a1 a2 a3] [--poke addr=w,w,..]...: a black-box look at one retail function on the started engine. The arguments are hex
 * words (the arena at 0x01C00000 is free scratch: --poke puts words there first); it prints the result registers, every guest word the call changed (the
 * boot heap and the engine block included) and, with P4_CALL_TRACE=1, the call tree. Recorded behaviour for clean-room code is read from here. */
static int engine_probe(int argc, char **argv) {
    size_t n = RAM_HI - RAM_LO;
    uint8_t *before = malloc(n);
    int rc = 0;
    if (getenv("P4_PROBE_NOBOOT")) {      /* a cold image: no engine start (the retail data as loaded; the boot allocator is there for calls that ask for memory) */
        g_pool = BOOT_BASE; g_pool_end = BOOT_END; g_pool_maxblock = BOOT_END - BOOT_BASE;
        ov_install_slots((uint32_t *)GH(pool_alloc(64)));
    } else if (engine_boot() != 0) return 2;
    g_boot_trace = getenv("P4_CALL_TRACE") != NULL;
    g_pool = BOOT_BASE + 0x100000u;      /* the heap's top half: the calls' own allocations, apart from the boot's */
    g_pool_end = BOOT_END;
    g_pool_maxblock = BOOT_END - g_pool;
    memcpy(before, GH(RAM_LO), n);
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--poke") && i + 1 < argc) {
            char *eq = strchr(argv[++i], '=');
            if (!eq) { fprintf(stderr, "probe: --poke addr=w,w,..\n"); return 2; }
            uint32_t at = (uint32_t)strtoul(argv[i], NULL, 16);
            for (char *p = eq + 1; *p; ) {
                *(uint32_t *)GH(at) = (uint32_t)strtoul(p, &p, 16);
                at += 4;
                if (*p == ',') p++;
            }
            memcpy(before, GH(RAM_LO), n);
        } else if (!strcmp(argv[i], "--fill") && i + 1 < argc) {      /* --fill addr=count,word (hex): count words from addr all set to word (a search for the global a function reads) */
            char *eq = strchr(argv[++i], '=');
            if (!eq) { fprintf(stderr, "probe: --fill addr=count,word\n"); return 2; }
            uint32_t at = (uint32_t)strtoul(argv[i], NULL, 16), cnt = (uint32_t)strtoul(eq + 1, &eq, 16), w = *eq == ',' ? (uint32_t)strtoul(eq + 1, NULL, 16) : 0;
            for (uint32_t k = 0; k < cnt; k++) *(uint32_t *)GH(at + 4 * k) = w;
            memcpy(before, GH(RAM_LO), n);
        } else if (!strcmp(argv[i], "--dump") && i + 1 < argc) {      /* --dump addr=count: the words now */
            char *eq = strchr(argv[++i], '=');
            uint32_t at = (uint32_t)strtoul(argv[i], NULL, 16), cnt = eq ? (uint32_t)strtoul(eq + 1, NULL, 0) : 8;
            for (uint32_t k = 0; k < cnt; k++) printf("%s[0x%08x] %08x\n", k ? "  " : "dump ", at + 4 * k, *(uint32_t *)GH(at + 4 * k));
        } else {       /* [--call] addr [a0 a1 a2 a3]: a call; the arguments end at the next option */
            if (!strcmp(argv[i], "--call")) i++;
            if (i >= argc) break;
            uint32_t addr = (uint32_t)strtoul(argv[i], NULL, 16), a[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
            for (unsigned na = 0; na < 8 && i + 1 < argc && argv[i + 1][0] != '-'; na++) a[na] = (uint32_t)strtoul(argv[++i], NULL, 16);
            uint32_t v0 = 0;
            rc = boot_call("probe", addr, a, &v0);
            printf("probe 0x%08x(%08x,%08x,%08x,%08x) rc=%d v0=0x%08x\n", addr, a[0], a[1], a[2], a[3], rc, v0);
            unsigned shown = 0;
            const uint32_t *now = (const uint32_t *)GH(RAM_LO), *was = (const uint32_t *)before;
            for (size_t k = 0; k < n / 4 && shown < 200; k++) {
                uint32_t at = RAM_LO + (uint32_t)k * 4;
                if (now[k] == was[k] || (at >= STACK_TOP - 0x4000u && at < ARENA_END)) continue;
                printf("  [0x%08x] %08x -> %08x\n", at, was[k], now[k]);
                shown++;
            }
            memcpy(before, GH(RAM_LO), n);
        }
    }
    free(before);
    return rc == R5900_OK ? 0 : 1;
}

/* ---------------------------------------------------------------- scenarios
 *
 * A random function-by-function case cannot build the state a stateful module lives in (a free list with live entries, blocks added and given back).
 * A scenario is a seeded sequence of calls generated against the retail code: from the started engine, the retail side interprets the sequence, which
 * records every call and its result; the native side then replays the recorded calls from the same engine state. The return value of every call, the
 * allocator calls made, and all of guest memory at the end must be identical. List entries: `S:<name>[:<seeds>[:<steps>]]` (ovdiff targets).
 * The scenario's allocator is the case allocator (blocks come from the pool in order), so both sides see the same addresses. */

#define SCEN_MAX 96
typedef struct { uint32_t addr, a[8], v0; int hyb; } SStep;      /* hyb: the native pass interprets the program with the clean functions as natives (cold-start scenarios) */
static SStep g_steps[SCEN_MAX];
static unsigned g_nsteps;
static uint8_t *g_snap0;
static CallRec g_scen_log[256];
static unsigned g_scen_nlog;

#define SCEN_DESC (ARENA + 0x10000u)        /* in-place descriptors of the scenario's own lists */
#define SCEN_POOL (BOOT_BASE + 0x100000u)

/* Guest memory a scenario's generator sets up (stream data, descriptors, argument records): recorded so the native pass starts from the same memory. */
#define SCEN_POKE_MAX 8192
static struct { uint32_t at, w; } g_pokes[SCEN_POKE_MAX];
static unsigned g_npokes;
static void scen_poke(uint32_t at, uint32_t w) {
    if (g_npokes < SCEN_POKE_MAX) { g_pokes[g_npokes].at = at; g_pokes[g_npokes].w = w; g_npokes++; }
    *(uint32_t *)GH(at) = w;
}

static void scen_reset_run(void) {
    memcpy(GH(RAM_LO), g_snap0, RAM_HI - RAM_LO);
    for (unsigned i = 0; i < g_npokes; i++) *(uint32_t *)GH(g_pokes[i].at) = g_pokes[i].w;
    g_pool = SCEN_POOL;
    g_pool_end = BOOT_END;
    g_pool_maxblock = BOOT_END - SCEN_POOL;
    g_nlog = 0;
    g_log_overflow = 0;
    g_fl_n = 0;
}

/* A scenario step that is a store by the game's own code, not a call: a[0] = address, a[1] = word (applied to both sides). */
#define SCEN_STORE 0xFFFFFFF0u

/* the retail side of one call; st->v0 is the result */
static int scen_oracle_call(SStep *st) {
    uint32_t v0 = 0;
    if (st->addr == SCEN_STORE) { *(uint32_t *)GH(st->a[0]) = st->a[1]; st->v0 = 0; return R5900_OK; }      /* the program's own store (not a call) */
    int rc = boot_call("scenario", st->addr, st->a, &v0);
    st->v0 = v0;
    return rc;
}

static int scen_native_call(const SStep *st, uint32_t *v0) {
    if (st->addr == SCEN_STORE) { *(uint32_t *)GH(st->a[0]) = st->a[1]; *v0 = 0; return 0; }
    if (st->hyb) {
        uint32_t h0 = 0;
        g_hyb_active = 1;
        int hrc = boot_call("scenario (clean natives)", st->addr, st->a, &h0);
        g_hyb_active = 0;
        *v0 = h0;
        return hrc == R5900_OK ? 0 : -1;
    }
    const p4pc_native_t *n = find_native(st->addr);
    const Sig *sg = find_sig(st->addr);
    if (!n || !sg) return -3;
    uint32_t slots[OVD_ARG_WORDS];
    memset(slots, 0, sizeof slots);
    for (int i = 0; i < 8; i++) slots[i] = st->a[i];
    NRet nr;
    memset(&nr, 0, sizeof nr);
    vu_seed_host(NULL);
    g_sig = 0;
    struct itimerval it = { { 0, 0 }, { 2, 0 } };
    int rc = 0;
    if (sigsetjmp(g_recover, 1) == 0) {
        g_recover_armed = 1;
        setitimer(ITIMER_REAL, &it, NULL);
        ovd_call8(n->fn, sg, n, slots, &nr);
    } else {
        rc = -1;
        OVD_FPU_RESET();
    }
    struct itimerval off = { { 0, 0 }, { 0, 0 } };
    setitimer(ITIMER_REAL, &off, NULL);
    g_recover_armed = 0;
    *v0 = nr.eax;
    return sg->ret == 'v' ? (*v0 = st->v0, rc) : rc;
}

typedef struct {
    uint32_t desc, ptr;      /* a list: its address */
    int live, inplace, zero;     /* zero: entries of size 0 (retail divides by the size in a free: a trap, not a behaviour) */
} ScList;

static uint32_t pick(const uint32_t *v, unsigned n) { return v[rnd() % n]; }

/* run one recorded call on the retail side (g_steps[g_nsteps] is st); 0 when it ran */
static int scen_commit(SStep *st, unsigned s, char *why, size_t whysz) {
    g_nsteps++;
    if (scen_oracle_call(st) != R5900_OK) { snprintf(why, whysz, "retail stopped at step %u (0x%08x)", s, st->addr); return -1; }
    return 0;
}

/* the free-list scenario: create (in place and not, with the entry sizes, alignments and block counts that the retail rounding and the allocator's
 * refusals make interesting), allocate, free (live, freed and foreign entries), destroy, purge one list and all, give a list's blocks back, and
 * close/reopen the memory module */
static int g_gen_keep;      /* the free-list generator goes on after steps another generator recorded */
static int scen_gen_freelist(unsigned nsteps, char *why, size_t whysz) {
    static const uint32_t esizes[] = { 4, 8, 12, 16, 24, 36, 40, 64, 100, 128, 0, 1, 3, 22, 0x14, 0x7fffffffu, 0x40000, 0x100000 },
                          epbs[] = { 1, 2, 3, 4, 7, 8, 9, 16, 33, 64, 256, 0, 17, 24 },
                          aligns[] = { 1, 4, 8, 16, 32, 64, 0, 3, 22 }, hints[] = { 0, 1, 7, 0x4000d, 0x30000 };
    /* the plain generator picks only the first ten sizes, the first eleven block counts and the first six alignments: the arguments the game passes;
     * every sixth creation draws from everything */
    ScList lists[6];
    uint32_t live[64][2];     /* {list index, entry} */
    unsigned nl = 0, nlive = 0, nd = 0;
    if (!g_gen_keep) g_nsteps = 0;
    for (unsigned s = 0; s < nsteps && g_nsteps + 2 < SCEN_MAX; s++) {
        SStep *st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        uint32_t k = rnd() % 100;
        unsigned L = nl ? rnd() % nl : 0;
        int destroy = 0, rec_new = 0, rec_live = 0, inplace = 0, wild = (rnd() % 6) == 0;
        if (nl == 0 || (k < 10 && nl < 6)) {
            uint32_t es = wild ? pick(esizes, 18) : pick(esizes, 10), epb = wild ? pick(epbs, 14) : pick(epbs, 11), al = wild ? pick(aligns, 9) : pick(aligns, 6);
            if (rnd() & 1) {
                inplace = (rnd() % 4) != 0;
                st->addr = 0x003e1220u; st->a[0] = es; st->a[1] = epb; st->a[2] = al; st->a[3] = rnd() % 4;
                st->a[4] = inplace ? SCEN_DESC + 0x40u * nd++ : 0; st->a[5] = pick(hints, 5);
            } else { st->addr = 0x003e1210u; st->a[0] = es; st->a[1] = epb; st->a[2] = al; st->a[3] = pick(hints, 5); }
            rec_new = 1;
        } else if (k < 52) { st->addr = 0x003e13d0u; st->a[0] = lists[L].ptr; st->a[1] = pick(hints, 5); rec_live = 1; }
        else if (k < 76 && nlive) {
            unsigned e = rnd() % nlive;
            if (lists[live[e][0]].zero) continue;
            st->addr = 0x003e15a0u; st->a[0] = lists[live[e][0]].ptr; st->a[1] = live[e][1];
            if (rnd() % 8) { live[e][0] = live[nlive - 1][0]; live[e][1] = live[nlive - 1][1]; nlive--; }      /* else a second free of the same entry */
        } else if (k < 82 && nl > 1) { st->addr = 0x003e12f0u; st->a[0] = lists[L].ptr; destroy = 1; }
        else if (k < 88) { st->addr = 0x003e1740u; st->a[0] = lists[L].ptr; }
        else if (k < 92) { st->addr = 0x003e1a70u; }
        else if (k < 95 && lists[L].inplace) { st->addr = 0x003e1230u; st->a[0] = lists[L].ptr; }
        else if (k < 98) {
            /* close the memory module, open it again: every list is gone, the descriptors' list is new */
            st->addr = 0x003e1c30u; st->a[0] = 0x1a00000u;
            if (scen_commit(st, s, why, whysz)) return -1;
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003e1b10u; st->a[0] = 0x1a00000u; st->a[2] = 0x80000u;
            if (scen_commit(st, s, why, whysz)) return -1;
            nl = 0; nlive = 0;
            continue;
        } else continue;
        if (scen_commit(st, s, why, whysz)) return -1;
        if (rec_new && nl < 6 && st->v0) { lists[nl].ptr = st->v0; lists[nl].inplace = st->addr == 0x003e1220u && inplace; lists[nl].zero = st->a[0] == 0; nl++; }
        else if (rec_live && st->v0 && nlive < 64) { live[nlive][0] = L; live[nlive][1] = st->v0; nlive++; }
        else if (destroy) {
            for (unsigned e = 0; e < nlive; ) if (live[e][0] == L) { live[e][0] = live[nlive - 1][0]; live[e][1] = live[nlive - 1][1]; nlive--; } else e++;
            for (unsigned e = 0; e < nlive; e++) if (live[e][0] == nl - 1) live[e][0] = L;
            lists[L] = lists[nl - 1];
            nl--;
        }
    }
    return 0;
}


/* the memory-open scenario: the memory module's first open from memory that holds no engine (a program's first start: zeros, or whatever the area held), then
 * the free-list calls the open makes possible. Retail's open makes the list of lists empty before it creates the descriptors' list (it never follows the words that
 * were there), so a cold open and an open over garbage must leave the same memory in the clean code. The module's words, the list of lists and the
 * descriptors' list are overwritten with zeros or random words (no other word of the started engine is touched: the allocator slots stay). */
static int scen_gen_memopen(unsigned nsteps, char *why, size_t whysz) {
    uint32_t garbage = rnd() % 3;      /* 0: zeros, 1: random words, 2: pointers into the scenario's pool */
    for (uint32_t at = 0x00764860u; at < 0x00764870u; at += 4) scen_poke(at, garbage == 0 ? 0 : garbage == 1 ? rnd() : SCEN_POOL + 4 * (rnd() % 0x100));
    for (uint32_t at = 0x008871f0u; at < 0x00887214u; at += 4) scen_poke(at, garbage == 0 ? 0 : garbage == 1 ? rnd() : SCEN_POOL + 4 * (rnd() % 0x100));
    for (uint32_t at = 0x008873e8u; at < 0x008873f8u; at += 4) scen_poke(at, garbage == 0 ? 0 : garbage == 1 ? rnd() : SCEN_POOL + 4 * (rnd() % 0x100));      /* the allocator slots */
    /* The open's first argument is the application's RwMemoryFunctions (the boot's, at 0x01A00000: the four words are copied into the slots), none (the slots
     * get the library defaults) or a record of random words (copied as they are); the last two are followed by an open with the boot's record, so that the
     * calls after it have an allocator. */
    const uint32_t how = rnd() % 3, rec = SCEN_DESC + 0x800u;
    for (unsigned w = 0; w < 4; w++) scen_poke(rec + 4 * w, (rnd() % 3) ? rnd() : 0);
    g_nsteps = 0;
    SStep *st = &g_steps[g_nsteps];
    memset(st, 0, sizeof *st);
    st->addr = 0x003e1b10u; st->a[0] = how == 0 ? 0x1a00000u : how == 1 ? 0u : rec; st->a[2] = 0x80000u;
    if (scen_commit(st, 0, why, whysz)) return -1;
    if (how) {
        st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        st->addr = 0x003e1b10u; st->a[0] = 0x1a00000u; st->a[2] = 0x80000u;
        if (scen_commit(st, 0, why, whysz)) return -1;
    }
    g_gen_keep = 1;
    int rc = scen_gen_freelist(nsteps, why, whysz);
    g_gen_keep = 0;
    return rc;
}

/* the released-entry scenario (Orpheus class 22b): the program frees entries of a list, the list hands a block that holds no entry in use back to the allocator at
 * that free, and the program's later code (RwObjectHasFrame's frame release in Persona 3's after-effect task, run after the frame's own destroy) stores list
 * pointers into the entry it released. Entries of 112 bytes, 86 to a block and 16-aligned make the 9666-byte block request of the Persona 3 frame list. The clean
 * free list must give the block back exactly when retail does, touch nothing of it afterwards and leave every later call unchanged (all of memory is compared,
 * the stores included). */
static int scen_gen_freeblock(unsigned nsteps, char *why, size_t whysz) {
    static const uint32_t shapes[][3] = { { 112, 86, 16 }, { 100, 86, 16 }, { 112, 4, 16 }, { 64, 8, 16 }, { 112, 2, 16 }, { 112, 1, 16 } }, hints[] = { 0x30000, 0x4000d, 0, 0x30404 };
    uint32_t live[96], dead[96], list = 0;
    unsigned nlive = 0, ndead = 0, shape = rnd() % 6;
    g_nsteps = 0;
    SStep *st = &g_steps[g_nsteps];
    memset(st, 0, sizeof *st);
    st->addr = 0x003e1210u; st->a[0] = shapes[shape][0]; st->a[1] = shapes[shape][1]; st->a[2] = shapes[shape][2]; st->a[3] = hints[rnd() % 4];
    if (scen_commit(st, 0, why, whysz)) return -1;
    list = st->v0;
    if (!list) { snprintf(why, whysz, "no list"); return -1; }
    for (unsigned s = 0; s < nsteps && g_nsteps + 3 < SCEN_MAX; s++) {
        st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        uint32_t k = rnd() % 100;
        if (k < 38 || (!nlive && k < 70)) {
            st->addr = 0x003e13d0u; st->a[0] = list; st->a[1] = hints[rnd() % 4];
            if (scen_commit(st, s, why, whysz)) return -1;
            if (st->v0 && nlive < 96) live[nlive++] = st->v0;
        } else if (k < 68 && nlive) {
            unsigned e = rnd() % nlive;
            st->addr = 0x003e15a0u; st->a[0] = list; st->a[1] = live[e];
            if (scen_commit(st, s, why, whysz)) return -1;
            if (ndead < 96) dead[ndead++] = live[e];
            live[e] = live[--nlive];
        } else if (k < 84 && ndead) {
            /* the program writes into an entry it released: an empty list's head (both words point at the node itself) or a node linked to another */
            uint32_t at = dead[rnd() % ndead] + ((rnd() & 1) ? 0x40u : 0x30u);
            st->addr = SCEN_STORE; st->a[0] = at; st->a[1] = (rnd() % 3) ? at : rnd();
            if (scen_commit(st, s, why, whysz)) return -1;
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = SCEN_STORE; st->a[0] = at + 4; st->a[1] = (rnd() % 3) ? at : rnd();
            if (scen_commit(st, s, why, whysz)) return -1;
        } else if (k < 90 && ndead) {      /* a second free of a released entry: its block may be gone */
            st->addr = 0x003e15a0u; st->a[0] = list; st->a[1] = dead[rnd() % ndead];
            if (scen_commit(st, s, why, whysz)) return -1;
        } else if (k < 95) { st->addr = 0x003e1740u; st->a[0] = list; if (scen_commit(st, s, why, whysz)) return -1; }
        else if (k < 97) { st->addr = 0x003e1a70u; if (scen_commit(st, s, why, whysz)) return -1; }
        else if (k < 98) { st->addr = 0x003e12f0u; st->a[0] = list; if (scen_commit(st, s, why, whysz)) return -1; return 0; }
        else { st->addr = 0x003e13d0u; st->a[0] = list; st->a[1] = 0x30000; if (scen_commit(st, s, why, whysz)) return -1; if (st->v0 && nlive < 96) live[nlive++] = st->v0; }
    }
    return 0;
}

/* the stream scenario: memory streams opened by the retail program over random chunk-structured data (and write streams), then chunk-header reads,
 * searches, reads and writes of values, skips and closes, on live and closed streams alike. Outputs go to fresh records in compared memory. */
#define SB 0x01A80000u           /* below the scenarios' pool, above the boot heap: compared memory */
#define SB_DESC(k) (SB + 0x100u * (k))
#define SB_DATA(k) (SB + 0x1000u + 0x400u * (k))
#define SB_INFO(i) (SB + 0x5000u + 0x20u * (i))
#define SB_SRC (SB + 0x6000u)
#define SB_OUT(i) (SB + 0x8000u + 0x40u * (i))

static uint32_t stamp_of(uint32_t version, uint32_t build) { return (((version - 0x30000u) & 0x3ff00u) << 14) | ((version & 0x3fu) << 16) | (build & 0xffffu); }

static int scen_gen_stream(unsigned nsteps, char *why, size_t whysz) {
    static const uint32_t types[] = { 1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 26, 0x16, 0x116, 0x50000, 0 },
                          versions[] = { 0x35000, 0x36000, 0x37002, 0x34fff, 0x37003, 0x30000, 0x31000, 0x35001, 0x3ffff }, 
                          sizes[] = { 0, 1, 2, 4, 6, 8, 12, 16, 20, 24, 0x30, 0x40 };
    uint32_t sh[8];       /* the live streams */
    unsigned ns = 0, outn = 0;
    /* data for up to 6 read streams; the memory descriptors */
    for (unsigned k = 0; k < 6; k++) {
        uint32_t at = SB_DATA(k), len = 0x40 + 4 * (rnd() % 0xc0);
        unsigned w = 0;
        while (w * 4 + 12 < len) {
            uint32_t ty = (rnd() % 8) ? pick(types, 24) : rnd(), ln = (rnd() % 6) ? 4 * (rnd() % 10) : rnd() % 0x100, ver = pick(versions, 9);
            uint32_t st = (rnd() % 10) ? stamp_of(ver, rnd() % 0x10000) : (rnd() % 3 ? rnd() % 0x10000 : rnd());
            scen_poke(at + 4 * w, ty); scen_poke(at + 4 * w + 4, ln); scen_poke(at + 4 * w + 8, st);
            w += 3;
            for (uint32_t b = 0; b < ln / 4 && w * 4 + 12 < len; b++) scen_poke(at + 4 * w++, rnd());
        }
        while (w * 4 < len) scen_poke(at + 4 * w++, rnd());
        scen_poke(SB_DESC(k), at); scen_poke(SB_DESC(k) + 4, len);
    }
    for (unsigned i = 0; i < 8; i++) { scen_poke(SB_INFO(i), (rnd() % 3) ? pick(types, 24) : rnd() % 40); scen_poke(SB_INFO(i) + 4, rnd()); }
    for (unsigned w = 0; w < 32; w++) scen_poke(SB_SRC + 4 * w, rnd());
    if (!g_gen_keep) g_nsteps = 0;
    unsigned nopen = 0;
    for (unsigned s = 0; s < nsteps && g_nsteps + 2 < SCEN_MAX; s++) {
        SStep *st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        uint32_t k = rnd() % 100, S = ns ? sh[rnd() % ns] : 0;
        int opened = 0;
        uint32_t o = SB_OUT(outn % 60);
        if (!ns || (k < 8 && ns < 8 && nopen < 6)) {
            st->addr = 0x003e2f60u; st->a[0] = 3; st->a[1] = (rnd() % 4) ? 1 : 2; st->a[2] = SB_DESC(nopen); nopen++; opened = 1;
        } else if (k < 26) { st->addr = 0x003deea0u; st->a[0] = S; for (int j = 1; j < 5; j++) st->a[j] = (rnd() % 4) ? o + 4 * j : 0; }
        else if (k < 38) { st->addr = 0x003df3c0u; st->a[0] = S; st->a[1] = o; }
        else if (k < 52) { st->addr = 0x003df050u; st->a[0] = S; st->a[1] = (rnd() % 3) ? pick(types, 24) : rnd() % 30; st->a[2] = (rnd() % 4) ? o : 0; st->a[3] = (rnd() % 4) ? o + 4 : 0; }
        else if (k < 58) { st->addr = 0x003ded20u; st->a[0] = SB_INFO(rnd() % 8); }
        else if (k < 70) { static const uint32_t rd[] = { 0x003df360u, 0x003df300u, 0x003df2a0u }; st->addr = rd[rnd() % 3]; st->a[0] = S; st->a[1] = o; st->a[2] = pick(sizes, 12); }
        else if (k < 78) { st->addr = 0x003e2ce0u; st->a[0] = S; st->a[1] = pick(sizes, 12); }
        else if (k < 84) { st->addr = 0x003e2910u; st->a[0] = S; st->a[1] = o; st->a[2] = pick(sizes, 12); }
        else if (k < 90) { st->addr = 0x003deff0u; st->a[0] = S; st->a[1] = pick(types, 24); st->a[2] = pick(sizes, 12); st->a[3] = (rnd() % 4) ? pick(versions, 9) : rnd(); st->a[4] = rnd() % 0x10000; }
        else if (k < 96) { static const uint32_t wr[] = { 0x003df240u, 0x003df270u, 0x003df1a0u }; st->addr = wr[rnd() % 3]; st->a[0] = S; st->a[1] = SB_SRC + 4 * (rnd() % 8); st->a[2] = pick(sizes, 12); }
        else { st->addr = 0x003e2e40u; st->a[0] = S; st->a[1] = o; }
        outn++;
        g_nsteps++;
        if (scen_oracle_call(st) != R5900_OK) { snprintf(why, whysz, "retail stopped at step %u (0x%08x)", s, st->addr); return -1; }
        if (opened && st->v0 && ns < 8) sh[ns++] = st->v0;
        if (st->addr == 0x003e2e40u) for (unsigned q = 0; q < ns; q++) if (sh[q] == S) { sh[q] = sh[--ns]; break; }      /* a closed stream is never used again: its entry goes back to the free list */
    }
    return 0;
}


/* the error scenario: reports and reads in sequence (the module keeps the first error until it is read), with plugin ids and codes from the values the program uses */
static int scen_gen_error(unsigned nsteps, char *why, size_t whysz) {
    static const uint32_t plugins[] = { 0, 1, 3, 0x195, 0x80000000u, 0x7fffffff }, codes[] = { 0x80000000u, 0x80000004u, 0x8000001au, 0x80000013u, 0, 5, 1, 0x7fffffff, 0xffffffffu, 0x80000001u };
    if (!g_gen_keep) g_nsteps = 0;
    for (unsigned s = 0; s < nsteps && g_nsteps + 2 < SCEN_MAX; s++) {
        SStep *st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        uint32_t k = rnd() % 100, rec = SB + 0x40u * s, out = SB + 0x4000u + 0x40u * s;
        scen_poke(rec, (rnd() % 4) ? pick(plugins, 6) : rnd());
        scen_poke(rec + 4, (rnd() % 4) ? pick(codes, 10) : rnd());
        if (k < 50) { st->addr = 0x003df4d0u; st->a[0] = rec; }
        else if (k < 80) { st->addr = 0x003df550u; st->a[0] = out; }
        else { st->addr = 0x003df590u; st->a[0] = (rnd() % 2) ? pick(codes, 10) : rnd(); }
        g_nsteps++;
        if (scen_oracle_call(st) != R5900_OK) { snprintf(why, whysz, "retail stopped at step %u (0x%08x)", s, st->addr); return -1; }
    }
    return 0;
}


/* the resource-heap scenario: heaps of several sizes (at several alignments) initialised, then allocations of sizes around the rounding and splitting
 * boundaries, and frees of live blocks (merging with free neighbours on either side) */
static int scen_gen_resheap(unsigned nsteps, char *why, size_t whysz) {
    static const uint32_t sizes[] = { 0, 1, 0x1f, 0x20, 0x21, 0x40, 0x41, 0x60, 0x61, 0x80, 0x100, 0x1e0, 0x200, 0x300, 0x7e0, 0x1000, 0x2000 },
                          heapsz[] = { 0x100, 0x200, 0x400, 0x1000, 0x2000, 0x4000, 0x20, 0x40, 0x5f, 0x60, 0x61, 0x80 };
    uint32_t heaps[4], live[48][2];      /* heap addresses; {heap index, data pointer} */
    int good[4];                         /* the heap was set up (a heap too small for a block is not, and is left alone) */
    unsigned nlive = 0;
    g_nsteps = 0;
    for (unsigned k = 0; k < 4; k++) {
        SStep *st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        heaps[k] = SB + 0x10000u + 0x4000u * k + 4u * (rnd() % 8);        /* base alignments 4..0x1c: the first block sits at the next 0x20 boundary */
        st->addr = 0x003e44b0u; st->a[0] = heaps[k]; st->a[1] = (rnd() % 4) ? pick(heapsz, 6) : pick(heapsz, 12);
        g_nsteps++;
        if (scen_oracle_call(st) != R5900_OK) { snprintf(why, whysz, "retail stopped at init %u", k); return -1; }
        good[k] = st->v0 != 0;
    }
    for (unsigned s = 0; s < nsteps && g_nsteps + 2 < SCEN_MAX; s++) {
        SStep *st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        uint32_t k = rnd() % 100;
        unsigned h = rnd() % 4;
        int alloc = 0;
        if (!good[h]) continue;
        if (k < 58 || !nlive) { st->addr = 0x003e45f0u; st->a[0] = heaps[h]; st->a[1] = pick(sizes, 17); alloc = 1; }
        else { unsigned e = rnd() % nlive; st->addr = 0x003e4520u; st->a[0] = live[e][1]; live[e][0] = live[nlive - 1][0]; live[e][1] = live[nlive - 1][1]; nlive--; }
        g_nsteps++;
        if (scen_oracle_call(st) != R5900_OK) { snprintf(why, whysz, "retail stopped at step %u (0x%08x)", s, st->addr); return -1; }
        if (alloc && st->v0 && nlive < 48) { live[nlive][0] = h; live[nlive][1] = st->v0; nlive++; }
    }
    return 0;
}


/* the resource-arena scenario on the started engine (the 512 KiB arena): entries of sizes up to over the arena, with and without a destroy notification,
 * freed by the program or given back by the arena itself oldest first, purges, the usage query, and the module closed and opened again */
static int scen_gen_res(unsigned nsteps, char *why, size_t whysz) {
    static const uint32_t sizes[] = { 0, 1, 0x10, 0x100, 0x1000, 0x8000, 0x20000, 0x30000, 0x40000, 0x50000, 0x7f000, 0x7ff00, 0x80000, 0x90000 }, cbs[] = { 0, 0, 0x003e1020u };
    uint32_t slot[40];
    unsigned nslot = 0;
    if (!g_gen_keep) g_nsteps = 0;
    for (unsigned s = 0; s < nsteps && g_nsteps + 3 < SCEN_MAX; s++) {
        SStep *st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        uint32_t k = rnd() % 100;
        if (k < 55 || !nslot) {
            if (nslot >= 40) continue;
            uint32_t ref = SB + 0x4000u + 4u * nslot;
            st->addr = 0x003e1ff0u; st->a[0] = SB + 0x100u * nslot; st->a[1] = (rnd() % 12) ? ref : 0; st->a[2] = pick(sizes, 14); st->a[3] = pick(cbs, 3);
            g_nsteps++;
            if (scen_oracle_call(st) != R5900_OK) { snprintf(why, whysz, "retail stopped at step %u", s); return -1; }
            slot[nslot++] = ref;
        } else if (k < 78) {
            unsigned tries = 0, e;
            uint32_t entry = 0;
            while (tries++ < 8) { e = rnd() % nslot; entry = *(uint32_t *)GH(slot[e]); if (entry) break; }
            if (!entry) continue;     /* the arena gave every entry back, or this scenario's choice has no reference slot */
            st->addr = 0x003e1ea0u; st->a[0] = entry;
            g_nsteps++;
            if (scen_oracle_call(st) != R5900_OK) { snprintf(why, whysz, "retail stopped at step %u", s); return -1; }
        } else if (k < 86) { st->addr = 0x003e1f50u; g_nsteps++; if (scen_oracle_call(st) != R5900_OK) { snprintf(why, whysz, "retail stopped at step %u", s); return -1; } }
        else if (k < 91) { st->addr = 0x003e2430u; g_nsteps++; if (scen_oracle_call(st) != R5900_OK) { snprintf(why, whysz, "retail stopped at step %u", s); return -1; } }
        else if (k < 93) {
            static const uint32_t asz[] = { 0x80000, 0x40000, 0x60, 0x61, 0x5f, 0x20000, 0x100000, 0x2000000 };
            st->addr = 0x003e22c0u; st->a[0] = pick(asz, 8);
            g_nsteps++; if (scen_oracle_call(st) != R5900_OK) { snprintf(why, whysz, "retail stopped at step %u", s); return -1; }
            nslot = 0;
            if (!st->v0) {      /* an arena that could not be made: the program would set a usable one before going on */
                st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
                st->addr = 0x003e22c0u; st->a[0] = 0x80000u;
                g_nsteps++; if (scen_oracle_call(st) != R5900_OK) { snprintf(why, whysz, "retail stopped at repair %u", s); return -1; }
                if (!st->v0) return 0;      /* not even that arena could be had: the scenario ends */

            }
        }
        else if (k < 95) { st->addr = 0x003e23e0u; g_nsteps++; if (scen_oracle_call(st) != R5900_OK) { snprintf(why, whysz, "retail stopped at step %u", s); return -1; } }
        else {
            st->addr = 0x003e1e10u; st->a[0] = 0x008872e0u; st->a[1] = 0x508; st->a[2] = 0x28;
            g_nsteps++;
            if (scen_oracle_call(st) != R5900_OK) { snprintf(why, whysz, "retail stopped at close %u", s); return -1; }
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003e1db0u; st->a[0] = 0x008872e0u; st->a[1] = 0x508; st->a[2] = 0x28;
            g_nsteps++;
            if (scen_oracle_call(st) != R5900_OK) { snprintf(why, whysz, "retail stopped at open %u", s); return -1; }
            if (!st->v0) return 0;      /* the allocator had no arena to give: the scenario ends here */
            nslot = 0;
        }
    }
    return 0;
}

/* the stream-core scenario: streams of every type over memory and fake file objects and callbacks, opened by the retail program, then reads, writes, skips and closes
 * (on live streams, wrong-access streams and past the end), with memory growth, plus opens that must fail (access, type) and the stream module's close and open.
 * The file functions and the custom callbacks are the harness's logging host functions (ov_cb returns 1, ov_cb0 returns 0), so both sides log the same calls. */
#define BS_TBL (SB + 0x9000u)            /* the file system table every fake file object points to (word 0x50) */
#define BS_FILE(k) (SB + 0x9200u + 0x100u * (k))
#define BS_CUST(k) (SB + 0x9a00u + 0x20u * (k))
#define BS_NAME(k) (SB + 0x9c00u + 0x40u * (k))
#define BS_RB(i) (SB + 0x20000u + 0x400u * (i))
#define BS_SRCW 256u

static int scen_gen_bastream(unsigned nsteps, char *why, size_t whysz) {
    static const uint32_t sizes[] = { 0, 1, 4, 8, 0x10, 0x20, 0x40, 0x1f0, 0x200, 0x201, 0x300, 0x3f0 },
                          accesses[] = { 1, 2, 3, 1, 2, 0, 7, 4 }, types[] = { 3, 3, 3, 3, 4, 4, 1, 1, 2, 5, 0 };
    uint32_t sh[10], shacc[10], shtype[10];        /* the live streams, their access and type */
    unsigned ns = 0, ncust = 0, nfile = 0, nmem = 0, nname = 0;
    for (unsigned k = 0; k < 4; k++) {
        uint32_t at = SB_DATA(k), len = 0x40 + 4 * (rnd() % 0xc0);
        for (unsigned w = 0; w * 4 < len; w++) scen_poke(at + 4 * w, rnd());
        scen_poke(SB_DESC(k), at); scen_poke(SB_DESC(k) + 4, len);
    }
    for (unsigned w = 0; w < BS_SRCW; w++) scen_poke(SB_SRC + 4 * w, rnd());
    uint32_t ok = ov_word((void *)ov_cb, "iiiii"), bad = ov_word((void *)ov_cb0, "iiiii");
    for (unsigned w = 0; w < 32; w++) scen_poke(BS_TBL + 4 * w, (rnd() % 3) ? ok : bad);
    for (unsigned k = 0; k < 4; k++) {
        for (unsigned w = 0; w < 0x40; w++) scen_poke(BS_FILE(k) + 4 * w, (rnd() % 4) ? 0u : rnd() % 4);
        scen_poke(BS_FILE(k) + 0x50, BS_TBL);
        scen_poke(BS_CUST(k), (rnd() % 3) ? ok : bad); scen_poke(BS_CUST(k) + 4, (rnd() % 3) ? ok : bad);
        scen_poke(BS_CUST(k) + 8, (rnd() % 3) ? ok : bad); scen_poke(BS_CUST(k) + 12, (rnd() % 3) ? ok : bad);
        scen_poke(BS_CUST(k) + 16, rnd());
        scen_poke(BS_NAME(k), 0x61626364u + rnd() % 8); scen_poke(BS_NAME(k) + 4, 0);
    }
    if (!g_gen_keep) g_nsteps = 0;
    for (unsigned s = 0; s < nsteps && g_nsteps + 3 < SCEN_MAX; s++) {
        SStep *st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        unsigned qi = ns ? rnd() % ns : 0;
        uint32_t k = rnd() % 100, S = ns ? sh[qi] : 0, o = BS_RB(s % 60);
        int opened = 0, closed = 0;
        uint32_t ty = 0, ac = 0;
        if (!ns || (k < 14 && ns < 10)) {
            ty = types[rnd() % 11]; ac = accesses[rnd() % 8];
            if (ty == 3) { ac = (rnd() % 8) ? (ac & 3 ? ac : 1) : ac; st->a[2] = nmem < 4 ? SB_DESC(nmem) : SB_DESC(rnd() % 4); nmem++; }
            else if (ty == 4) st->a[2] = BS_CUST(ncust++ % 4);
            else if (ty == 1) st->a[2] = BS_FILE(nfile++ % 4);
            else if (ty == 2) { ac = (rnd() % 4) ? 0 : ac; st->a[2] = BS_NAME(nname++ % 4); }
            else st->a[2] = SB_DESC(0);
            st->addr = 0x003e2f60u; st->a[0] = ty; st->a[1] = ac; opened = 1;
        } else if (k < 34) { st->addr = 0x003e2910u; st->a[0] = S; st->a[1] = o; st->a[2] = pick(sizes, 12); }
        else if (k < 58) { st->addr = 0x003e2ab0u; st->a[0] = S; st->a[1] = SB_SRC + 4 * (rnd() % 8); st->a[2] = pick(sizes, 12); }
        else if (k < 70) { st->addr = 0x003e2ce0u; st->a[0] = S; st->a[1] = pick(sizes, 12); }
        else if (k < 78) { static const uint32_t rd[] = { 0x003df360u, 0x003df300u, 0x003df2a0u, 0x003deea0u }; st->addr = rd[rnd() % 4]; st->a[0] = S; st->a[1] = o; if (st->addr == 0x003deea0u) { st->a[2] = o + 4; st->a[3] = o + 8; st->a[4] = o + 12; } else st->a[2] = pick(sizes, 12); }
        else if (k < 92) { st->addr = 0x003e2e40u; st->a[0] = S; st->a[1] = (rnd() % 3) ? o : 0; closed = 1; }
        else if (k < 94) {
            /* the stream module closes and opens again: every stream record is gone */
            st->addr = 0x003e25f0u; st->a[0] = 0x1a00000u; st->a[1] = 0x168; st->a[2] = 4;
            if (scen_commit(st, s, why, whysz)) return -1;
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003e2570u; st->a[0] = 0x1a00000u; st->a[1] = 0x168; st->a[2] = 4;
            if (scen_commit(st, s, why, whysz)) return -1;
            ns = 0; nmem = 0; ncust = 0; nfile = 0;
            continue;
        } else { st->addr = 0x003e2ce0u; st->a[0] = S; st->a[1] = pick(sizes, 12); }
        g_nsteps++;
        if (scen_oracle_call(st) != R5900_OK) { snprintf(why, whysz, "retail stopped at step %u (0x%08x)", s, st->addr); return -1; }
        if (opened && st->v0 && ns < 10) { shtype[ns] = ty; shacc[ns] = ac; sh[ns++] = st->v0; }
        if (closed) for (unsigned q = 0; q < ns; q++) if (sh[q] == S) { sh[q] = sh[--ns]; shtype[q] = shtype[ns]; shacc[q] = shacc[ns]; break; }
    }
    (void)shacc; (void)shtype;
    return 0;
}


typedef int (*ScenGen)(unsigned, char *, size_t);
static ScenGen scen_lookup(const char *name) {
    return !strcmp(name, "freelist") ? scen_gen_freelist : !strcmp(name, "freeblock") ? scen_gen_freeblock : !strcmp(name, "memopen") ? scen_gen_memopen : !strcmp(name, "stream") ? scen_gen_stream : !strcmp(name, "error") ? scen_gen_error : !strcmp(name, "resheap") ? scen_gen_resheap : !strcmp(name, "res") ? scen_gen_res : !strcmp(name, "bastream") ? scen_gen_bastream : NULL;
}

/* The cold-start scenarios (S:coldboot[-<scenario>]): the engine is NOT started. The base state is the image as loaded (the allocator's host words in the boot record,
 * nothing else), with the words the retail start-up writes (E) left as they are, or set to random words or pointers into the pool. The program's own start-up
 * (RwEngineInit, RwEngineOpen, RwResourcesSetArenaSize in the orders a game may use, RwEngineStart) runs from there: on the retail side all interpreted, on the native
 * side interpreted with every clean function a native (hyb steps); then, with a <scenario> suffix, that scenario's calls. Everything the clean code does that
 * only works on a started or a warm engine shows as a difference here. */
#define COLD_E_MAX 20000
static uint32_t g_cold_e[COLD_E_MAX];
static unsigned g_ncold_e;
static int g_cold_inner_set;
static ScenGen g_cold_inner;

static int engine_cold_prep(void) {
    size_t n = RAM_HI - RAM_LO;
    g_boot_trace = getenv("P4_ENGINE_TRACE") != NULL;
    g_pool = BOOT_BASE; g_pool_end = BOOT_END; g_pool_maxblock = BOOT_END - BOOT_BASE;
    uint32_t mf = pool_alloc(64);
    ov_install_slots((uint32_t *)GH(mf));
    uint8_t *cold = malloc(n);
    memcpy(cold, GH(RAM_LO), n);
    if (engine_boot() != 0) { free(cold); return 1; }
    const uint32_t *now = (const uint32_t *)GH(RAM_LO), *was = (const uint32_t *)cold;
    g_ncold_e = 0;
    for (size_t k = 0; k < n / 4 && g_ncold_e < COLD_E_MAX; k++) {
        uint32_t at = RAM_LO + (uint32_t)k * 4;
        if (now[k] == was[k] || (at >= BOOT_BASE && at < BOOT_END) || (at >= STACK_LO && at < ARENA_END)) continue;
        g_cold_e[g_ncold_e++] = at;
    }
    memcpy(GH(RAM_LO), cold, n);
    free(cold);
    load_clean_addrs();
    g_pool = BOOT_BASE + 0x100000u; g_pool_end = BOOT_END; g_pool_maxblock = BOOT_END - g_pool;
    g_nlog = 0;
    return 0;
}

static int scen_hyb_step(unsigned s, uint32_t addr, uint32_t a0, uint32_t a1, uint32_t a2, char *why, size_t whysz) {
    SStep *st = &g_steps[g_nsteps];
    memset(st, 0, sizeof *st);
    st->addr = addr; st->a[0] = a0; st->a[1] = a1; st->a[2] = a2; st->hyb = addr != 0x003e22c0u;      /* the arena-size call is a native in its own right (the port's override) */
    return scen_commit(st, s, why, whysz);
}

static int scen_gen_coldboot(unsigned nsteps, char *why, size_t whysz) {
    const uint32_t mode = getenv("P4_COLD_MODE") ? (uint32_t)atoi(getenv("P4_COLD_MODE")) : rnd() % 5;      /* 0..2: the words as loaded, 3: random words over E, 4: pointers into the pool */
    static const uint32_t arenas[] = { 0x80000, 0x40000, 0x20000, 0x60, 0, 0x5f, 0x61, 0x100000, 0x380000 };      /* the last two cannot be had from the scenario pool: the program starts with the size set before only when it fits */
    if (mode >= 3)
        for (unsigned k = 0; k < g_ncold_e; k++) if (rnd() % 12 == 0) scen_poke(g_cold_e[k], mode == 3 ? rnd() : SCEN_POOL + 4 * (rnd() % 0x1000));      /* a few of them: the program reads some before it writes them, and a retail run that follows a wild one is no scenario */
    const uint32_t op = SCEN_DESC + 0x900u;
    uint32_t order = getenv("P4_COLD_ORDER") ? (uint32_t)atoi(getenv("P4_COLD_ORDER")) : rnd() % 4, sas = arenas[rnd() % 9];
    scen_poke(op, 0);
    if (order < 2 && sas > 0x80000u) sas = 0x80000u;
    g_nsteps = 0;
    if (scen_hyb_step(0, 0x003e8c60u, 0x1a00000u, 0, BOOT_RES_ARENA, why, whysz)) return -1;      /* RwEngineInit(the boot's RwMemoryFunctions, 0, arena) */
    /* the program's call of RwResourcesSetArenaSize relative to the open and the start (Persona 3: after the open, before the start; order 3: none) */
    if (order == 0 && scen_hyb_step(1, 0x003e22c0u, sas, 0, 0, why, whysz)) return -1;
    if (scen_hyb_step(2, 0x003e8b10u, op, 0, 0, why, whysz)) return -1;                                    /* RwEngineOpen(params) */
    if (order == 1 && scen_hyb_step(3, 0x003e22c0u, sas, 0, 0, why, whysz)) return -1;
    if (scen_hyb_step(4, 0x003e8a50u, 0, 0, 0, why, whysz)) return -1;                                      /* RwEngineStart() */
    if (order == 2 && scen_hyb_step(5, 0x003e22c0u, sas, 0, 0, why, whysz)) return -1;
    if (!g_cold_inner) return 0;
    g_gen_keep = 1;
    int rc = g_cold_inner(nsteps, why, whysz);
    g_gen_keep = 0;
    return rc;
}

static int scenario_run(const char *spec, FILE *rf) {
    char name[64] = "", why[160] = "";
    unsigned seeds = 40, steps = 40;
    sscanf(spec, "%63[^:]:%u:%u", name, &seeds, &steps);
    int cold = !strncmp(name, "coldboot", 8);
    g_cold_inner = cold && name[8] == '-' ? scen_lookup(name + 9) : NULL;
    int (*gen)(unsigned, char *, size_t) = cold && (name[8] == 0 || g_cold_inner) ? scen_gen_coldboot : cold ? NULL : scen_lookup(name);
    if (!gen) { fprintf(rf, "%08x\tS:%s\tunknown scenario\t0\t0\t0\t0\t0\t0\t1\t0\t0\t\n", 0u, name); return 1; }
    if ((cold ? engine_cold_prep() : engine_boot()) != 0) { fprintf(rf, "%08x\tS:%s\tengine boot failed\t0\t0\t0\t0\t0\t0\t1\t0\t0\t\n", 0u, name); return 1; }
    g_snap0 = malloc(RAM_HI - RAM_LO);
    uint8_t *after_o = malloc(RAM_HI - RAM_LO);
    memcpy(g_snap0, GH(RAM_LO), RAM_HI - RAM_LO);
    g_boot_trace = getenv("P4_SCEN_CALLS") != NULL;      /* the retail side's call tree of every step (use few seeds) */
    unsigned valid = 0, bad = 0, invalid = 0;
    char repro[400] = "";
    for (unsigned seed = getenv("P4_SCEN_FIRST") ? (unsigned)atoi(getenv("P4_SCEN_FIRST")) : 0; seed < seeds; seed++) {      /* P4_SCEN_FIRST=n: start at seed n (a repro) */
        seed_rng(0x5CE0000ull + seed * 7919u);
        g_npokes = 0;
        scen_reset_run();
        if (gen(steps, why, sizeof why) != 0) { if (getenv("P4_SCEN_TRACE")) { fprintf(stderr, "  seed %u invalid: %s\n", seed, why); for (unsigned i = g_nsteps > 8 ? g_nsteps - 8 : 0; i < g_nsteps; i++) fprintf(stderr, "    step %u 0x%08x(%x,%x,%x,%x) -> 0x%08x\n", i, g_steps[i].addr, g_steps[i].a[0], g_steps[i].a[1], g_steps[i].a[2], g_steps[i].a[3], g_steps[i].v0); } invalid++; continue; }
        memcpy(after_o, GH(RAM_LO), RAM_HI - RAM_LO);
        g_scen_nlog = g_nlog < 256 ? g_nlog : 256;
        memcpy(g_scen_log, g_log, g_scen_nlog * sizeof(CallRec));
        unsigned olog = g_nlog;
        scen_reset_run();
        char msg[300] = "";
        for (unsigned i = 0; i < g_nsteps && !msg[0]; i++) {
            uint32_t v0 = 0;
            int rc = scen_native_call(&g_steps[i], &v0);
            if (rc != 0) snprintf(msg, sizeof msg, "seed %u step %u 0x%08x: native %s (signal %d)", seed, i, g_steps[i].addr, rc == -3 ? "has no native or signature" : "crashed", g_sig);
            else if (v0 != g_steps[i].v0) snprintf(msg, sizeof msg, "seed %u step %u 0x%08x(%x,%x,%x,%x,%x,%x): result retail 0x%08x native 0x%08x", seed, i, g_steps[i].addr, g_steps[i].a[0], g_steps[i].a[1], g_steps[i].a[2], g_steps[i].a[3], g_steps[i].a[4], g_steps[i].a[5], g_steps[i].v0, v0);
        }
        if (!msg[0] && g_nlog != olog) snprintf(msg, sizeof msg, "seed %u: allocator calls retail %u native %u", seed, olog, g_nlog);
        for (unsigned i = 0; !msg[0] && i < g_scen_nlog; i++)
            if (g_scen_log[i].addr != g_log[i].addr || memcmp(g_scen_log[i].a, g_log[i].a, sizeof g_log[i].a))
                snprintf(msg, sizeof msg, "seed %u: allocator call %u retail 0x%x(%x,%x,%x) native 0x%x(%x,%x,%x)", seed, i, g_scen_log[i].addr, g_scen_log[i].a[0], g_scen_log[i].a[1], g_scen_log[i].a[2],
                         g_log[i].addr, g_log[i].a[0], g_log[i].a[1], g_log[i].a[2]);
        if (!msg[0]) {
            const uint32_t *x = (const uint32_t *)after_o, *y = (const uint32_t *)GH(RAM_LO);
            for (size_t w = 0; w < (RAM_HI - RAM_LO) / 4; w++) {
                uint32_t at = RAM_LO + (uint32_t)w * 4;
                if (x[w] == y[w] || (at >= STACK_LO && at < ARENA_END)) continue;
                snprintf(msg, sizeof msg, "seed %u: mem[0x%08x] retail %08x native %08x", seed, at, x[w], y[w]);
                if (getenv("P4_SCEN_TRACE") && !bad) for (size_t w2 = w + 1, shown = 0; w2 < (RAM_HI - RAM_LO) / 4 && shown < 8; w2++) { uint32_t at2 = RAM_LO + (uint32_t)w2 * 4; if (x[w2] != y[w2] && !(at2 >= STACK_LO && at2 < ARENA_END)) { fprintf(stderr, "  also mem[0x%08x] retail %08x native %08x\n", at2, x[w2], y[w2]); shown++; } }
                break;
            }
        }
        valid++;
        if (msg[0] && getenv("P4_SCEN_TRACE") && !bad)
            for (unsigned i = 0; i < g_nsteps; i++)
                fprintf(stderr, "  step %u 0x%08x(%x,%x,%x,%x,%x,%x) -> 0x%08x\n", i, g_steps[i].addr, g_steps[i].a[0], g_steps[i].a[1], g_steps[i].a[2], g_steps[i].a[3], g_steps[i].a[4], g_steps[i].a[5], g_steps[i].v0);
        if (msg[0] && getenv("P4_SCEN_TRACE") && !bad) {
            for (unsigned i = 0; i < g_scen_nlog && i < 60; i++) fprintf(stderr, "  retail log %u: 0x%x(%x,%x)\n", i, g_scen_log[i].addr, g_scen_log[i].a[0], g_scen_log[i].a[1]);
            for (unsigned i = 0; i < g_nlog && i < 60; i++) fprintf(stderr, "  native log %u: 0x%x(%x,%x)\n", i, g_log[i].addr, g_log[i].a[0], g_log[i].a[1]);
        }
        if (msg[0] && getenv("P4_SCEN_ALLBAD")) fprintf(stderr, "bad: %s\n", msg);
        if (msg[0]) { bad++; if (!repro[0]) snprintf(repro, sizeof repro, "%s", msg); }
    }
    fprintf(rf, "%08x\tS:%s\t%s\t%u\t%u\t%u\t0\t0\t0\t%u\t%u\t0\t%s\n", 0u, name, bad ? "MISMATCH" : valid ? "ok" : "no valid scenario", seeds, valid, valid - bad, bad, invalid, repro);
    fflush(rf);
    return bad || valid < (cold ? seeds / 4 : seeds / 2);      /* a cold start with words overwritten often runs retail into a wild pointer: those seeds are no scenario */
}
