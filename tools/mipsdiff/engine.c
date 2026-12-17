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
static const uint32_t g_boot_hooked[] = { 0x003fe700u, 0x003ff5b0u, 0x0040d110u, 0x0043f810u, 0x0043f9c8u, 0x0044b7b0u, 0x0044b610u, 0x004220d8u };      /* (0x004220d8: the SDK's DMA sync wrapper, which executes COP0: a logged stub on both sides, interp_hook) */
/* The addresses the RenderWare clean layer owns (the `// FUN_xxxxxxxx` markers of src/rwclean) that have a native in this build: a cold-start scenario's
 * native pass interprets the program and calls these as natives (g_hyb_active), so the clean code runs in the program's own boot with everything else retail. */
#define CLEAN_MAX 512
static uint32_t g_clean[CLEAN_MAX];
static unsigned g_nclean;
static int g_hyb_active;

/* Persona 3 FES (P4_ENGINE_P3=1, with the Persona 3 retail executable as the program): the same library at other addresses. The retail side of a scenario runs the Persona 3 twin
 * of every Persona 4 address a step names (the twin column of src/rwclean/facts/rw_inventory.tsv: byte-identical after address masking, except where the method says
 * otherwise); there is no native side (a Persona 3 run only records, P4_SCEN_DUMP, and its record is compared with a Persona 4 run of the same seeds). What a boot needs
 * besides the twins: the global pointer, the sky driver's three hardware entries (they answer TRUE) and the library's own libc (the port's logging memcpy/memset/sinf/cosf
 * are Persona 4 addresses: here the program's own run). Recorded from the Persona 3 program, not from a source: docs/rw_clean.md. */
static int g_p3;
#define P3_GP 0x007D2CF0u
static const uint32_t g_boot_hooked_p3[] = { 0x004e01b0u, 0x004e1060u, 0x004eebc0u };
static uint32_t g_twin[2400][2];
static unsigned g_ntwin;
/* The inventory's twin column is empty for a function whose bytes match several Persona 3 functions (norm-exact-ambiguous) or only a prefix of one. A function that sits right after
 * a function with a twin (the library keeps its source order, and the two programs link the same objects) has the twin right after that one, when the next row agrees: that
 * resolves the ambiguous ones by position (a Persona 3 twin found this way is a harness fact, not an inventory claim). */
static void load_twins(void) {
    static struct { uint32_t addr, size, twin; } rows[2400];
    unsigned nrows = 0;
    char path[900], line[600];
    const char *base = getenv("P4_MIPSDIFF_DIR") ? getenv("P4_MIPSDIFF_DIR") : "tools/mipsdiff";
    snprintf(path, sizeof path, "%s/../../src/rwclean/facts/rw_inventory.tsv", base);
    FILE *f = fopen(path, "r");
    g_ntwin = 0;
    while (f && fgets(line, sizeof line, f)) {
        char *col[10];
        unsigned n = 0;
        if (line[0] != 'p' || line[1] != '4') continue;
        for (char *p = line; n < 10; ) { col[n++] = p; p = strchr(p, '\t'); if (!p) break; *p++ = 0; }
        if (n < 8 || nrows >= sizeof rows / sizeof rows[0]) continue;
        rows[nrows].addr = (uint32_t)strtoul(col[1], NULL, 16); rows[nrows].size = (uint32_t)strtoul(col[2], NULL, 10); rows[nrows].twin = col[7][0] ? (uint32_t)strtoul(col[7], NULL, 16) : 0;
        nrows++;
    }
    if (f) fclose(f);
    for (unsigned i = 1; i < nrows; i++) {
        if (rows[i].twin || !rows[i - 1].twin || rows[i - 1].addr + rows[i - 1].size != rows[i].addr || !rows[i].size) continue;
        uint32_t cand = rows[i - 1].twin + rows[i - 1].size;
        if (i + 1 < nrows && rows[i + 1].twin && rows[i].addr + rows[i].size == rows[i + 1].addr && rows[i + 1].twin != cand + rows[i].size) continue;
        rows[i].twin = cand;
    }
    for (unsigned i = 0; i < nrows && g_ntwin < sizeof g_twin / sizeof g_twin[0]; i++) if (rows[i].twin) { g_twin[g_ntwin][0] = rows[i].addr; g_twin[g_ntwin][1] = rows[i].twin; g_ntwin++; }
}
static int p3_has_twin(uint32_t p4);
static uint32_t p3_twin(uint32_t p4) {
    /* twins the inventory has no row for (three 16-byte callbacks, 0x003E36C0's Persona 3 twin is longer than its own and the purge-all 0x003E1A70's is a norm-prefix: norm-prefix): found by calling them */
    static const uint32_t extra[][2] = { { 0x003e3800u, 0x004c6140u }, { 0x003e3810u, 0x004c6150u }, { 0x003e3820u, 0x004c6160u }, { 0x003e36c0u, 0x004c6000u }, { 0x003e1a70u, 0x004c43b0u } };
    for (unsigned i = 0; i < sizeof extra / sizeof extra[0]; i++) if (extra[i][0] == p4) return extra[i][1];
    if (!g_ntwin) load_twins();
    for (unsigned i = 0; i < g_ntwin; i++) if (g_twin[i][0] == p4) return g_twin[i][1];
    fprintf(stderr, "scenario: no Persona 3 twin of 0x%08x\n", p4);
    return p4;
}
static int p3_has_twin(uint32_t p4) {
    if (p4 < 0x003d0000u || p4 >= 0x003f0000u) return 0;
    if (p4 == 0x003e36c0u || p4 == 0x003e1a70u || (p4 >= 0x003e3800u && p4 <= 0x003e3820u && !(p4 & 0xf) )) return 1;
    if (!g_ntwin) load_twins();
    for (unsigned i = 0; i < g_ntwin; i++) if (g_twin[i][0] == p4) return 1;
    return 0;
}
/* the Persona 3 addresses of the engine data words a scenario's own stores name: the word the engine's open sets (what 0x004CA500 returns; Persona 4's 0x007648A8), and the
 * registry's entry list parameters are 0x007CDD50/54, which Persona 3's file holds as 0x40 and 1 like Persona 4's data; the harness reloads the file's segments after the port's
 * Persona 4 bss clear, ovdiff.c p3_reload_image) */
#define P3_OPEN_WORD 0x007CE928u
static uint32_t p3_data(uint32_t p4) { return p4 == 0x007648a8u ? P3_OPEN_WORD : p4; }
/* Clean functions that call callbacks the program registered (an object's plugin constructors: the engine modules' own open functions) stay retail in a cold start:
 * a native calls a callback through the port's function table, which holds the port's translation of the callee (it keeps module state in storage of its own), not
 * the retail code the interpreter runs, so the start-up would diverge for a reason that has nothing to do with the clean function. The warm scenarios run these
 * functions against host callbacks (S:registry), which both sides share. */
static const uint32_t g_hyb_retail[] = { 0x003e3b70u, 0x003e49a0u, 0x003ec590u, 0x003ec330u };      /* (0x003e49a0, _rwStringOpen: the port's table holds adapters for the program's strcpy and strcat, which differ from the retail words) */
static int hyb_retail(uint32_t a) { for (unsigned i = 0; i < sizeof g_hyb_retail / sizeof g_hyb_retail[0]; i++) if (g_hyb_retail[i] == a) return 1; return 0; }

/* The program's own strcpy and strcat (0x00442830, 0x00442428): the string function table the engine's start-up filled holds their addresses (the retail words), and the port has no
 * function at those addresses (crt_guard), so the native side could not call through the table. The harness gives the native side stand-ins for the same addresses (what the retail
 * code does: copy, append, return the destination), registered in the function table, so a call through the table behaves alike on both sides. */
static char *ovd_strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++)) {} return r; }
static char *ovd_strcat(char *d, const char *s) { char *r = d; while (*d) d++; while ((*d++ = *s++)) {} return r; }
static void ovd_register_crt_stand_ins(void) {
    p4_fn_register_sig(0x00442830u, (void *)ovd_strcpy, "ppp");
    p4_fn_register_sig(0x00442428u, (void *)ovd_strcat, "ppp");
}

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
            if (sscanf(line, "// FUN_%8x", &a) == 1 && find_native(a) && !hyb_retail(a) && g_nclean < CLEAN_MAX && !(find_sig(a) && strchr(find_sig(a)->args, '?'))) g_clean[g_nclean++] = a;      /* an aggregate boundary (_rwerror's variadic call) stays retail */
        }
        if (f) fclose(f);
    }
    if (d) closedir(d);
}

static int boot_hook(R5900 *c, uint32_t t, void *user) {
    if (g_p3 && (t == g_boot_hooked_p3[0] || t == g_boot_hooked_p3[1] || t == g_boot_hooked_p3[2])) { c->r[2] = 1; c->r[3] = 0; return 1; }
    if (g_p3) return interp_hook(c, t, user);
    if (t == 0x003fe700u || t == 0x003ff5b0u || t == 0x0040d110u) { c->r[2] = 1; c->r[3] = 0; return 1; }
    return interp_hook(c, t, user);
}

/* One interpreted call over the whole image. The hook serves host words (the boot allocator callbacks). Returns the R5900 status. */
static int boot_call(const char *what, uint32_t entry, const uint32_t a[8], uint32_t *v0) {
    R5900 *c = calloc(1, sizeof *c);
    c->vf[0][3] = 0x3F800000u;
    for (int i = 0; i < 8; i++) c->r[4 + i] = (uint64_t)(int64_t)(int32_t)a[i];     /* the EE passes eight arguments in registers */
    c->r[29] = STACK_TOP;
    c->r[28] = g_p3 ? P3_GP : 0x007690F0u;
    c->max_steps = 400000000ul;
    c->lo_pc = RAM_LO;
    c->hi_pc = RAM_HI;
    c->hook = boot_hook;
    static uint32_t hooked_buf[sizeof g_boot_hooked / sizeof g_boot_hooked[0] + CLEAN_MAX];
    c->hooked = g_p3 ? g_boot_hooked_p3 : g_boot_hooked;
    c->nhooked = g_p3 ? sizeof g_boot_hooked_p3 / sizeof g_boot_hooked_p3[0] : sizeof g_boot_hooked / sizeof g_boot_hooked[0];
    if (g_hyb_active && !g_p3) {      /* the clean functions run as natives wherever the interpreted program calls them */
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
    g_p3 = getenv("P4_ENGINE_P3") != NULL;
    g_pool = BOOT_BASE;
    g_pool_end = BOOT_END;
    g_pool_maxblock = BOOT_END - BOOT_BASE;
    uint32_t mf = pool_alloc(64);
    ov_install_slots((uint32_t *)GH(mf));
    uint32_t v0 = 0;
    uint32_t a[8] = { mf, 0, BOOT_RES_ARENA, 0, 0, 0, 0, 0 };
    int rc = boot_call("RwEngineInit", g_p3 ? p3_twin(0x003e8c60u) : 0x003e8c60u, a, &v0);
    if (rc != R5900_OK) return 1;
    uint32_t op = pool_alloc(16);     /* the game's engine open parameters: one zero word */
    uint32_t b[8] = { op, 0, 0, 0, 0, 0, 0, 0 };
    rc = boot_call("RwEngineOpen", g_p3 ? p3_twin(0x003e8b10u) : 0x003e8b10u, b, &v0);
    if (rc != R5900_OK) return 1;
    uint32_t z[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    rc = boot_call("RwEngineStart", g_p3 ? p3_twin(0x003e8a50u) : 0x003e8a50u, z, &v0);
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
    g_p3 = getenv("P4_ENGINE_P3") != NULL;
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
typedef struct { uint32_t addr, a[8], v0; int hyb; uint32_t err[2]; unsigned nlog; } SStep;      /* hyb: the native pass interprets the program with the clean functions as natives (cold-start scenarios) */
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

/* a byte of the scenario's memory (a store of the whole word it sits in) */
static void scen_poke_byte(uint32_t at, uint32_t b) {
    uint32_t w = *(uint32_t *)GH(at & ~3u), sh = 8 * (at & 3u);
    scen_poke(at & ~3u, (w & ~(0xffu << sh)) | ((b & 0xffu) << sh));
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
    if (st->addr == SCEN_STORE) { *(uint32_t *)GH(g_p3 ? p3_data(st->a[0]) : st->a[0]) = st->a[1]; st->v0 = 0; st->err[0] = *(uint32_t *)GH(0x0088740cu); st->err[1] = *(uint32_t *)GH(0x00887410u); return R5900_OK; }      /* the program's own store (not a call) */
    uint32_t args[8];
    memcpy(args, st->a, sizeof args);
    if (g_p3) for (unsigned i = 0; i < 8; i++) if (p3_has_twin(args[i])) args[i] = p3_twin(args[i]);      /* the program's default callbacks as data */
    if (g_p3) for (unsigned i = 0; i < 8; i++) {      /* the engine's statics and descriptors a step names (the engine block, a plugin registry) sit at their Persona 3 addresses */
        if (args[i] >= 0x00700000u && args[i] < 0x00780000u) args[i] += 0x6A080u;
        else if (args[i] >= 0x00880000u && args[i] < 0x00890000u) args[i] += 0xD8D90u;
    }
    int rc = boot_call("scenario", g_p3 ? p3_twin(st->addr) : st->addr, args, &v0);
    st->v0 = v0;
    st->err[0] = *(uint32_t *)GH(0x0088740cu); st->err[1] = *(uint32_t *)GH(0x00887410u);      /* the error module's two words after the call (P4_SCEN_ERRSTEP) */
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
    if ((g_p3 || getenv("P4_SCEN_P3_SUBSET")) && st->addr != SCEN_STORE && st->addr < 0x00400000u && !p3_has_twin(st->addr)) return 0;      /* a function only Persona 4's program links (RwFrameCount) is left out of a Persona 3 run, and of the Persona 4 run it is compared with (P4_SCEN_P3_SUBSET) */
    g_nsteps++;
    if (scen_oracle_call(st) != R5900_OK) { snprintf(why, whysz, "retail stopped at step %u (0x%08x)", s, st->addr); return -1; }
    st->nlog = g_nlog;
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
        else if (k < 90) { st->addr = 0x003e1a70u; }
        else if (k < 92) { st->addr = 0x003e18c0u; st->a[0] = lists[L].ptr; st->a[1] = ov_word(ov_cb5_fns[0][rnd() % 4], "iiiii"); st->a[2] = SCEN_DESC + 0x40u * (rnd() % 16); }      /* for every entry in use: a callback that returns something (none frees) */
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


/* ---------------------------------------------------------------- the plugin registry scenario
 *
 * Registries (six words each) in compared memory, plugins added with callbacks of every arity and result (the host callbacks of ovdiff.c: ov_cb5_body logs the
 * arguments and returns the first, second, third or fourth argument, -5, skips or writes on a stream), stream callbacks attached, the registered offsets asked for,
 * objects initialised, destroyed, copied, sized, asked for their rights, and extension chunks read, skipped and written on memory streams; the plugins can only be
 * added while the engine's open word (0x007648A8) is 0, so the scenario stores 0 into it first (a program adds plugins before the engine's open) and the program's
 * own store of 1 comes after some steps (adds then fail with core error 0x80000017); the module's close and open (every entry given back, every registry reset) come
 * in between. The ids are drawn from a small set, so duplicate ids, unknown ids and plugins found by a data chunk's type all happen. */
#define PR_REG(k) (SB + 0x10000u + 0x20u * (k))
#define PR_OBJ(k) (SB + 0x12000u + 0x400u * (k))
#define PR_NREG 3
#define PR_OPEN_WORD 0x007648a8u

extern void *RwStreamSkip(void *stream, uint32_t length);
extern void *RwStreamWrite(void *stream, const void *buffer, uint32_t length);

static uint32_t ov_cb5_body(unsigned arity, unsigned kind, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e) {
    uint32_t args[4] = { a, b, c, d }, more[4] = { e, 0, 0, 0 };
    log_call(0xFFFF0010u + 0x10u * (arity - 2) + kind, args, (1u << (arity > 4 ? 4 : arity)) - 1);
    if (arity == 5) log_call(0xFFFF0050u + kind, more, 1);
    switch (kind) {
    case 0: return a;
    case 1: return b;
    case 2: return c;
    case 3: return (uint32_t)-5;
    case 4: return d;
    case 5: { void *r = RwStreamSkip(GH(a), b); return r ? GA(r) : 0; }
    default: { void *r = RwStreamWrite(GH(a), GH(SB_SRC), b > 0x20 ? 0x20 : b); return r ? GA(r) : 0; }
    }
}

/* a callback word for a role (0 construct, 1 destruct, 2 copy, 3 read, 4 write, 5 size, 6 always, 7 rights): none, the program's own default function, or a host callback */
static uint32_t pr_pick_cb(unsigned role) {
    static const unsigned arity[8] = { 3, 3, 4, 5, 5, 3, 3, 4 };
    static const unsigned kinds[8][6] = { { 0, 1, 2, 3, 0, 1 }, { 0, 1, 2, 3, 0, 1 }, { 0, 1, 2, 3, 4, 0 }, { 0, 1, 2, 3, 4, 5 }, { 0, 1, 2, 3, 4, 6 }, { 0, 1, 2, 3, 0, 1 }, { 0, 1, 2, 3, 0, 1 }, { 0, 1, 2, 3, 4, 0 } };
    uint32_t r = rnd() % 100;
    if (r < 18) return 0;
    if (role < 3 && r < 30) return 0x003e3800u + 0x10u * role;
    uint32_t k = kinds[role][rnd() % 6];
    if (role == 3 && (rnd() % 3)) k = 5;      /* mostly skip: the data stays in step */
    if (role == 4 && (rnd() % 3)) k = 6;
    if (role == 5 && (rnd() % 3)) k = 1 + rnd() % 2;      /* sizes that are small positive numbers */
    return ov_word(ov_cb5_fns[arity[role] - 2][k], "iiiii");
}

static int scen_gen_registry(unsigned nsteps, char *why, size_t whysz) {
    static const uint32_t sizes[] = { 0, 1, 3, 4, 8, 0x10, 0x24, 0x40, 4, 8, 0x100, 0x7fffffffu, 0x80000000u, 0xfffffff0u, 0x30, 0x1c },
                          s0s[] = { 0, 0x10, 0x34, 0x90, 0x12c, 0x268, 0x530 }, maxes[] = { 0x40, 0x100, 0x400, 0x4000, 0x7fffffffu, 0xc0, 0x90 },
                          ids[] = { 0x100, 0x101, 0x102, 0x103, 0x104, 0x105, 0x2f, 0x1c, 0x37, 0 }, versions[] = { 0x35000, 0x36000, 0x37002, 0x37002, 0x37002, 0x34fff, 0x37003 },
                          sub_lens[] = { 0, 4, 8, 0x10, 0x20, 0, 0xc, 0x14 };
    uint32_t added[24];        /* the ids added so far */
    unsigned nadd = 0, nrs = 0, nws = 0, nopen_rs = 0;
    uint32_t rs[6], ws[2];
    if (!g_gen_keep) g_nsteps = 0;
    /* registries and objects */
    for (unsigned k = 0; k < PR_NREG; k++) {
        if (!g_gen_keep) {      /* (a cold start has set the registries up before this scenario) */
            uint32_t s0 = (rnd() % 4) ? pick(s0s, 7) : 4 * (rnd() % 0x40);
            scen_poke(PR_REG(k), s0); scen_poke(PR_REG(k) + 4, (rnd() % 6) ? s0 : rnd() % 0x400); scen_poke(PR_REG(k) + 8, (rnd() % 5) ? pick(maxes, 7) : s0 + 4 * (rnd() % 16));
            scen_poke(PR_REG(k) + 12, rnd() % 3 == 0); scen_poke(PR_REG(k) + 16, 0); scen_poke(PR_REG(k) + 20, (rnd() % 4) ? 0 : PR_OBJ(k) + 0x100);      /* an empty registry's last word may hold a stale pointer (a cold start's garbage): it is never followed */
        }
        for (unsigned w = 0; w < 16; w++) scen_poke(PR_OBJ(k) + 4 * w, (rnd() % 4) ? 0 : rnd());
    }
    /* data for six read streams: an extension chunk of plugin chunks, some with another chunk before it, some cut short or with a wrong length */
    for (unsigned k = 0; k < 6; k++) {
        uint32_t at = SB_DATA(k);
        unsigned w = 0;
        if (rnd() % 4 == 0) { scen_poke(at + 4 * w, 1 + rnd() % 2); scen_poke(at + 4 * w + 4, 8); scen_poke(at + 4 * w + 8, stamp_of(0x36000, 0)); w += 3; scen_poke(at + 4 * w++, rnd()); scen_poke(at + 4 * w++, rnd()); }
        unsigned ext = w;
        w += 3;
        uint32_t total = 0;
        unsigned nsub = rnd() % 7;
        for (unsigned c = 0; c < nsub && w < 0xb0; c++) {
            uint32_t ty = (rnd() % 8) ? pick(ids, 10) : rnd(), ln = (rnd() % 8) ? pick(sub_lens, 8) : rnd() % 0x80;
            scen_poke(at + 4 * w, ty); scen_poke(at + 4 * w + 4, ln); scen_poke(at + 4 * w + 8, stamp_of(pick(versions, 7), rnd() % 0x10000)); w += 3;
            for (uint32_t b = 0; b < (ln + 3) / 4 && w < 0xff; b++) scen_poke(at + 4 * w++, rnd());
            total += 12 + ln;
        }
        uint32_t lenword = (rnd() % 8) ? total : (rnd() % 2 ? total + 4 * (rnd() % 6) : rnd() % 0x80);
        scen_poke(at + 4 * ext, (rnd() % 10) ? 3 : 4); scen_poke(at + 4 * ext + 4, lenword); scen_poke(at + 4 * ext + 8, stamp_of(pick(versions, 7), rnd() % 0x10000));
        while (w < 0x100) scen_poke(at + 4 * w++, rnd());
        scen_poke(SB_DESC(k), at); scen_poke(SB_DESC(k) + 4, (rnd() % 6) ? 4 * w : 4 * (ext + 3 + rnd() % 20));
    }
    for (unsigned w = 0; w < 32; w++) scen_poke(SB_SRC + 4 * w, rnd());
    scen_poke(SB_DESC(6), 0); scen_poke(SB_DESC(6) + 4, 0); scen_poke(SB_DESC(7), 0); scen_poke(SB_DESC(7) + 4, 0);
    unsigned flip = nsteps / 4 + rnd() % (nsteps / 2 + 1);
    int opened = 0;
    SStep *st = &g_steps[g_nsteps];
    memset(st, 0, sizeof *st);
    st->addr = SCEN_STORE; st->a[0] = PR_OPEN_WORD; st->a[1] = 0;
    if (scen_commit(st, 0, why, whysz)) return -1;
    for (unsigned s = 0; s < nsteps && g_nsteps + 6 < SCEN_MAX; s++) {
        st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        uint32_t k = rnd() % 100, R = PR_REG(rnd() % PR_NREG), O = PR_OBJ(rnd() % PR_NREG), id = nadd && (rnd() % 5) ? added[rnd() % nadd] : pick(ids, 10);
        int addid = 0;
        if (!opened && s >= flip) {
            st->addr = SCEN_STORE; st->a[0] = PR_OPEN_WORD; st->a[1] = 1;
            if (scen_commit(st, s, why, whysz)) return -1;
            opened = 1;
            continue;
        }
        if (!opened && s < nsteps / 3 && (rnd() % 100) < 55) k = rnd() % 30;
        if (k < 22) { st->addr = 0x003e3870u; st->a[0] = R; st->a[1] = pick(sizes, 16); st->a[2] = id; st->a[3] = pr_pick_cb(0); st->a[4] = pr_pick_cb(1); st->a[5] = pr_pick_cb(2); addid = 1; }
        else if (k < 30) { st->addr = 0x003e3020u; st->a[0] = R; st->a[1] = id; st->a[2] = pr_pick_cb(3); st->a[3] = pr_pick_cb(4); st->a[4] = pr_pick_cb(5); }
        else if (k < 36) { st->addr = 0x003e3070u; st->a[0] = R; st->a[1] = id; st->a[2] = pr_pick_cb(6); }
        else if (k < 42) { st->addr = 0x003e30c0u; st->a[0] = R; st->a[1] = id; st->a[2] = pr_pick_cb(7); }
        else if (k < 47) { st->addr = 0x003e3830u; st->a[0] = R; st->a[1] = id; }
        else if (k < 54) { st->addr = 0x003e3b70u; st->a[0] = R; st->a[1] = O; }
        else if (k < 59) { st->addr = 0x003e3c20u; st->a[0] = R; st->a[1] = O; }
        else if (k < 64) { st->addr = 0x003e3c90u; st->a[0] = R; st->a[1] = O; st->a[2] = PR_OBJ((rnd() + 1) % PR_NREG); }
        else if (k < 69) { st->addr = 0x003e3370u; st->a[0] = R; st->a[1] = O; }
        else if (k < 74) { st->addr = 0x003e32f0u; st->a[0] = R; st->a[1] = id; st->a[2] = O; st->a[3] = rnd(); }
        else if (k < 83) {
            if (!nrs || (nrs < 6 && nopen_rs < 6 && rnd() % 3 == 0)) {
                st->addr = 0x003e2f60u; st->a[0] = 3; st->a[1] = 1; st->a[2] = SB_DESC(nopen_rs++);
                if (scen_commit(st, s, why, whysz)) return -1;
                if (st->v0 && nrs < 6) rs[nrs++] = st->v0;
                continue;
            }
            st->addr = 0x003e3110u; st->a[0] = R; st->a[1] = rs[rnd() % nrs]; st->a[2] = O;
        }
        else if (k < 87) {
            if (!nrs) continue;
            st->addr = 0x003e3560u; st->a[0] = R; st->a[1] = rs[rnd() % nrs];
        }
        else if (k < 94) {
            if (!nws || (nws < 2 && rnd() % 2)) {
                st->addr = 0x003e2f60u; st->a[0] = 3; st->a[1] = 2; st->a[2] = SB_DESC(6 + nws);
                if (scen_commit(st, s, why, whysz)) return -1;
                if (st->v0 && nws < 2) ws[nws++] = st->v0;
                continue;
            }
            st->addr = 0x003e33f0u; st->a[0] = R; st->a[1] = ws[rnd() % nws]; st->a[2] = O;
        }
        else if (k < 97) {
            /* the module's close (every entry back to the list, every registry reset) and open */
            st->addr = 0x003e36c0u;
            if (scen_commit(st, s, why, whysz)) return -1;
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003e3630u;
            if (scen_commit(st, s, why, whysz)) return -1;
            nadd = 0;
            continue;
        }
        else {
            if (!nws) continue;
            unsigned q = rnd() % nws;
            st->addr = 0x003e2e40u; st->a[0] = ws[q]; st->a[1] = SB + 0xa000u + 0x20u * s;
            if (scen_commit(st, s, why, whysz)) return -1;
            ws[q] = ws[--nws];
            continue;
        }
        if (scen_commit(st, s, why, whysz)) return -1;
        if (addid && nadd < 24) added[nadd++] = id;
    }
    return 0;
}

/* the cold-start registry scenario's plugins: between the program's RwEngineInit and RwEngineOpen (the gate word is 0 there) */
static int scen_gen_registry_pre(unsigned nsteps, char *why, size_t whysz) {
    static const uint32_t ids[] = { 0x100, 0x101, 0x102, 0x103 };
    (void)nsteps;
    for (unsigned k = 0; k < PR_NREG; k++) { scen_poke(PR_REG(k), 0x10 * k); scen_poke(PR_REG(k) + 4, 0x10 * k); scen_poke(PR_REG(k) + 8, 0x400); scen_poke(PR_REG(k) + 12, 0); scen_poke(PR_REG(k) + 16, 0); scen_poke(PR_REG(k) + 20, 0); }
    unsigned n = 1 + rnd() % 5;
    for (unsigned s = 0; s < n; s++) {
        SStep *st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        st->addr = 0x003e3870u; st->a[0] = PR_REG(rnd() % PR_NREG); st->a[1] = 4 * (1 + rnd() % 8); st->a[2] = ids[rnd() % 4]; st->a[3] = pr_pick_cb(0); st->a[4] = pr_pick_cb(1); st->a[5] = pr_pick_cb(2);
        if (scen_commit(st, s, why, whysz)) return -1;
    }
    return 0;
}

/* ---------------------------------------------------------------- the frame scenario
 *
 * Frames made by the program's own RwFrameCreate (the free list of the frame module), joined into hierarchies and taken apart again, changed (translate, transform,
 * identity), synchronised (the LTM read, the dirty list, the per-object sync callbacks), cloned, counted, walked and destroyed, with fake objects (0x14-byte records
 * whose sync callback is the harness's logging function) put on and taken off frames. Matrices and vectors come from compared memory (their padding words and flags
 * random too). A step that would make the retail code follow a NULL (removing a frame that has no parent, a cycle) is not generated. */
#define FR_V(k) (SB + 0x30000u + 0x10u * (k))
#define FR_M(k) (SB + 0x31000u + 0x40u * (k))
#define FR_OBJ(k) (SB + 0x32000u + 0x20u * (k))
#define FR_MAXF 12
#define FR_NOBJ 4
static uint32_t fr_w(uint32_t a) { return *(uint32_t *)GH(a); }
static int fr_under(uint32_t top, uint32_t f) {      /* f is top or below it */
    for (unsigned d = 0; f && d < 64; d++, f = fr_w(f + 4)) if (f == top) return 1;
    return 0;
}
static unsigned fr_collect(uint32_t f, uint32_t *out, unsigned n, unsigned max) {      /* f and everything below it */
    if (n < max) out[n++] = f;
    for (uint32_t c = fr_w(f + 0x98); c && n < max; c = fr_w(c + 0x9c)) n = fr_collect(c, out, n, max);
    return n;
}
static int fr_in(const uint32_t *v, unsigned n, uint32_t x) { for (unsigned i = 0; i < n; i++) if (v[i] == x) return 1; return 0; }

static int scen_gen_frame(unsigned nsteps, char *why, size_t whysz) {
    static const uint32_t combines[] = { 0, 1, 2, 1, 2 };
    uint32_t alive[FR_MAXF * 2];
    unsigned nal = 0;
    uint32_t cbok = ov_word((void *)ov_cb, "iiiii"), cb0 = ov_word((void *)ov_cb0, "iiiii");
    /* operands of moderate size (a random 32-bit word has an exponent that overflows after a few products, where the matrix code's own special-float differences begin: docs/rw_clean.md, math) */
    for (unsigned k = 0; k < 6; k++) for (unsigned w = 0; w < 4; w++) scen_poke(FR_V(k) + 4 * w, (rnd() % 5) == 0 ? ((rnd() & 0x807fffffu) | ((120u + rnd() % 14) << 23)) : (rnd() % 3) == 0 ? 0 : 0x3f800000u + 0x00100000u * (rnd() % 12) + (rnd() & 0xfffff));
    for (unsigned k = 0; k < 4; k++) {
        for (unsigned w = 0; w < 16; w++) scen_poke(FR_M(k) + 4 * w, (rnd() % 3) == 0 ? 0 : (rnd() % 8) == 0 ? ((rnd() & 0x807fffffu) | ((120u + rnd() % 14) << 23)) : 0x3f000000u + 0x00200000u * (rnd() % 8) + (rnd() & 0x7fffff));
        scen_poke(FR_M(k) + 12, rnd() % 4);
    }
    for (unsigned k = 0; k < FR_NOBJ; k++) {
        scen_poke(FR_OBJ(k), 0x01 | (rnd() % 4) << 8); scen_poke(FR_OBJ(k) + 4, 0); scen_poke(FR_OBJ(k) + 8, rnd()); scen_poke(FR_OBJ(k) + 12, rnd());
        scen_poke(FR_OBJ(k) + 16, (rnd() % 8) ? cbok : 0);
    }
    if (getenv("P4_SCEN_PRINT")) { for (unsigned k = 0; k < 6; k++) for (unsigned w = 0; w < 4; w++) fprintf(stderr, "  poke %x %x%c", FR_V(k) + 4 * w, fr_w(FR_V(k) + 4 * w), 10); for (unsigned k = 0; k < 4; k++) for (unsigned w = 0; w < 16; w++) fprintf(stderr, "  poke %x %x%c", FR_M(k) + 4 * w, fr_w(FR_M(k) + 4 * w), 10); }
    if (!g_gen_keep) g_nsteps = 0;
    for (unsigned s = 0; s < nsteps && g_nsteps + 6 < SCEN_MAX; s++) {
        SStep *st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        uint32_t k = rnd() % 100;
        uint32_t A = nal ? alive[rnd() % nal] : 0, B = nal ? alive[rnd() % nal] : 0, O = FR_OBJ(rnd() % FR_NOBJ);
        int created = 0, destroyed = 0, hier = 0, cloned = 0;
        if (nal < 2 || (k < 14 && nal < FR_MAXF)) { st->addr = 0x003e9320u; created = 1; }
        else if (k < 24) { if (!A || !B || A == B || fr_under(B, A)) continue; st->addr = 0x003e9830u; st->a[0] = A; st->a[1] = B; }
        else if (k < 29) { if (!A || !B || A == B || fr_under(B, A)) continue; st->addr = 0x003e9760u; st->a[0] = A; st->a[1] = B; }
        else if (k < 34) { if (!A || !fr_w(A + 4)) continue; st->addr = 0x003e99a0u; st->a[0] = A; }
        else if (k < 42) { st->addr = 0x003e9700u; st->a[0] = A; }
        else if (k < 46) { st->addr = 0x003e9680u; st->a[0] = A; }
        else if (k < 50) { st->addr = 0x003ed7e0u; }
        else if (k < 56) { st->addr = 0x003e9c10u; st->a[0] = A; st->a[1] = FR_V(rnd() % 6); st->a[2] = combines[rnd() % 5]; }
        else if (k < 61) { st->addr = 0x003e9cb0u; st->a[0] = A; st->a[1] = FR_M(rnd() % 4); st->a[2] = combines[rnd() % 5]; }
        else if (k < 64) { st->addr = 0x003e9df0u; st->a[0] = A; }
        else if (k < 67) { st->addr = 0x003e9750u; st->a[0] = A; }
        else if (k < 70) { st->addr = 0x003e9b60u; st->a[0] = A; }
        else if (k < 73) { st->addr = 0x003e9af0u; st->a[0] = A; st->a[1] = (rnd() % 3) ? cbok : cb0; st->a[2] = rnd() % 0x100; }
        else if (k < 78) { st->addr = 0x003efd20u; st->a[0] = O; st->a[1] = (rnd() % 6) ? A : 0; }
        else if (k < 82) { st->addr = 0x003efda0u; st->a[0] = O; }
        else if (k < 86) { if (!A || fr_w(A + 4) || nal + 8 > FR_MAXF) continue; st->addr = 0x003e90f0u; st->a[0] = A; cloned = 1; }
        else if (k < 88) { st->addr = 0x003e9cb0u; st->a[0] = A; st->a[1] = FR_M(rnd() % 4); st->a[2] = combines[rnd() % 5]; }      /* (RwFrameRotate takes a float: its steps need the FPU argument registers, which a scenario step does not set; the random-argument list covers it) */
        else if (k < 91) { destroyed = 1; st->addr = 0x003e9390u; st->a[0] = A; if (!A) continue; }
        else if (k < 95) { hier = 1; st->addr = 0x003e95c0u; st->a[0] = A; if (!A || fr_w(A + 4)) continue; }      /* a hierarchy that has a parent would leave the parent's child list pointing at freed frames (retail's later walks of it are undefined) */
        else if (k < 97) { st->addr = 0x003e9240u; st->a[0] = A; }
        else {      /* the frame module closed (its free list gone, every frame with it) and opened again */
            st->addr = 0x003e8e60u; st->a[0] = 0x8872e0u; st->a[1] = 0x164; st->a[2] = 4;
            if (scen_commit(st, s, why, whysz)) return -1;
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003e8dc0u; st->a[0] = 0x8872e0u; st->a[1] = 0x164; st->a[2] = 4;
            if (scen_commit(st, s, why, whysz)) return -1;
            nal = 0;
            continue;
        }
        uint32_t sub[FR_MAXF * 2];
        unsigned nsub = (destroyed || hier || cloned) && A ? fr_collect(A, sub, 0, FR_MAXF * 2) : 0;
        if (scen_commit(st, s, why, whysz)) return -1;
        if (created && st->v0 && nal < FR_MAXF * 2) alive[nal++] = st->v0;
        if (hier || destroyed) {      /* a destroyed frame leaves its children with a root that is gone (retail never asks them for an LTM again): they leave with it */
            for (unsigned q = 0; q < nal; ) if (fr_in(sub, nsub, alive[q])) alive[q] = alive[--nal]; else q++;
        }
        if (cloned && st->v0) {      /* the clone's frames join; the program purges the links at once */
            uint32_t cl[FR_MAXF * 2];
            unsigned ncl = fr_collect(st->v0, cl, 0, FR_MAXF * 2);
            for (unsigned q = 0; q < ncl && nal < FR_MAXF * 2; q++) alive[nal++] = cl[q];
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003e9140u; st->a[0] = A;
            if (scen_commit(st, s, why, whysz)) return -1;
        }
        (void)cb0;
    }
    return 0;
}

/* ---------------------------------------------------------------- the frame-list scenario
 *
 * Hierarchies of frames built by the program (RwFrameCreate, RwFrameAddChild), a frame list made from a root (_rwFrameListInitialize), its size, its search, its
 * write to a memory stream, the read of what was written (the outer chunk header skipped, as the program's clump reader does) into a second list, and the read of
 * struct chunks the generator wrote itself (entries with matrices around the orthonormality thresholds, parents named by index, short or missing extension chunks,
 * odd versions and counts). Everything the frames' matrices, flags, links and the allocator and stream calls do is compared. */
#define FL_LIST(k) (SB + 0x40000u + 0x10u * (k))
#define FL_DESC(k) (SB + 0x40200u + 0x10u * (k))
#define FL_REC(k) (SB + 0x40400u + 0x10u * (k))
#define FL_DATA(k) (SB + 0x41000u + 0x400u * (k))
#define FL_MAXF 14

static uint32_t fl_f2u(float f) { union { float f; uint32_t u; } c; c.f = f; return c.u; }

/* a list is fit to be written when every frame's parent, if it is in the list, comes before it (frames joined or moved since the list was made can break that, and the reader of such data follows a later index) */
static int fl_fit(uint32_t list) {
    uint32_t arr = fr_w(list), n = fr_w(list + 4);
    if (n > 3) return 0;      /* more (and the frame plugins' chunks) would grow the memory stream past its first 0x200 bytes: the harness's realloc stand-in does not keep what was written (the stream core's own scenarios cover the growth) */
    for (uint32_t i = 0; i < n && i < 64; i++) {
        uint32_t par = fr_w(fr_w(arr + 4 * i) + 4);
        for (uint32_t j = i; j < n && par; j++) if (fr_w(arr + 4 * j) == par) return 0;
    }
    return 1;
}

static int scen_gen_framelist(unsigned nsteps, char *why, size_t whysz) {
    uint32_t fr[FL_MAXF];
    unsigned nf = 0, nlist = 0, ndesc = 0, nsynth = 0;
    uint32_t listf[6];       /* the frames' list slots in use: 1 when the slot holds a list */
    int listok[6] = { 0, 0, 0, 0, 0, 0 };
    static const uint32_t versions[] = { 0x37002, 0x37002, 0x37002, 0x36000, 0x35000, 0x34fff, 0x37003, 0x30000 };
    if (!g_gen_keep) g_nsteps = 0;
    (void)listf;
    for (unsigned s = 0; s < nsteps && g_nsteps + 8 < SCEN_MAX; s++) {
        SStep *st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        uint32_t k = rnd() % 100;
        uint32_t A = nf ? fr[rnd() % nf] : 0, B = nf ? fr[rnd() % nf] : 0;
        if (nf < 3 || (k < 20 && nf < 10)) {
            st->addr = 0x003e9320u;
            if (scen_commit(st, s, why, whysz)) return -1;
            if (st->v0 && nf < FL_MAXF) fr[nf++] = st->v0;
            continue;
        }
        if (k < 40) {      /* a link (never a cycle) */
            if (!A || !B || A == B || fr_under(B, A)) continue;
            st->addr = 0x003e9830u; st->a[0] = A; st->a[1] = B;
            if (scen_commit(st, s, why, whysz)) return -1;
            continue;
        }
        if (k < 50) {      /* a matrix of one frame */
            static const uint32_t pos[][3] = { { 0x3f800000u, 0x40000000u, 0x40400000u }, { 0xbf800000u, 0, 0x41200000u }, { 0x3dcccccdu, 0x3dcccccdu, 0x3dcccccdu } };
            static unsigned vn;
            uint32_t v = SB + 0x44000u + 0x10u * (vn++ % 400);      /* every use has a vector of its own: a store replayed at the start of the native pass must not meet another value */
            const uint32_t *p = pos[rnd() % 3];
            scen_poke(v, p[0]); scen_poke(v + 4, p[1]); scen_poke(v + 8, p[2]);
            st->addr = 0x003e9c10u; st->a[0] = A; st->a[1] = v; st->a[2] = 2;
            if (scen_commit(st, s, why, whysz)) return -1;
            continue;
        }
        if (k < 62 && nlist < 6) {      /* a list from a root */
            uint32_t root = A;
            while (fr_w(root + 4)) root = fr_w(root + 4);
            st->addr = 0x003e5830u; st->a[0] = FL_LIST(nlist); st->a[1] = (rnd() % 4) ? root : A;
            if (scen_commit(st, s, why, whysz)) return -1;
            if (st->v0) listok[nlist] = 1;
            nlist++;
            continue;
        }
        if (k < 70 && nlist) { unsigned q = rnd() % nlist; if (!listok[q]) continue; st->addr = 0x003e5a30u; st->a[0] = FL_LIST(q); if (scen_commit(st, s, why, whysz)) return -1; continue; }
        if (k < 76 && nlist) { unsigned q = rnd() % nlist; if (!listok[q]) continue; st->addr = 0x003e5990u; st->a[0] = FL_LIST(q); st->a[1] = (rnd() % 3) ? 0 : 0x01a09999u; if (scen_commit(st, s, why, whysz)) return -1; continue; }
        if (k < 88 && nlist && ndesc < 5) {      /* write a list, then read it back into a fresh list */
            unsigned q = rnd() % nlist;
            if (!listok[q] || nlist >= 6 || !fl_fit(FL_LIST(q))) continue;
            uint32_t d = FL_DESC(ndesc), rec = FL_REC(ndesc);
            scen_poke(d, 0); scen_poke(d + 4, 0);
            ndesc++;
            st->addr = 0x003e2f60u; st->a[0] = 3; st->a[1] = 2; st->a[2] = d;
            if (scen_commit(st, s, why, whysz)) return -1;
            uint32_t w = st->v0;
            if (!w) continue;
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003e5ae0u; st->a[0] = FL_LIST(q); st->a[1] = w;
            if (scen_commit(st, s, why, whysz)) return -1;
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003e2e40u; st->a[0] = w; st->a[1] = rec;
            if (scen_commit(st, s, why, whysz)) return -1;
            if (getenv("P4_SCEN_PRINT")) { fprintf(stderr, "  list %u:", q); for (uint32_t i = 0; i < fr_w(FL_LIST(q) + 4) && i < 16; i++) { uint32_t fm = fr_w(fr_w(FL_LIST(q)) + 4 * i); fprintf(stderr, " %x(parent %x flags %x rows %x %x %x | %x %x %x)", fm, fr_w(fm + 4), fr_w(fm + 0x1c), fr_w(fm + 0x10), fr_w(fm + 0x14), fr_w(fm + 0x18), fr_w(fm + 0x20), fr_w(fm + 0x24), fr_w(fm + 0x28)); } fputc(10, stderr); }
            if (getenv("P4_SCEN_PRINT")) { fprintf(stderr, "  written (length %u):", fr_w(rec + 4)); for (unsigned q = 0; q < fr_w(rec + 4) / 4 && q < 400; q++) fprintf(stderr, " %x", fr_w(fr_w(rec) + 4 * q)); fputc(10, stderr); }
            /* the data the stream gave back: a read stream over it (the descriptor's words are the record's: block and length) */
            uint32_t rd = FL_DESC(ndesc);
            ndesc++;
            scen_poke(rd, fr_w(rec)); scen_poke(rd + 4, fr_w(rec + 4));
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003e2f60u; st->a[0] = 3; st->a[1] = 1; st->a[2] = rd;
            if (scen_commit(st, s, why, whysz)) return -1;
            uint32_t rs = st->v0;
            if (!rs) continue;
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003e2ce0u; st->a[0] = rs; st->a[1] = 12;      /* the frame-list chunk's header */
            if (scen_commit(st, s, why, whysz)) return -1;
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003e5df0u; st->a[0] = rs; st->a[1] = FL_LIST(nlist);
            if (scen_commit(st, s, why, whysz)) return -1;
            if (st->v0) {
                listok[nlist] = 1;
                for (int i = 0; i < (int)fr_w(FL_LIST(nlist) + 4) && nf < FL_MAXF; i++) fr[nf++] = fr_w(fr_w(FL_LIST(nlist)) + 4 * i);
            }
            nlist++;
            continue;
        }
        if (k < 96 && nlist < 6 && ndesc < 5 && nsynth < 4) {      /* a struct chunk the generator wrote */
            uint32_t at = FL_DATA(nsynth), nfr = (rnd() % 12) ? 1 + rnd() % 5 : rnd() % 3, w = 0;
            uint32_t ver = versions[rnd() % 8];
            scen_poke(at, 1); scen_poke(at + 4, 4 + 56 * nfr); scen_poke(at + 8, stamp_of(ver, 0x37)); w = 3;
            scen_poke(at + 4 * w++, (rnd() % 20) ? nfr : rnd() % 8);
            for (uint32_t i = 0; i < nfr; i++) {
                static const float axes[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
                /* a rotation about one axis, or a scale, perturbed around the thresholds */
                float row[9], sc = 1.0f + 0.0125f * (int)(rnd() % 9) - 0.05f, sk = (rnd() % 4) ? 0.0f : 0.03f * (int)(rnd() % 5);
                for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) row[3 * r + c] = axes[r][c] * ((rnd() % 3) ? 1.0f : sc);
                row[1] += sk; row[3] += (rnd() % 5) ? 0.0f : 0.02f * (int)(rnd() % 5);
                if (rnd() % 11 == 0) row[rnd() % 9] = (float)(int)(rnd() % 5) - 2.0f;
                for (int c = 0; c < 9; c++) scen_poke(at + 4 * w++, fl_f2u(row[c]));
                for (int c = 0; c < 3; c++) scen_poke(at + 4 * w++, (rnd() % 3) ? fl_f2u((float)(int)(rnd() % 9) - 4.0f) : rnd());
                scen_poke(at + 4 * w++, (rnd() % 6 == 0 || i == 0) ? (uint32_t)-1 : rnd() % i);      /* a parent comes before its child (a later or the entry's own index sends retail into an endless walk) */
                scen_poke(at + 4 * w++, rnd() % 5 == 0 ? rnd() : 0x20003u);
            }
            uint32_t next = nfr + (rnd() % 14 == 0 ? rnd() % 3 : 0);
            for (uint32_t i = 0; i < next; i++) { scen_poke(at + 4 * w++, (rnd() % 20) ? 3 : rnd() % 8); scen_poke(at + 4 * w++, 0); scen_poke(at + 4 * w++, stamp_of(0x37002, 0x37)); }
            uint32_t d = FL_DESC(ndesc++);
            scen_poke(d, at); scen_poke(d + 4, (rnd() % 10) ? 4 * w : 4 * w - 4 * (rnd() % 12));
            nsynth++;
            if (getenv("P4_SCEN_PRINT")) { fprintf(stderr, "  data %u (length %u):", nsynth - 1, fr_w(d + 4)); for (unsigned q = 0; q < w; q++) fprintf(stderr, " %x", fr_w(at + 4 * q)); fputc(10, stderr); }
            st->addr = 0x003e2f60u; st->a[0] = 3; st->a[1] = 1; st->a[2] = d;
            if (scen_commit(st, s, why, whysz)) return -1;
            uint32_t rs = st->v0;
            if (!rs) continue;
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003e5df0u; st->a[0] = rs; st->a[1] = FL_LIST(nlist);
            if (scen_commit(st, s, why, whysz)) return -1;
            if (st->v0) {
                listok[nlist] = 1;
                for (int i = 0; i < (int)fr_w(FL_LIST(nlist) + 4) && nf < FL_MAXF; i++) fr[nf++] = fr_w(fr_w(FL_LIST(nlist)) + 4 * i);
            }
            nlist++;
            continue;
        }
        if (nlist) { unsigned q = rnd() % nlist; if (!listok[q]) continue; st->addr = 0x003e59e0u; st->a[0] = FL_LIST(q); if (scen_commit(st, s, why, whysz)) return -1; listok[q] = 0; continue; }
    }
    return 0;
}

/* the cold-start frame scenarios' plugins: between the program's RwEngineInit and RwEngineOpen (the gate word is 0 there) up to two plugins are added to the frame plugin registry (0x0070B7A0)
 * with host callbacks of every arity and result, and stream callbacks for them: the frame free list's entry size, the frames' constructors, destructors and copies, and the extension chunks
 * of the frame list all go through them. */
static int scen_gen_frame_pre(unsigned nsteps, char *why, size_t whysz) {
    static const uint32_t ids[] = { 0x11f, 0x120, 0x121 }, sizes[] = { 4, 8, 0x10, 0x20, 0x1c, 0 };
    (void)nsteps;
    unsigned n = rnd() % 3;
    if (getenv("P4_FRAME_PLUGINS")) n = (unsigned)atoi(getenv("P4_FRAME_PLUGINS"));      /* a study fixes the count */
    for (unsigned s = 0; s < n; s++) {
        SStep *st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        uint32_t id = ids[s];
        st->addr = 0x003e3870u; st->a[0] = 0x0070b7a0u; st->a[1] = sizes[rnd() % 6]; st->a[2] = id; st->a[3] = pr_pick_cb(0); st->a[4] = pr_pick_cb(1); st->a[5] = pr_pick_cb(2);
        if (scen_commit(st, s, why, whysz)) return -1;
        if (rnd() % 4) {
            st = &g_steps[g_nsteps];
            memset(st, 0, sizeof *st);
            st->addr = 0x003e5520u; st->a[0] = id; st->a[1] = pr_pick_cb(3); st->a[2] = pr_pick_cb(4); st->a[3] = pr_pick_cb(5);
            if (scen_commit(st, s, why, whysz)) return -1;
        }
    }
    return 0;
}

/* ---------------------------------------------------------------- the scripted scenario (S:script)
 *
 * A hand-written sequence for a study: the file named by P4_SCEN_SCRIPT, one directive per line (# starts a comment):
 *   step <addr> [<arg> ...]    a call; an arg is a hex word, $N (the result of step N, counting from 0), cb (a logging host callback that returns 1) or cb0 (one that returns 0)
 *   poke <addr> <word>         a store into compared memory before the first step (hex)
 * The retail side's steps, results and logged calls are printed (stderr) when P4_SCEN_PRINT is set; the native pass then compares as for any scenario. */
static int scen_gen_script(unsigned nsteps, char *why, size_t whysz) {
    const char *path = getenv("P4_SCEN_SCRIPT");
    FILE *f = path ? fopen(path, "r") : NULL;
    char line[400];
    unsigned n = 0;
    (void)nsteps;
    if (!f) { snprintf(why, whysz, "no P4_SCEN_SCRIPT"); return -1; }
    if (!g_gen_keep) g_nsteps = 0;
    const unsigned base = g_nsteps;      /* $N counts from the script's own first step (after a cold start's own steps) */
    while (fgets(line, sizeof line, f)) {
        char *tok[12];
        unsigned nt = 0;
        for (char *p = strtok(line, " \t\r\n"); p && nt < 12; p = strtok(NULL, " \t\r\n")) { if (p[0] == '#') break; tok[nt++] = p; }
        if (!nt) continue;
        if (!strcmp(tok[0], "poke") && nt >= 3) { scen_poke((uint32_t)strtoul(tok[1], NULL, 16), !strcmp(tok[2], "cb") ? ov_word((void *)ov_cb, "iiiii") : !strcmp(tok[2], "cb0") ? ov_word((void *)ov_cb0, "iiiii") : (uint32_t)strtoul(tok[2], NULL, 16)); continue; }
        if (!strcmp(tok[0], "show") && nt >= 2) {      /* print words of retail's memory as it is at this point */
            uint32_t at = (uint32_t)strtoul(tok[1], NULL, 16), cnt = nt >= 3 ? (uint32_t)strtoul(tok[2], NULL, 16) : 1;
            fprintf(stderr, "  show %08x:", at);
            for (uint32_t k = 0; k < cnt; k++) fprintf(stderr, " %08x", *(uint32_t *)GH(at + 4 * k));
            fputc(10, stderr);
            continue;
        }
        if (!strcmp(tok[0], "step") && nt >= 2) {
            SStep *st = &g_steps[g_nsteps];
            memset(st, 0, sizeof *st);
            st->addr = (uint32_t)strtoul(tok[1], NULL, 16);
            for (unsigned i = 2; i < nt && i - 2 < 8; i++) {
                const char *a = tok[i];
                st->a[i - 2] = a[0] == '$' ? g_steps[base + (unsigned)atoi(a + 1)].v0 : !strcmp(a, "cb") ? ov_word((void *)ov_cb, "iiiii") : !strcmp(a, "cb0") ? ov_word((void *)ov_cb0, "iiiii") : (uint32_t)strtoul(a, NULL, 16);
            }
            if (scen_commit(st, n, why, whysz)) { fclose(f); return -1; }
            if (getenv("P4_SCEN_PRINT")) fprintf(stderr, "  [%u] %08x(%x,%x,%x,%x) -> %08x (log %u)%c", n, st->addr, st->a[0], st->a[1], st->a[2], st->a[3], st->v0, g_nlog, 10);
            n++;
        }
    }
    fclose(f);
    if (getenv("P4_SCEN_PRINT")) for (unsigned i = 0; i < g_nlog; i++) fprintf(stderr, "  log %u: %x(%x,%x,%x)\n", i, g_log[i].addr, g_log[i].a[0], g_log[i].a[1], g_log[i].a[2]);
    return 0;
}

/* ---------------------------------------------------------------- the string scenario
 *
 * Strings of letters, digits, punctuation and bytes above 0x7f (with whatever bytes follow the terminator in memory) put through the engine's own string functions
 * (case-insensitive comparison, upper and lower case, character search), written to memory streams as string chunks (the chunk's padding is read from past the
 * terminator), read back, and found and read in chunk sequences the generator wrote (strings, wide strings, other chunks, odd versions and lengths). */
#define SS_STR(k) (SB + 0x50000u + 0x100u * (k))
#define SS_BUF(k) (SB + 0x52000u + 0x100u * (k))
#define SS_DESC(k) (SB + 0x53000u + 0x10u * (k))
#define SS_REC(k) (SB + 0x53400u + 0x10u * (k))
#define SS_DATA(k) (SB + 0x54000u + 0x200u * (k))
#define SS_NSTR 6

static int scen_gen_string(unsigned nsteps, char *why, size_t whysz) {
    static const uint32_t versions[] = { 0x37002, 0x37002, 0x37002, 0x36000, 0x35000, 0x34fff, 0x37003, 0x30000 };
    unsigned ndesc = 0, ndata = 0, nbuf = 0;
    if (!g_gen_keep) g_nsteps = 0;
    for (unsigned k = 0; k < SS_NSTR; k++) {
        uint32_t at = SS_STR(k), len = (rnd() % 8) ? rnd() % 24 : rnd() % 70;
        for (uint32_t i = 0; i < 0x80; i++) {
            uint32_t b;
            if (i < len) { uint32_t r = rnd() % 10; b = r < 5 ? 'a' + rnd() % 26 : r < 7 ? 'A' + rnd() % 26 : r < 8 ? '0' + rnd() % 10 : r < 9 ? 0x20 + rnd() % 0x20 + (rnd() % 3 ? 0 : 0x5b) : 0x80 + rnd() % 0x80; if (b == 0) b = 1; }
            else if (i == len) b = 0;
            else b = rnd() & 0xff;
            scen_poke_byte(at + i, b);
        }
    }
    for (unsigned k = 0; k < 4; k++) for (uint32_t w = 0; w < 0x40; w++) scen_poke(SS_BUF(k) + 4 * w, rnd());
    for (unsigned s = 0; s < nsteps && g_nsteps + 8 < SCEN_MAX; s++) {
        SStep *st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        uint32_t k = rnd() % 100, A = SS_STR(rnd() % SS_NSTR), B = SS_STR(rnd() % SS_NSTR);
        if (k < 12) { st->addr = 0x003e47c0u; st->a[0] = A; st->a[1] = (rnd() % 4) ? B : A; }
        else if (k < 20) { st->addr = 0x003e4880u; st->a[0] = A; }
        else if (k < 28) { st->addr = 0x003e48d0u; st->a[0] = A; }
        else if (k < 40) { uint32_t c = (rnd() % 4) ? fr_w(A) & 0xff : (rnd() % 3) ? 0 : rnd(); st->addr = (rnd() & 1) ? 0x003e4920u : 0x003e4960u; st->a[0] = A; st->a[1] = (rnd() % 2) ? 'a' + rnd() % 26 : c; }
        else if (k < 46) { st->addr = 0x003e4ad0u; st->a[0] = A; }
        else if (k < 49) { st->addr = 0x003e4ad0u; st->a[0] = B; }
        else if (k < 74 && ndesc < 5) {      /* write a string, read it back */
            uint32_t d = SS_DESC(ndesc), rec = SS_REC(ndesc);
            scen_poke(d, 0); scen_poke(d + 4, 0);
            ndesc++;
            st->addr = 0x003e2f60u; st->a[0] = 3; st->a[1] = 2; st->a[2] = d;
            if (scen_commit(st, s, why, whysz)) return -1;
            uint32_t w = st->v0;
            if (!w) continue;
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003e4b20u; st->a[0] = A; st->a[1] = w;
            if (scen_commit(st, s, why, whysz)) return -1;
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003e2e40u; st->a[0] = w; st->a[1] = rec;
            if (scen_commit(st, s, why, whysz)) return -1;
            if (ndesc >= 5) continue;
            uint32_t rd = SS_DESC(ndesc++);
            scen_poke(rd, fr_w(rec)); scen_poke(rd + 4, fr_w(rec + 4));
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003e2f60u; st->a[0] = 3; st->a[1] = 1; st->a[2] = rd;
            if (scen_commit(st, s, why, whysz)) return -1;
            uint32_t rs = st->v0;
            if (!rs) continue;
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003e4f60u; st->a[0] = SS_BUF(nbuf++ % 4); st->a[1] = rs;
            if (scen_commit(st, s, why, whysz)) return -1;
            continue;
        }
        else if (ndesc < 5 && ndata < 4) {      /* chunks the generator wrote */
            uint32_t at = SS_DATA(ndata++), w = 0, nch = 1 + rnd() % 3;
            for (uint32_t c = 0; c < nch && w < 0x70; c++) {
                static const uint32_t types[] = { 2, 2, 2, 0x13, 1, 3, 0x13, 0x16 };
                uint32_t ty = types[rnd() % 8], ln = (rnd() % 6) ? 4 * (1 + rnd() % 12) : rnd() % 0x60, ver = versions[(rnd() % 6) ? rnd() % 3 : rnd() % 8];
                scen_poke(at + 4 * w, ty); scen_poke(at + 4 * w + 4, ln); scen_poke(at + 4 * w + 8, stamp_of(ver, 0x37)); w += 3;
                for (uint32_t b = 0; b < (ln + 3) / 4 && w < 0x7f; b++) scen_poke(at + 4 * w++, (rnd() % 3) ? (0x41414141u + (rnd() & 0x0f0f0f0fu)) : rnd());
            }
            uint32_t d = SS_DESC(ndesc++);
            scen_poke(d, at); scen_poke(d + 4, (rnd() % 8) ? 4 * w : 4 * w - 4 * (rnd() % 6));
            if (getenv("P4_SCEN_PRINT")) { fprintf(stderr, "  sdata %u (length %u):", ndata - 1, fr_w(d + 4)); for (unsigned q = 0; q < w; q++) fprintf(stderr, " %x", fr_w(at + 4 * q)); fputc(10, stderr); }
            st->addr = 0x003e2f60u; st->a[0] = 3; st->a[1] = 1; st->a[2] = d;
            if (scen_commit(st, s, why, whysz)) return -1;
            uint32_t rs = st->v0;
            if (!rs) continue;
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003e4f60u; st->a[0] = SS_BUF(nbuf++ % 4); st->a[1] = rs;
            if (scen_commit(st, s, why, whysz)) return -1;
            continue;
        } else continue;
        if (scen_commit(st, s, why, whysz)) return -1;
    }
    return 0;
}

/* The chunk group module closed and opened again (its list is destroyed and created in place), with the chunk groups' own users in between: a string chunk written and found, so the
 * list's entries are in use at the closing. */
static int scen_gen_group(unsigned nsteps, char *why, size_t whysz) {
    uint32_t inst = SB + 0x50000u;
    int open = 1;
    if (!g_gen_keep) g_nsteps = 0;
    for (unsigned s = 0; s < nsteps && g_nsteps + 2 < SCEN_MAX; s++) {
        SStep *st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        st->addr = open ? 0x003e4760u : 0x003e46e0u;
        st->a[0] = (rnd() % 3) ? inst : rnd();
        st->a[1] = (rnd() % 4) ? 0x488u : rnd() & 0xffcu; st->a[2] = rnd() % 8;
        open = !open;
        if (scen_commit(st, s, why, whysz)) return -1;
    }
    return 0;
}

/* ---------------------------------------------------------------- the texture scenario
 *
 * Textures (no rasters: they would reach the driver), texture dictionaries and the module's globals: creation, names of every length (31 characters and fewer, 32 and more are reported),
 * dictionaries filled and emptied, textures moved between them, lookups in the current dictionary and, with none current, in every dictionary, reference counts raised by reads
 * (RwTextureRead finds the texture in the dictionary) and lowered by destroys, the walk over a dictionary's textures with callbacks that stop it or not, the flags, the mipmap
 * names, the plugin registration (refused once the engine is open), and the module closed and opened again. */
#define TS_NAME(k) (SB + 0x60000u + 0x40u * (k))
#define TS_BUF(k) (SB + 0x62000u + 0x80u * (k))
#define TS_NNAMES 8
#define TS_MAXT 10
#define TS_MAXD 4

static void scen_name(uint32_t at, unsigned len, int fold) {
    for (uint32_t i = 0; i < 0x40; i += 4) scen_poke(at + i, 0);
    for (unsigned i = 0; i < len && i < 0x3f; i++) {
        uint32_t c = 'a' + rnd() % 3;
        if (fold && rnd() % 2) c -= 0x20;
        if (rnd() % 12 == 0) c = (rnd() % 2) ? '_' : '0' + rnd() % 10;
        scen_poke_byte(at + i, c);
    }
}

static int scen_gen_texture(unsigned nsteps, char *why, size_t whysz) {
    uint32_t tex[TS_MAXT], dict[TS_MAXD];
    unsigned nt = 0, nd = 0;
    if (!g_gen_keep) g_nsteps = 0;
    for (unsigned k = 0; k < TS_NNAMES; k++) scen_name(TS_NAME(k), (rnd() % 10) ? 1 + rnd() % 4 : (rnd() % 2) ? 29 + rnd() % 6 : rnd() % 3, 1);
    for (unsigned k = 0; k < 4; k++) { scen_poke(TS_BUF(k), 0x2a2a2a2au); for (uint32_t i = 4; i < 0x80; i += 4) scen_poke(TS_BUF(k) + i, 0); scen_name(TS_BUF(k), rnd() % 6, 0); }
    uint32_t inst = SB + 0x50000u;
    for (unsigned s = 0; s < nsteps && g_nsteps + 4 < SCEN_MAX; s++) {
        SStep *st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        uint32_t k = rnd() % 100, N = TS_NAME(rnd() % TS_NNAMES), M = (rnd() % 3) ? TS_NAME(rnd() % TS_NNAMES) : 0;
        uint32_t T = nt ? tex[rnd() % nt] : 0, D = nd ? dict[rnd() % nd] : 0;
        if (k < 12 && nt < TS_MAXT) { st->addr = 0x003ef2e0u; if (scen_commit(st, s, why, whysz)) return -1; tex[nt++] = st->v0; continue; }
        else if (k < 18 && nd < TS_MAXD) { st->addr = 0x003ef0d0u; if (scen_commit(st, s, why, whysz)) return -1; dict[nd++] = st->v0; continue; }
        else if (k < 28 && T) { st->addr = (rnd() % 3) ? 0x003ef470u : 0x003ef510u; st->a[0] = T; st->a[1] = N; }
        else if (k < 38 && T && D) { st->addr = 0x003ef5b0u; st->a[0] = D; st->a[1] = T; }
        else if (k < 43 && T) { st->addr = 0x003ef610u; st->a[0] = T; }
        else if (k < 50 && D) { st->addr = (rnd() % 3) ? 0x003ef650u : 0x003eef60u; st->a[0] = D; st->a[1] = N; if (st->addr == 0x003eef60u) { st->a[0] = N; st->a[1] = M; } }
        else if (k < 54) { st->addr = 0x003eee70u; st->a[0] = N; st->a[1] = (rnd() % 2) ? N : TS_NAME(rnd() % TS_NNAMES); }
        else if (k < 60) { st->addr = 0x003ef6b0u; st->a[0] = (rnd() % 3) ? D : 0; }
        else if (k < 63) { st->addr = 0x003ef6d0u; }
        else if (k < 70 && T) {      /* a destroy (a read raises the count first, so the texture can outlive some) */
            if (rnd() % 2) {      /* a read: of a name the lookup finds, or of one it does not (the file reads, which fail: no image file type is registered) */
                uint32_t found[64], nf = 0, G = g_p3 ? 0x00960464u : 0x008876d4u, cur = fr_w(G + 0x10u);      /* (the module's globals: the program's, or Persona 3's) */
                for (uint32_t dl = fr_w(G); dl != G && nf < 60; dl = fr_w(dl))
                    if (!cur || dl - 0x10u == cur)
                        for (uint32_t tl = fr_w(dl - 0x10u + 8u); tl != dl - 0x10u + 8u && nf < 60; tl = fr_w(tl)) found[nf++] = tl - 8u + 0x10u;
                st->addr = 0x003ef740u; st->a[0] = (nf && rnd() % 3) ? found[rnd() % nf] : TS_NAME(rnd() % TS_NNAMES); st->a[1] = M;      /* (a name that is not found goes to the file reads and fails) */
                if (scen_commit(st, s, why, whysz)) return -1;
                continue;
            }
            st->addr = 0x003ef3a0u; st->a[0] = T;
            if (scen_commit(st, s, why, whysz)) return -1;
            if (fr_w(T + 0x54) <= 0) { for (unsigned i = 0; i < nt; i++) if (tex[i] == T) { tex[i] = tex[--nt]; break; } }
            continue;
        }
        else if (k < 74 && D && nd > 1) {
            st->addr = 0x003ef1b0u; st->a[0] = D;
            if (scen_commit(st, s, why, whysz)) return -1;
            for (unsigned i = 0; i < nd; i++) if (dict[i] == D) { dict[i] = dict[--nd]; break; }
            /* the textures that were in it are gone (a texture with one reference is destroyed with its dictionary) */
            for (unsigned i = 0; i < nt;) { uint32_t tdict = fr_w(tex[i] + 4); (void)tdict; i++; }
            return 0;
        }
        else if (k < 80 && D) {
            static const uint32_t cbs[] = { 0x003ef6d0u, 0x003ef020u, 0x003ef060u, 0x003ef3a0u };
            uint32_t cb = cbs[rnd() % 4];
            if (cb == 0x003ef3a0u) { st->addr = 0x003ef1b0u; st->a[0] = D; }
            else { st->addr = 0x003ef260u; st->a[0] = D; st->a[1] = cb; }
            if (cb == 0x003ef3a0u) { if (scen_commit(st, s, why, whysz)) return -1; return 0; }
        }
        else if (k < 85) { uint32_t f = 0x003ef000u + 0x20u * (rnd() % 4); st->addr = f; st->a[0] = (f == 0x003ef000u || f == 0x003ef040u) ? rnd() % 3 : 0; }
        else if (k < 91) { uint32_t b = TS_BUF(rnd() % 4); st->addr = 0x003ef6f0u; st->a[0] = b; st->a[1] = (rnd() % 3) ? TS_BUF(rnd() % 4) + 0x40 : 0; st->a[2] = rnd() % 18; st->a[3] = rnd() % 4; }
        else if (k < 94) { st->addr = 0x003ef890u; st->a[0] = rnd() % 64; st->a[1] = rnd(); }
        else if (k < 97) {      /* the module closed and opened again: nothing is left of the textures and dictionaries */
            st->addr = 0x003ef900u; st->a[0] = inst; st->a[1] = 0x3f4; st->a[2] = 4;
            if (scen_commit(st, s, why, whysz)) return -1;
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003efac0u; st->a[0] = inst; st->a[1] = 0x3f4; st->a[2] = 4;
            if (scen_commit(st, s, why, whysz)) return -1;
            nt = nd = 0;
            continue;
        }
        else continue;
        if (scen_commit(st, s, why, whysz)) return -1;
    }
    return 0;
}

/* ---------------------------------------------------------------- the raster scenario
 *
 * Rasters made by the program's own RwRasterCreate (the device's create runs; its DMA sync wrapper is the logged stub on both sides), subrasters of them (of rasters and of subrasters), locks and
 * unlocks at levels and modes, palette locks, the registration of plugins (refused once the engine is open), destruction, and the module closed and opened again. */
/* The device's standard functions the raster calls, as harness stand-ins (the same host functions on both sides, logged): the port's device owns the real ones (GL, GS memory), which a
 * scenario can not run; what is compared is the raster module's own work around them. Each takes (output, input, number). */
static uint32_t ovd_rb(uint32_t r, uint32_t off) { return *(uint32_t *)GH(r + off); }
static void ovd_wr(uint32_t r, uint32_t off, uint32_t v) { *(uint32_t *)GH(r + off) = v; }
static int ovd_dev_log(unsigned id, void *out, void *r, int n) {
    uint32_t a[4] = { out ? GA(out) : 0, r ? GA(r) : 0, (uint32_t)n, 0 };
    log_call(0xFFFF0100u + id, a, 7);
    return 1;
}
static int ovd_dev_create(void *out, void *rp, int flags) {
    ovd_dev_log(0, out, rp, flags);
    uint32_t r = GA(rp), w = ovd_rb(r, 0xc), h = ovd_rb(r, 0x10), d = ovd_rb(r, 0x14);
    if (flags & 3) return 0;      /* a type the stand-in does not make */
    if (!d) { d = 16; ovd_wr(r, 0x14, d); }
    uint32_t stride = (w * d) / 8, px = (flags & 0x80) ? 0 : pool_alloc(stride * h + 0x20);
    ovd_wr(r, 0x4, px); ovd_wr(r, 0x18, stride);
    *(uint8_t *)GH(r + 0x20) = (uint8_t)(flags & 0xf); *(uint8_t *)GH(r + 0x21) = (uint8_t)(flags & 0xf0); *(uint8_t *)GH(r + 0x23) = 5;
    ovd_wr(r, 0x24, px); ovd_wr(r, 0x28, w); ovd_wr(r, 0x2c, h); ovd_wr(r, 0x30, stride);
    return 1;
}
static int ovd_dev_destroy(void *out, void *rp, int n) { return ovd_dev_log(1, out, rp, n); }
static int ovd_dev_lock(void *out, void *rp, int n) {
    ovd_dev_log(2, out, rp, n);
    if (n >> 8) return 0;      /* only level 0 */
    uint8_t *pf = (uint8_t *)GH(GA(rp) + 0x22);      /* (the device keeps the locked flags: write 4, read 2) */
    *pf |= (uint8_t)(((n & 1) ? 4 : 0) | ((n & 2) ? 2 : 0));
    if (out) *(uint32_t *)out = ovd_rb(GA(rp), 4);
    return 1;
}
static int ovd_dev_unlock(void *out, void *rp, int n) { ovd_dev_log(3, out, rp, n); *(uint8_t *)GH(GA(rp) + 0x22) &= (uint8_t)~6; return 1; }
static int ovd_dev_lockpal(void *out, void *rp, int n) {
    ovd_dev_log(4, out, rp, n);
    if (out) *(uint32_t *)out = (n & 1) ? ovd_rb(GA(rp), 4) : 0;
    return 1;
}
static int ovd_dev_unlockpal(void *out, void *rp, int n) { return ovd_dev_log(5, out, rp, n); }
static int ovd_dev_show(void *out, void *rp, int n) { ovd_dev_log(6, out, rp, n); return n & 1; }
static int ovd_is_dev_cb(void *f) {
    return f == (void *)ovd_dev_create || f == (void *)ovd_dev_destroy || f == (void *)ovd_dev_lock || f == (void *)ovd_dev_unlock || f == (void *)ovd_dev_lockpal ||
           f == (void *)ovd_dev_unlockpal || f == (void *)ovd_dev_show;
}
/* The device's words are stored by steps (after a cold start's own boot has set its words, on both sides alike). */
static int ovd_install_raster_device(unsigned s, char *why, size_t whysz) {
    static const struct { uint32_t at; void *fn; } w[] = { { 0x00887338u, (void *)ovd_dev_create }, { 0x0088733cu, (void *)ovd_dev_destroy }, { 0x00887364u, (void *)ovd_dev_lock }, { 0x00887368u, (void *)ovd_dev_unlock },
                                                         { 0x00887384u, (void *)ovd_dev_lockpal }, { 0x00887388u, (void *)ovd_dev_unlockpal }, { 0x00887378u, (void *)ovd_dev_show } };
    for (unsigned k = 0; k < sizeof w / sizeof w[0]; k++) {
        SStep *st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        st->addr = SCEN_STORE; st->a[0] = w[k].at; st->a[1] = ov_word(w[k].fn, "ippi");
        if (scen_commit(st, s, why, whysz)) return -1;
    }
    return 0;
}

#define RS_MAXR 8
#define RS_RECT(k) (SB + 0x70000u + 0x10u * (k))

static int scen_gen_raster(unsigned nsteps, char *why, size_t whysz) {
    uint32_t ras[RS_MAXR], sub[RS_MAXR];
    unsigned nr = 0, ns = 0, nrect = 0;
    uint32_t inst = SB + 0x50000u;
    if (!g_gen_keep) g_nsteps = 0;
    if (getenv("P4_SCEN_DIRTY")) for (uint32_t q = 0; q < 0x90 * 4; q += 4) { scen_poke(0x01b00018u + q, 0xffffffffu); scen_poke(0x01a0a9d8u + q, 0xffffffffu); }
    if (getenv("P4_SCEN_DIRTY")) { SStep *dst = &g_steps[g_nsteps]; memset(dst, 0, sizeof *dst); dst->addr = 0x003ec590u; dst->a[0] = 0x44; dst->a[1] = 0x22; dst->a[2] = 0x18; dst->a[3] = 2; if (scen_commit(dst, 0, why, whysz)) return -1; fprintf(stderr, " refused create:"); for (uint32_t q = 0; q < 0x34; q += 4) fprintf(stderr, " %x", fr_w(0x01b00018u + q)); fprintf(stderr, " |"); for (uint32_t q = 0; q < 0x34; q += 4) fprintf(stderr, " %x", fr_w(0x01a0a9d8u + q)); fputc(10, stderr); }      /* (a recycled entry: which fields does a create write) */
    if (ovd_install_raster_device(0, why, whysz)) return -1;
    for (unsigned s = 0; s < nsteps && g_nsteps + 4 < SCEN_MAX; s++) {
        SStep *st = &g_steps[g_nsteps];
        memset(st, 0, sizeof *st);
        uint32_t k = rnd() % 100, R = nr ? ras[rnd() % nr] : 0, S = ns ? sub[rnd() % ns] : 0;
        uint32_t any = (rnd() % 3 && ns) ? S : R;
        if (k < 14 && nr < RS_MAXR) {
            static const uint32_t dims[] = { 4, 8, 16, 32, 64 }, types[] = { 4, 4, 4, 5, 6, 1, 2, 0x84 };
            st->addr = 0x003ec590u; st->a[0] = dims[rnd() % 5]; st->a[1] = dims[rnd() % 5]; st->a[2] = (rnd() % 4) ? ((rnd() % 3) ? 32 : 16) : (rnd() % 3 ? 0 : 8); st->a[3] = types[rnd() % 8];
            if (scen_commit(st, s, why, whysz)) return -1;
            if (st->v0) ras[nr++] = st->v0;
            if (getenv("P4_SCEN_PRINT")) { fprintf(stderr, " create(%x,%x,%x,%x) = %x:", st->a[0], st->a[1], st->a[2], st->a[3], st->v0); for (uint32_t q = 0; q < 0x34 && st->v0; q += 4) fprintf(stderr, " %x", fr_w(st->v0 + q)); fputc(10, stderr); }
            continue;
        }
        else if (k < 22 && ns < RS_MAXR) {
            st->addr = 0x003ec590u; st->a[0] = 4; st->a[1] = 4; st->a[2] = 32; st->a[3] = 0x80;      /* (the port's device refuses a raster without size) */
            if (scen_commit(st, s, why, whysz)) return -1;
            if (st->v0) sub[ns++] = st->v0;
            if (getenv("P4_SCEN_PRINT")) { fprintf(stderr, " create(%x,%x,%x,%x) = %x:", st->a[0], st->a[1], st->a[2], st->a[3], st->v0); for (uint32_t q = 0; q < 0x34 && st->v0; q += 4) fprintf(stderr, " %x", fr_w(st->v0 + q)); fputc(10, stderr); }
            continue;
        }
        else if (k < 40 && ns && any) {
            uint32_t r = RS_RECT(nrect++ % 256);      /* (one rectangle per step: the replay starts from the snapshot, which holds the last values written) */
            scen_poke(r, (rnd() % 3) ? rnd() % 8 : rnd() % 70); scen_poke(r + 4, (rnd() % 3) ? rnd() % 8 : rnd() % 70);
            scen_poke(r + 8, 1 + rnd() % 16); scen_poke(r + 12, 1 + rnd() % 16);
            st->addr = 0x003ec4f0u; st->a[0] = S; st->a[1] = (rnd() % 4 && nr) ? R : any; st->a[2] = r;
            if (getenv("P4_SCEN_PRINT")) {
                fprintf(stderr, "  sub %x:", S);
                for (uint32_t q = 0; q < 0x34; q += 4) fprintf(stderr, " %x", fr_w(S + q));
                fprintf(stderr, "\n  raster %x:", st->a[1]);
                for (uint32_t q = 0; q < 0x34; q += 4) fprintf(stderr, " %x", fr_w(st->a[1] + q));
                fprintf(stderr, "\n  rect:");
                for (uint32_t q = 0; q < 16; q += 4) fprintf(stderr, " %x", fr_w(r + q));
                fputc(10, stderr);
            }
        }
        else if (k < 52 && any) { st->addr = 0x003ec6a0u; st->a[0] = any; st->a[1] = rnd() % 3; st->a[2] = rnd() % 5; }
        else if (k < 62 && any) { st->addr = 0x003ec2a0u; st->a[0] = any; }
        else if (k < 68 && any) { st->addr = (rnd() % 2) ? 0x003ec3d0u : 0x003ec2e0u; st->a[0] = any; st->a[1] = rnd() % 4; }
        else if (k < 72 && any) { st->addr = 0x003ec420u; st->a[0] = any; }
        else if (k < 80 && R) {
            st->addr = 0x003ec330u; st->a[0] = R;
            if (scen_commit(st, s, why, whysz)) return -1;
            for (unsigned i = 0; i < nr; i++) if (ras[i] == R) { ras[i] = ras[--nr]; break; }
            continue;
        }
        else if (k < 84 && S) {
            st->addr = 0x003ec330u; st->a[0] = S;
            if (scen_commit(st, s, why, whysz)) return -1;
            for (unsigned i = 0; i < ns; i++) if (sub[i] == S) { sub[i] = sub[--ns]; break; }
            continue;
        }
        else if (k < 85 && any) { st->addr = 0x003ec480u; st->a[0] = any; st->a[1] = rnd() % 2 ? 0 : any; st->a[2] = rnd() % 3; }
        else if (k < 88) { st->addr = 0x003ec3a0u; st->a[0] = rnd() % 64; st->a[1] = rnd(); }
        else if (k < 91) {
            st->addr = 0x003ec6f0u; st->a[0] = inst; st->a[1] = 0x390; st->a[2] = 4;
            if (scen_commit(st, s, why, whysz)) return -1;
            st = &g_steps[g_nsteps]; memset(st, 0, sizeof *st);
            st->addr = 0x003ec760u; st->a[0] = inst; st->a[1] = 0x390; st->a[2] = 4;
            if (scen_commit(st, s, why, whysz)) return -1;
            nr = ns = 0;
            continue;
        }
        else continue;
        if (scen_commit(st, s, why, whysz)) return -1;
        if (getenv("P4_SCEN_PRINT") && st->a[0] >= 0x1a00000u) { fprintf(stderr, " after step %u %x(%x):", s, st->addr, st->a[0]); for (uint32_t q = 0; q < 0x34; q += 4) fprintf(stderr, " %x", fr_w(st->a[0] + q)); fputc(10, stderr); }
    }
    return 0;
}

typedef int (*ScenGen)(unsigned, char *, size_t);
static ScenGen scen_lookup(const char *name) {
    return !strcmp(name, "freelist") ? scen_gen_freelist : !strcmp(name, "freeblock") ? scen_gen_freeblock : !strcmp(name, "memopen") ? scen_gen_memopen : !strcmp(name, "stream") ? scen_gen_stream : !strcmp(name, "error") ? scen_gen_error : !strcmp(name, "resheap") ? scen_gen_resheap : !strcmp(name, "res") ? scen_gen_res : !strcmp(name, "bastream") ? scen_gen_bastream : !strcmp(name, "registry") ? scen_gen_registry : !strcmp(name, "frame") ? scen_gen_frame : !strcmp(name, "framelist") ? scen_gen_framelist : !strcmp(name, "script") ? scen_gen_script : !strcmp(name, "string") ? scen_gen_string : !strcmp(name, "group") ? scen_gen_group : !strcmp(name, "texture") ? scen_gen_texture : !strcmp(name, "raster") ? scen_gen_raster : NULL;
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
    if ((g_cold_inner == scen_gen_frame || g_cold_inner == scen_gen_framelist || g_cold_inner == scen_gen_script) && scen_gen_frame_pre(nsteps, why, whysz)) return -1;      /* the frame scenarios add plugins to the frame registry in the same place */
    if (g_cold_inner == scen_gen_registry && scen_gen_registry_pre(nsteps, why, whysz)) return -1;      /* the plugin registry's scenario adds plugins between the engine's init and its open */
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

/* P4_SCEN_DUMP=<file>: what the retail side did, in a form that a Persona 3 run and a Persona 4 run of the same seeds can be compared in: every step with its result, the
 * allocator's calls (the harness's own memcpy/memset stand-ins are the Persona 4 program's libc: left out) and a hash of the memory the scenario built (the allocator pool and the
 * in-place descriptors) in which the words naming an engine static or one of the program's own functions are mapped to Persona 4's addresses (a Persona 3 run has no native side). */
static FILE *g_dump;
static uint32_t dump_norm(uint32_t w) {
    if (!g_p3) return w;
    if (w >= 0x007CE800u && w < 0x007CF000u) return w - 0x6A080u;      /* the engine's statics: Persona 4 + 0x6A080 */
    if (w >= 0x0095E000u && w < 0x00968000u) return w - 0xD8D90u;      /* the engine's descriptors: Persona 4 + 0xD8D90 */
    if (w >= 0x004C0000u && w < 0x004F0000u) {                        /* the program's own functions used as data (callbacks): their Persona 4 twins */
        if (!g_ntwin) load_twins();
        for (unsigned i = 0; i < g_ntwin; i++) if (g_twin[i][1] == w) return g_twin[i][0];
        if (w == 0x004c6140u || w == 0x004c6150u || w == 0x004c6160u) return 0x003e3800u + (w - 0x004c6140u);
    }
    return w;
}
static void scen_dump(unsigned seed) {
    uint64_t h = 1469598103934665603ull;
    fprintf(g_dump, "seed %u steps %u\n", seed, g_nsteps);
    for (unsigned i = 0; i < g_nsteps; i++)
        fprintf(g_dump, "step %u %08x %x %x %x %x %x %x -> %08x\n", i, g_steps[i].addr, g_steps[i].a[0], g_steps[i].a[1], g_steps[i].a[2], g_steps[i].a[3], g_steps[i].a[4], g_steps[i].a[5], find_sig(g_steps[i].addr) && find_sig(g_steps[i].addr)->ret == 'v' ? 0u : dump_norm(g_steps[i].v0));      /* a void function leaves whatever its callees did in v0 */
    for (unsigned i = 0; i < g_nlog; i++)
        if (g_log[i].addr != 0x0043f810u && g_log[i].addr != 0x0043f9c8u) fprintf(g_dump, "log %08x %x %x %x\n", g_log[i].addr, g_log[i].a[0], g_log[i].a[1], g_log[i].a[2]);
    const uint32_t regions[][2] = { { SCEN_POOL, BOOT_END }, { SCEN_DESC, SCEN_DESC + 0x1000u } };
    for (unsigned r = 0; r < 2; r++)
        for (uint32_t at = regions[r][0]; at < regions[r][1]; at += 4) {
            h ^= dump_norm(*(const uint32_t *)GH(at));
            h *= 1099511628211ull;
            if (getenv("P4_SCEN_DUMPMEM") && *(const uint32_t *)GH(at) != *(const uint32_t *)(g_snap0 + (at - RAM_LO))) fprintf(g_dump, "word %08x %08x\n", at, dump_norm(*(const uint32_t *)GH(at)));      /* the words the scenario changed */
        }
    fprintf(g_dump, "mem %016llx\n", (unsigned long long)h);
    fflush(g_dump);
}

static int scenario_run(const char *spec, FILE *rf) {
    char name[64] = "", why[160] = "";
    unsigned seeds = 40, steps = 40;
    sscanf(spec, "%63[^:]:%u:%u", name, &seeds, &steps);
    int cold = !strncmp(name, "coldboot", 8);
    g_cold_inner = cold && name[8] == '-' ? scen_lookup(name + 9) : NULL;
    int (*gen)(unsigned, char *, size_t) = cold && (name[8] == 0 || g_cold_inner) ? scen_gen_coldboot : cold ? NULL : scen_lookup(name);
    if (!gen) { fprintf(rf, "%08x\tS:%s\tunknown scenario\t0\t0\t0\t0\t0\t0\t1\t0\t0\t\n", 0u, name); return 1; }
    ovd_register_crt_stand_ins();
    if ((cold ? engine_cold_prep() : engine_boot()) != 0) { fprintf(rf, "%08x\tS:%s\tengine boot failed\t0\t0\t0\t0\t0\t0\t1\t0\t0\t\n", 0u, name); return 1; }
    g_snap0 = malloc(RAM_HI - RAM_LO);
    uint8_t *after_o = malloc(RAM_HI - RAM_LO);
    memcpy(g_snap0, GH(RAM_LO), RAM_HI - RAM_LO);
    g_boot_trace = getenv("P4_SCEN_CALLS") != NULL;      /* the retail side's call tree of every step (use few seeds) */
    if (getenv("P4_SCEN_DUMP") && !(g_dump = fopen(getenv("P4_SCEN_DUMP"), "w"))) { perror("P4_SCEN_DUMP"); return 2; }
    unsigned valid = 0, bad = 0, invalid = 0;
    char repro[400] = "";
    for (unsigned seed = getenv("P4_SCEN_FIRST") ? (unsigned)atoi(getenv("P4_SCEN_FIRST")) : 0; seed < seeds; seed++) {      /* P4_SCEN_FIRST=n: start at seed n (a repro) */
        seed_rng(0x5CE0000ull + seed * 7919u);
        g_npokes = 0;
        scen_reset_run();
        if (gen(steps, why, sizeof why) != 0) { if (getenv("P4_SCEN_TRACE")) { fprintf(stderr, "  seed %u invalid: %s\n", seed, why); for (unsigned i = g_nsteps > 8 ? g_nsteps - 8 : 0; i < g_nsteps; i++) fprintf(stderr, "    step %u 0x%08x(%x,%x,%x,%x) -> 0x%08x\n", i, g_steps[i].addr, g_steps[i].a[0], g_steps[i].a[1], g_steps[i].a[2], g_steps[i].a[3], g_steps[i].v0); } invalid++; continue; }
        if (g_dump) scen_dump(seed);
        if (g_p3) { valid++; continue; }      /* a Persona 3 run has no native side: its record is compared with a Persona 4 run of the same seeds (P4_SCEN_DUMP) */
        memcpy(after_o, GH(RAM_LO), RAM_HI - RAM_LO);
        g_scen_nlog = g_nlog < 256 ? g_nlog : 256;
        memcpy(g_scen_log, g_log, g_scen_nlog * sizeof(CallRec));
        unsigned olog = g_nlog;
        scen_reset_run();
        char msg[300] = "";
        for (unsigned i = 0; i < g_nsteps && !msg[0]; i++) {
            uint32_t v0 = 0;
            int rc = scen_native_call(&g_steps[i], &v0);
            if (getenv("P4_SCEN_NPRINT") && g_steps[i].a[0] >= 0x1a00000u && g_steps[i].a[0] < 0x1c00000u) { fprintf(stderr, " native step %u %x(%x):", i, g_steps[i].addr, g_steps[i].a[0]); for (uint32_t q = 0; q < 0x34; q += 4) fprintf(stderr, " %x", fr_w(g_steps[i].a[0] + q)); fputc(10, stderr); }
            if (rc != 0) snprintf(msg, sizeof msg, "seed %u step %u 0x%08x: native %s (signal %d)", seed, i, g_steps[i].addr, rc == -3 ? "has no native or signature" : "crashed", g_sig);
            else if (getenv("P4_SCEN_ERRSTEP") && (*(uint32_t *)GH(0x0088740cu) != g_steps[i].err[0] || *(uint32_t *)GH(0x00887410u) != g_steps[i].err[1]))
                snprintf(msg, sizeof msg, "seed %u step %u 0x%08x: error words retail (%x,%x) native (%x,%x)", seed, i, g_steps[i].addr, g_steps[i].err[0], g_steps[i].err[1], *(uint32_t *)GH(0x0088740cu), *(uint32_t *)GH(0x00887410u));
            else if (v0 != g_steps[i].v0) snprintf(msg, sizeof msg, "seed %u step %u 0x%08x(%x,%x,%x,%x,%x,%x): result retail 0x%08x native 0x%08x", seed, i, g_steps[i].addr, g_steps[i].a[0], g_steps[i].a[1], g_steps[i].a[2], g_steps[i].a[3], g_steps[i].a[4], g_steps[i].a[5], g_steps[i].v0, v0);
        }
        if (getenv("P4_SCEN_IGNORE_COPY")) {      /* debugging aid: leave the memcpy/memset calls out of both logs */
            unsigned a = 0, b = 0;
            for (unsigned i = 0; i < g_scen_nlog; i++) if (g_scen_log[i].addr != 0x0043f810u && g_scen_log[i].addr != 0x0043f9c8u) g_scen_log[a++] = g_scen_log[i];
            for (unsigned i = 0; i < g_nlog; i++) if (g_log[i].addr != 0x0043f810u && g_log[i].addr != 0x0043f9c8u) g_log[b++] = g_log[i];
            g_scen_nlog = a; g_nlog = b; olog = a;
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
                fprintf(stderr, "  step %u 0x%08x(%x,%x,%x,%x,%x,%x) -> 0x%08x (log %u)\n", i, g_steps[i].addr, g_steps[i].a[0], g_steps[i].a[1], g_steps[i].a[2], g_steps[i].a[3], g_steps[i].a[4], g_steps[i].a[5], find_sig(g_steps[i].addr) && find_sig(g_steps[i].addr)->ret == 'v' ? 0u : dump_norm(g_steps[i].v0), g_steps[i].nlog);      /* a void function leaves whatever its callees did in v0 */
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
