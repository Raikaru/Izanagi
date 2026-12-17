/* p4vk: the development pack, a directory of <srcKey>.meta + .vs.spv + .fs.spv written by tools/vkrt/p4vk_pack.py (the spike's GL -> Vulkan GLSL rewrite and
 * glslang). Programs are loaded on first use and kept. A miss can be noted to P4VK_DUMP_SHADERS=<dir> for the tool. */
#include "p4vk_devpack.h"
#include "p4pc/hostpath.h"
#include "../../../third_party/miniz/miniz_tinfl.h"

#include <sys/stat.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Ent {
    uint64_t key;
    int state; /* 1 loaded, -1 missing */
    P4VkPackProgram p;
    uint8_t *raw; /* the inflated chunk the SPIR-V points into (blob packs), else NULL: the SPIR-V buffers are the entry's own */
    struct Ent *next;
} Ent;

static char sDir[1024];
static Ent *sEnts;
static uint8_t *sBlob; /* a pack file read into memory (p4vk_pack.py --embed): programs are inflated from it on first use */
static size_t sBlobLen;
static uint32_t sBlobN;

static uint64_t fnv_key(uint64_t h, const char *vs, size_t vsLen, const char *fs, size_t fsLen)
{
    size_t i;

    for (i = 0; i < vsLen; i++) {
        h = (h ^ (uint8_t)vs[i]) * 1099511628211ull;
    }
    h = (h ^ 0u) * 1099511628211ull;
    for (i = 0; i < fsLen; i++) {
        h = (h ^ (uint8_t)fs[i]) * 1099511628211ull;
    }
    return h;
}

uint64_t p4vk_devpack_key(const char *vs, size_t vsLen, const char *fs, size_t fsLen)
{
    return fnv_key(14695981039346656037ull, vs, vsLen, fs, fsLen); /* the FNV-1a 64 offset basis */
}

/* the development packs made by the spike's tool are keyed with a one-digit-short offset basis (1469598103934665603): found by the same texts */
/* ---- the canonical program key: the program's own text without what the context's start-up probes put in front of it (the same rule as the exactness core's
 * p4vk_src_key_from_gl_shader_source, which tools/build_vk_shaders.py enumerates the game's programs with) ---- */
static int starts_with_n(const char *p, size_t rem, const char *prefix) {
    size_t n = strlen(prefix);
    return rem >= n && memcmp(p, prefix, n) == 0;
}

static size_t skip_line(const char *p, size_t rem) {
    size_t i = 0;
    while (i < rem && p[i] != '\n') i++;
    if (i < rem && p[i] == '\n') i++;
    return i;
}

static uint64_t fnv_hash_lf(const char *s, size_t len, uint64_t h) {
    for (size_t i = 0; i < len; i++) {
        if (s[i] == '\r' && i + 1 < len && s[i + 1] == '\n') continue;
        h ^= (uint64_t)(uint8_t)s[i];
        h *= 1099511628211ull;
    }
    return h;
}

static size_t strip_vs_preamble(const char *s, size_t len) {
    size_t pos = 0;
    while (pos < len) {
        const char *p = s + pos;
        size_t rem = len - pos;
        if (starts_with_n(p, rem, "#version ") ||
            starts_with_n(p, rem, "precision ") ||
            starts_with_n(p, rem, "invariant gl_Position;") ||
            starts_with_n(p, rem, "#define P4_TIE_BIAS ")) {
            pos += skip_line(p, rem);
        } else {
            break;
        }
    }
    return pos;
}

static size_t strip_fs_preamble(const char *s, size_t len) {
    /* Fast exact check for end of kGlslBorder injected by p4gl_gl.c stage_sources(). */
    static const char kBorderEnd[] = "    return mix(a, b, f.y);\n}\n";
    static const char kBorderEndCr[] = "    return mix(a, b, f.y);\r\n}\r\n";
    const size_t nLf = sizeof(kBorderEnd) - 1u;
    const size_t nCr = sizeof(kBorderEndCr) - 1u;
    for (size_t i = 0; i + nLf <= len; i++) {
        if (memcmp(s + i, kBorderEnd, nLf) == 0) return i + nLf;
        if (i + nCr <= len && memcmp(s + i, kBorderEndCr, nCr) == 0) return i + nCr;
    }
    size_t pos = 0;
    while (pos < len) {
        const char *p = s + pos;
        size_t rem = len - pos;
        if (starts_with_n(p, rem, "#version ") ||
            starts_with_n(p, rem, "#extension ") ||
            starts_with_n(p, rem, "precision ") ||
            starts_with_n(p, rem, "#define P4_TIE_BIAS ") ||
            starts_with_n(p, rem, "#define P4_FETCH ") ||
            starts_with_n(p, rem, "#define P4_ROUND_BIAS ") ||
            starts_with_n(p, rem, "#define P4_ZF_SUB_FORM ") ||
            starts_with_n(p, rem, "float p4GsAlphaOut(") ||
            starts_with_n(p, rem, "vec3 p4GsTruncate(") ||
            starts_with_n(p, rem, "float p4GsAlpha(")) {
            pos += skip_line(p, rem);
        } else {
            break;
        }
    }
    return pos;
}

static uint64_t canon_key(const char *vs, size_t vsLen, const char *fs, size_t fsLen)
{
    const size_t vsOff = strip_vs_preamble(vs, vsLen), fsOff = strip_fs_preamble(fs, fsLen);
    const uint8_t nul = 0;
    uint64_t h = fnv_hash_lf(vs + vsOff, vsLen - vsOff, 14695981039346656037ull);

    h = (h ^ nul) * 1099511628211ull;
    return fnv_hash_lf(fs + fsOff, fsLen - fsOff, h);
}

/* which probe-dependent preamble the text carries: bit 0 = P4_TIE_BIAS, bit 1 = P4_FETCH (the pack holds a module per combination a program differs in) */
static unsigned text_variant(const char *vs, size_t vsLen, const char *fs, size_t fsLen)
{
    unsigned v = 0;
    size_t i;
    const size_t vo = strip_vs_preamble(vs, vsLen);

    for (i = 0; i + 20 < vo; i++) {
        if (!memcmp(vs + i, "#define P4_TIE_BIAS", 19)) {
            v |= 1u;
            break;
        }
    }
    for (i = 0; i + 17 < fsLen && i < 600; i++) { /* the defines come first, before the body */
        if (!memcmp(fs + i, "#define P4_FETCH ", 17)) {
            v |= 2u;
            break;
        }
    }
    for (i = 0; i + 28 < fsLen && i < 600; i++) { /* the zero-fetch SUB colour (probe_zf_blend / the self-test): bits 2-3 = form 1 or 2 (form 0 is the unmarked text) */
        if (!memcmp(fs + i, "#define P4_ZF_SUB_FORM ", 24)) {
            const int form = fs[i + 24] - '0';

            if (form == 1 || form == 2) {
                v |= (unsigned)form << 2;
            }
            break;
        }
    }
    return v;
}

const P4VkPackProgram *p4vk_devpack_find_src(const char *vs, size_t vsLen, const char *fs, size_t fsLen, uint64_t *keyOut)
{
    const uint64_t canon = canon_key(vs, vsLen, fs, fsLen);
    const unsigned variant = text_variant(vs, vsLen, fs, fsLen);
    const uint64_t key = p4vk_devpack_key(vs, vsLen, fs, fsLen);
    const P4VkPackProgram *p = p4vk_devpack_find(canon ^ ((uint64_t)variant * 0x9E3779B97F4A7C15ull)); /* the built pack: p4vk_build_pack.py */

    *keyOut = key;
    if (p == NULL && (variant & 12u) != 0) { /* a program the zero-fetch colour does not touch has one module for every form */
        p = p4vk_devpack_find(canon ^ ((uint64_t)(variant & 3u) * 0x9E3779B97F4A7C15ull));
    }
    if (p == NULL) {
        p = p4vk_devpack_find(key); /* a dump pack (P4VK_DUMP_ALL, p4vk_pack.py): the raw text's own hash */
    }
    if (p == NULL) {
        p = p4vk_devpack_find(fnv_key(1469598103934665603ull, vs, vsLen, fs, fsLen));
    }
    return p;
}

static uint8_t *slurp(const char *path, size_t *n)
{
    FILE *f = p4_host_fopen(path, "rb");
    uint8_t *d;
    long sz;

    if (f == NULL) {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    d = (uint8_t *)calloc((size_t)sz + 1, 1);
    if (d == NULL || fread(d, 1, (size_t)sz, f) != (size_t)sz) {
        fclose(f);
        free(d);
        return NULL;
    }
    fclose(f);
    *n = (size_t)sz;
    return d;
}

static int uniform_type(const char *s)
{
    return !strcmp(s, "float") ? P4VK_U_F1 : !strcmp(s, "vec2") ? P4VK_U_F2 : !strcmp(s, "vec3") ? P4VK_U_F3 : !strcmp(s, "vec4") ? P4VK_U_F4 :
           !strcmp(s, "int") ? P4VK_U_I1 : !strcmp(s, "mat3") ? P4VK_U_M3 : !strcmp(s, "mat4") ? P4VK_U_M4 : -1;
}

static void parse_meta(Ent *e, char *meta)
{
    char *line, *save = NULL;
    P4VkPackProgram *p = &e->p;

    p->srcKey = e->key;
    for (line = strtok_r(meta, "\n", &save); line != NULL; line = strtok_r(NULL, "\n", &save)) {
        char a[64], b[64];
        int i1, i2;

        if (sscanf(line, "ubo_size %d", &i1) == 1) {
            p->uboSize = i1;
        } else if (sscanf(line, "fetch %d", &i1) == 1) {
            p->fetch = i1;
        } else if (sscanf(line, "bones %d", &i1) == 1) {
            p->bones = i1;
        } else if (sscanf(line, "snap %d", &i1) == 1) {
            p->snap = i1;
        } else if (sscanf(line, "fs2 %d", &i1) == 1) {
            p->hasFs2 = i1;
        } else if (sscanf(line, "dead_s %63s", a) == 1) {
            snprintf(p->deadSampler, sizeof p->deadSampler, "%s", a);
        } else if (sscanf(line, "u %63s %63s %d %d", a, b, &i1, &i2) == 4) {
            P4VkPackUniform u;
            int t = uniform_type(b);

            if (t < 0) {
                fprintf(stderr, "p4vk: pack %016llx: uniform type %s unsupported\n", (unsigned long long)e->key, b);
                continue;
            }
            memset(&u, 0, sizeof u);
            snprintf(u.name, sizeof u.name, "%s", a);
            u.type = t;
            u.count = i1;
            u.offset = i2;
            p->uniform = (P4VkPackUniform *)realloc(p->uniform, (size_t)(p->nUniform + 1) * sizeof(P4VkPackUniform));
            p->uniform[p->nUniform++] = u;
        } else if (sscanf(line, "s %63s %d", a, &i1) == 2) {
            if (p->nSamp < P4VK_MAX_SAMP) {
                snprintf(p->samp[p->nSamp].name, sizeof p->samp[p->nSamp].name, "%s", a);
                p->samp[p->nSamp].binding = i1;
                p->nSamp++;
            }
        } else if (sscanf(line, "a %d %63s", &i1, a) == 2) {
            if (p->nAttr < P4VK_MAX_ATTR) {
                p->attrUint[p->nAttr] = !strcmp(a, "uvec4");
                p->attrLoc[p->nAttr++] = i1;
            }
        }
    }
}

/* a program of the pack file: index entry by key, inflate the chunk, point the SPIR-V into it */
static int load_from_blob(Ent *e)
{
    size_t lo = 0, hi = sBlobN;
    const uint8_t *idx = sBlob + 16;

    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        uint64_t k;

        memcpy(&k, idx + mid * 24, 8);
        if (k == e->key) {
            uint32_t off, packed, raw, len[4], at, j;
            uint8_t *buf;
            char *meta;
            size_t got;

            memcpy(&off, idx + mid * 24 + 8, 4);
            memcpy(&packed, idx + mid * 24 + 12, 4);
            memcpy(&raw, idx + mid * 24 + 16, 4);
            if ((size_t)off + packed > sBlobLen || raw < 16) {
                return 0;
            }
            buf = (uint8_t *)malloc((size_t)raw + 8);
            if (buf == NULL) {
                return 0;
            }
            got = tinfl_decompress_mem_to_mem(buf, raw, sBlob + off, packed, 0);
            if (got != raw) {
                free(buf);
                return 0;
            }
            memcpy(len, buf, 16);
            at = 16;
            meta = (char *)malloc((size_t)len[0] + 1);
            memcpy(meta, buf + at, len[0]);
            meta[len[0]] = 0;
            parse_meta(e, meta);
            free(meta);
            at += (len[0] + 3) & ~3u;
            e->p.vs = (const uint32_t *)(void *)(buf + at);
            e->p.vsBytes = len[1];
            at += (len[1] + 3) & ~3u;
            e->p.fs = (const uint32_t *)(void *)(buf + at);
            e->p.fsBytes = len[2];
            at += (len[2] + 3) & ~3u;
            if (len[3] != 0 && e->p.hasFs2) {
                e->p.fs2 = (const uint32_t *)(void *)(buf + at);
                e->p.fs2Bytes = len[3];
            }
            e->raw = buf;
            (void)j;
            return len[1] != 0 && len[2] != 0;
        }
        if (k < e->key) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return 0;
}

static int load_entry(Ent *e)
{
    char path[1100];
    size_t n = 0;
    uint8_t *meta, *vs, *fs;
    P4VkPackProgram *p = &e->p;

    if (sBlob != NULL) {
        return load_from_blob(e);
    }
    snprintf(path, sizeof path, "%s/%016llx.meta", sDir, (unsigned long long)e->key);
    meta = slurp(path, &n);
    if (meta == NULL) {
        return 0;
    }
    parse_meta(e, (char *)meta);
    free(meta);
    snprintf(path, sizeof path, "%s/%016llx.vs.spv", sDir, (unsigned long long)e->key);
    vs = slurp(path, &n);
    if (vs == NULL) {
        return 0;
    }
    p->vs = (const uint32_t *)vs;
    p->vsBytes = (uint32_t)n;
    snprintf(path, sizeof path, "%s/%016llx.fs.spv", sDir, (unsigned long long)e->key);
    fs = slurp(path, &n);
    if (fs == NULL) {
        return 0;
    }
    p->fs = (const uint32_t *)fs;
    p->fsBytes = (uint32_t)n;
    if (p->hasFs2) {
        snprintf(path, sizeof path, "%s/%016llx.fs2.spv", sDir, (unsigned long long)e->key);
        fs = slurp(path, &n);
        if (fs != NULL) {
            p->fs2 = (const uint32_t *)fs;
            p->fs2Bytes = (uint32_t)n;
        }
    }
    return 1;
}

void p4vk_devpack_open(const char *devPackDir)
{
    P4HostStat st;
    FILE *f;

    snprintf(sDir, sizeof sDir, "%s", devPackDir != NULL ? devPackDir : "");
    if (sDir[0] != '\0' && p4_host_stat(sDir, &st) == 0 && st.is_file && (f = p4_host_fopen(sDir, "rb")) != NULL) { /* a pack file, not a directory */
        sBlob = (uint8_t *)malloc((size_t)st.size + 1);
        if (sBlob != NULL && fread(sBlob, 1, (size_t)st.size, f) == (size_t)st.size && st.size >= 16 && !memcmp(sBlob, "P4VKPK1", 8)) {
            sBlobLen = (size_t)st.size;
            memcpy(&sBlobN, sBlob + 8, 4);
        } else {
            free(sBlob);
            sBlob = NULL;
            sDir[0] = '\0';
        }
        fclose(f);
    }
}

void p4vk_devpack_close(void)
{
    Ent *e = sEnts;

    while (e != NULL) {
        Ent *next = e->next;

        if (e->raw != NULL) {
            free(e->raw);
        } else {
            free((void *)e->p.vs);
            free((void *)e->p.fs);
            free((void *)e->p.fs2);
        }
        free(e->p.uniform);
        free(e);
        e = next;
    }
    sEnts = NULL;
    free(sBlob);
    sBlob = NULL;
}

const P4VkPackProgram *p4vk_devpack_find(uint64_t srcKey)
{
    Ent *e;

    for (e = sEnts; e != NULL; e = e->next) {
        if (e->key == srcKey) {
            return e->state > 0 ? &e->p : NULL;
        }
    }
    e = (Ent *)calloc(1, sizeof *e);
    if (e == NULL) {
        return NULL;
    }
    e->key = srcKey;
    e->state = sDir[0] != '\0' && load_entry(e) ? 1 : -1;
    e->next = sEnts;
    sEnts = e;
    return e->state > 0 ? &e->p : NULL;
}

void p4vk_devpack_note_miss(uint64_t srcKey, const char *vs, size_t vsLen, const char *fs, size_t fsLen)
{
    const char *dir = getenv("P4VK_DUMP_SHADERS");
    char path[1100];
    FILE *f;

    if (dir == NULL || dir[0] == '\0') {
        return;
    }
    snprintf(path, sizeof path, "%s/%016llx.vs.glsl", dir, (unsigned long long)srcKey);
    if ((f = p4_host_fopen(path, "wb")) != NULL) {
        fwrite(vs, 1, vsLen, f);
        fclose(f);
    }
    snprintf(path, sizeof path, "%s/%016llx.fs.glsl", dir, (unsigned long long)srcKey);
    if ((f = p4_host_fopen(path, "wb")) != NULL) {
        fwrite(fs, 1, fsLen, f);
        fclose(f);
    }
}
