/* See include/p4pc/save_cards.h. */
#include "p4pc/save_cards.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "p4pc/hostpath.h"
#include "p4pc/os.h"
#include "p4pc/save_import.h"

uint32_t p4report_crc32(uint32_t crc, const void *data, size_t n); /* src/platform/diag/p4report.c */

#define SLOT_PREFIX "BASLUS-21782Save"
#define EXPORT_MAX_BYTES (64u << 20)
#define EXPORT_MAX_FILES 512

/* ---- names ---- */

static int slot_name(const char *name)
{
    const size_t prefix = sizeof SLOT_PREFIX - 1;
    char *end;
    long n;

    if (strncmp(name, SLOT_PREFIX, prefix) != 0 || name[prefix] == '\0') {
        return -1;
    }
    n = strtol(name + prefix, &end, 10);
    return *end == '\0' && n >= 0 && n <= 15 && (name[prefix] != '0' || name[prefix + 1] == '\0') ? (int)n : -1;
}

typedef struct {
    char (*names)[40];
    size_t count, cap;
} Names;

static void add_name(const char *name, void *user)
{
    Names *l = user;

    if (strcmp(name, ".") != 0 && strcmp(name, "..") != 0 && strlen(name) < sizeof l->names[0] && l->count < l->cap) {
        strcpy(l->names[l->count++], name);
    }
}

static int name_cmp(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

static int join(char *out, size_t cap, const char *a, const char *b)
{
    int n = snprintf(out, cap, "%s/%s", a, b);

    return n > 0 && (size_t)n < cap ? 0 : -1;
}

static int count_saves(const char *root)
{
    static char names[64][40];
    Names l = {names, 0, 64};
    char mc0[1100];
    int saves = 0;

    if (join(mc0, sizeof mc0, root, "mc0") != 0 || p4_os_list_dir(mc0, add_name, &l) != 0) {
        return 0;
    }
    for (size_t i = 0; i < l.count; i++) {
        char p[1200];

        if (slot_name(l.names[i]) >= 0 && join(p, sizeof p, mc0, l.names[i]) == 0 && p4_os_is_dir_nofollow(p)) {
            saves++;
        }
    }
    return saves;
}

int p4cards_list(const char *profile_dir, P4CardsVisit visit, void *user)
{
    static char names[64][40];
    Names l = {names, 0, 64};
    char root[1100], dir[1100];

    if (p4cards_root(profile_dir, NULL, root, sizeof root) != 0) {
        return -1;
    }
    visit("default", count_saves(root), user);
    if (join(dir, sizeof dir, profile_dir, "cards") != 0 || p4_os_list_dir(dir, add_name, &l) != 0) {
        return 0; /* no cards folder: only the default card */
    }
    qsort(l.names, l.count, sizeof l.names[0], name_cmp);
    for (size_t i = 0; i < l.count; i++) {
        char p[1200];

        if (p4cards_name_valid(l.names[i]) && join(p, sizeof p, dir, l.names[i]) == 0 && p4_os_is_dir_nofollow(p)) {
            visit(l.names[i], count_saves(p), user);
        }
    }
    return 0;
}

/* ---- the export zip: stored entries, the CRC from p4report.c ---- */

typedef struct {
    char name[96];
    uint32_t crc, size, offset;
    uint16_t dos_time, dos_date;
} Entry;

typedef struct {
    FILE *f;
    Entry *entries;
    size_t count;
    uint64_t pos;
    uint64_t total;
    int failed;
} Zip;

static void put16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void put32(unsigned char *p, uint32_t v)
{
    put16(p, v & 0xffffu);
    put16(p + 2, v >> 16);
}

static void zip_write(Zip *z, const void *data, size_t n)
{
    if (!z->failed && n > 0 && fwrite(data, 1, n, z->f) != n) {
        z->failed = 1;
    }
    z->pos += n;
}

static void dos_stamp(int64_t t, uint16_t *time_out, uint16_t *date_out)
{
    time_t tt = (time_t)t;
    struct tm *tm = localtime(&tt);

    if (tm == NULL || tm->tm_year < 80) {
        *time_out = 0;
        *date_out = (uint16_t)((0 << 9) | (1 << 5) | 1);
        return;
    }
    *time_out = (uint16_t)((tm->tm_hour << 11) | (tm->tm_min << 5) | (tm->tm_sec / 2));
    *date_out = (uint16_t)(((tm->tm_year - 80) << 9) | ((tm->tm_mon + 1) << 5) | tm->tm_mday);
}

static void zip_add(Zip *z, const char *name, const unsigned char *data, size_t n, int64_t mtime)
{
    unsigned char h[30];
    Entry *e = &z->entries[z->count];

    if (z->count >= EXPORT_MAX_FILES || strlen(name) >= sizeof e->name || z->pos > 0x7fffffffu) {
        z->failed = 1;
        return;
    }
    z->count++;
    snprintf(e->name, sizeof e->name, "%s", name);
    e->crc = p4report_crc32(0, data, n);
    e->size = (uint32_t)n;
    e->offset = (uint32_t)z->pos;
    dos_stamp(mtime, &e->dos_time, &e->dos_date);
    memset(h, 0, sizeof h);
    put32(h, 0x04034b50u);
    put16(h + 4, 20);
    put16(h + 6, 0x0800);
    put16(h + 10, e->dos_time);
    put16(h + 12, e->dos_date);
    put32(h + 14, e->crc);
    put32(h + 18, e->size);
    put32(h + 22, e->size);
    put16(h + 26, (unsigned)strlen(name));
    zip_write(z, h, sizeof h);
    zip_write(z, name, strlen(name));
    zip_write(z, data, n);
}

static void zip_finish(Zip *z)
{
    const uint64_t start = z->pos;
    unsigned char h[46], end[22];

    for (size_t i = 0; i < z->count; i++) {
        const Entry *e = &z->entries[i];

        memset(h, 0, sizeof h);
        put32(h, 0x02014b50u);
        put16(h + 4, 20);
        put16(h + 6, 20);
        put16(h + 8, 0x0800);
        put16(h + 12, e->dos_time);
        put16(h + 14, e->dos_date);
        put32(h + 16, e->crc);
        put32(h + 20, e->size);
        put32(h + 24, e->size);
        put16(h + 28, (unsigned)strlen(e->name));
        put32(h + 42, e->offset);
        zip_write(z, h, sizeof h);
        zip_write(z, e->name, strlen(e->name));
    }
    memset(end, 0, sizeof end);
    put32(end, 0x06054b50u);
    put16(end + 8, (unsigned)z->count);
    put16(end + 10, (unsigned)z->count);
    put32(end + 12, (uint32_t)(z->pos - start));
    put32(end + 16, (uint32_t)start);
    zip_write(z, end, sizeof end);
}

typedef struct {
    Zip *z;
    const char *dir, *slot;
    char *message;
    size_t cap;
} Slot;

static void add_file(const char *name, void *user)
{
    Slot *s = user;
    char path[1300], entry[96];
    P4HostStat st;
    FILE *f;
    unsigned char *data;
    size_t got;

    if (s->z->failed || strcmp(name, ".") == 0 || strcmp(name, "..") == 0 || strlen(name) > 60 || strpbrk(name, "/\\") != NULL) {
        return;
    }
    if (join(path, sizeof path, s->dir, name) != 0 || !p4_os_is_file_nofollow(path) || p4_host_stat(path, &st) != 0 || !st.is_file) {
        return; /* a link or a folder inside a save is not part of it */
    }
    if (st.size > EXPORT_MAX_BYTES || s->z->total + st.size > EXPORT_MAX_BYTES) {
        snprintf(s->message, s->cap, "the saves are larger than %u MiB", EXPORT_MAX_BYTES >> 20);
        s->z->failed = 1;
        return;
    }
    f = p4_host_fopen(path, "rb");
    data = malloc((size_t)st.size + 1);
    if (f == NULL || data == NULL) {
        snprintf(s->message, s->cap, "cannot read %s", name);
        s->z->failed = 1;
        if (f != NULL) {
            fclose(f);
        }
        free(data);
        return;
    }
    got = fread(data, 1, (size_t)st.size, f);
    fclose(f);
    if (got != (size_t)st.size || snprintf(entry, sizeof entry, "%s/%s", s->slot, name) >= (int)sizeof entry) {
        snprintf(s->message, s->cap, "cannot read %s", name);
        s->z->failed = 1;
    } else {
        s->z->total += st.size;
        zip_add(s->z, entry, data, got, st.mtime);
    }
    free(data);
}

int p4cards_export(const char *mc0, const char *zip_path, char *message, size_t cap)
{
    static char names[64][40];
    Names l = {names, 0, 64};
    Zip z;
    char part[1400], slot_dir[1300];
    P4HostStat st;
    int saves = 0;

    if (cap > 0) {
        message[0] = '\0';
    }
    memset(&z, 0, sizeof z);
    if (mc0 == NULL || zip_path == NULL || p4_os_list_dir(mc0, add_name, &l) != 0) {
        snprintf(message, cap, "cannot read the memory card folder");
        return -1;
    }
    if (p4_host_stat(zip_path, &st) == 0) {
        snprintf(message, cap, "%s exists already: choose another name", zip_path);
        return -1;
    }
    qsort(l.names, l.count, sizeof l.names[0], name_cmp);
    if (snprintf(part, sizeof part, "%s.part", zip_path) >= (int)sizeof part) {
        snprintf(message, cap, "the file name is too long");
        return -1;
    }
    z.entries = calloc(EXPORT_MAX_FILES, sizeof *z.entries);
    z.f = p4_host_fopen(part, "wb");
    if (z.entries == NULL || z.f == NULL) {
        snprintf(message, cap, "cannot write %s", zip_path);
        free(z.entries);
        if (z.f != NULL) {
            fclose(z.f);
            p4_host_remove(part);
        }
        return -1;
    }
    /* slots in their own order (0, 1, 2 ... 15), not name order */
    for (int slot = 0; slot < 16 && !z.failed; slot++) {
        for (size_t i = 0; i < l.count; i++) {
            if (slot_name(l.names[i]) == slot && join(slot_dir, sizeof slot_dir, mc0, l.names[i]) == 0 && p4_os_is_dir_nofollow(slot_dir)) {
                Slot s = {&z, slot_dir, l.names[i], message, cap};

                p4_os_list_dir(slot_dir, add_file, &s);
                saves++;
            }
        }
    }
    if (!z.failed && saves == 0) {
        snprintf(message, cap, "there are no saves on this card to export");
        z.failed = 1;
        saves = -1;
    }
    if (!z.failed) {
        zip_finish(&z);
    }
    if (fclose(z.f) != 0) {
        z.failed = 1;
    }
    free(z.entries);
    if (z.failed || p4_os_rename(part, zip_path) != 0) {
        if (message[0] == '\0') {
            snprintf(message, cap, "cannot write %s (is the disk full?)", zip_path);
        }
        p4_host_remove(part);
        return -1;
    }
    snprintf(message, cap, "exported %d save(s) to %s", saves, zip_path);
    return saves;
}

int p4cards_strip_card(int *argc, char **argv, char *name, size_t cap)
{
    int removed = 0;

    for (int i = 1; i < *argc; i++) {
        if (strcmp(argv[i], "--card") == 0 && (i + 1 >= *argc || !p4cards_name_valid(argv[i + 1]) || strlen(argv[i + 1]) >= cap)) {
            return -1;
        }
    }
    for (int i = 1; i < *argc;) {
        if (strcmp(argv[i], "--card") == 0) {
            snprintf(name, cap, "%s", argv[i + 1]);
            for (int k = i; k + 2 <= *argc; k++) {
                argv[k] = argv[k + 2]; /* including the NULL after the last argument */
            }
            *argc -= 2;
            removed++;
        } else {
            i++;
        }
    }
    return removed;
}
