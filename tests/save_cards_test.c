/* Desktop memory cards (include/p4pc/save_cards.h, src/platform/memcard/save_cards.c): card names, the folder of a card, listing and the export zip, on a scratch profile. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#define getpid _getpid
#else
#include <unistd.h>
#endif

#include "p4pc/hostpath.h"
#include "p4pc/os.h"
#include "p4pc/save_cards.h"

uint32_t p4report_crc32(uint32_t crc, const void *data, size_t n);

static int failures;

#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            failures++;                                                  \
        }                                                                \
    } while (0)

static char root[300];

static void path_of(char *out, size_t cap, const char *rel)
{
    snprintf(out, cap, "%s/%s", root, rel);
}

static void make_dir(const char *rel)
{
    char p[700];

    path_of(p, sizeof p, rel);
    p4_host_mkdir(p);
}

static void write_text(const char *rel, const char *text)
{
    char p[700];
    FILE *f;

    path_of(p, sizeof p, rel);
    f = p4_host_fopen(p, "wb");
    CHECK(f != NULL);
    if (f != NULL) {
        fputs(text, f);
        fclose(f);
    }
}

static void remove_tree(const char *dir);
static void rm_visit(const char *name, void *user)
{
    char p[900];
    P4HostStat st;

    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
        return;
    }
    snprintf(p, sizeof p, "%s/%s", (const char *)user, name);
    if (p4_host_stat(p, &st) == 0 && st.is_dir) {
        remove_tree(p);
    } else {
        p4_host_remove(p);
    }
}
static void remove_tree(const char *dir)
{
    p4_os_list_dir(dir, rm_visit, (void *)dir);
    p4_os_rmdir(dir);
}

typedef struct {
    char names[8][40];
    int saves[8];
    int count;
} Listing;

static void visit(const char *name, int saves, void *user)
{
    Listing *l = user;

    if (l->count < 8) {
        snprintf(l->names[l->count], sizeof l->names[0], "%s", name);
        l->saves[l->count++] = saves;
    }
}

/* ---- a reader for the stored zip ---- */

static unsigned char *zbytes;
static size_t zlen;

static unsigned rd16(const unsigned char *p) { return p[0] | p[1] << 8; }
static uint32_t rd32(const unsigned char *p) { return rd16(p) | (uint32_t)rd16(p + 2) << 16; }

static int load_zip(const char *path, char names[][100], const unsigned char **data, uint32_t *sizes, int max)
{
    FILE *f = p4_host_fopen(path, "rb");
    size_t at;
    int n;

    free(zbytes);
    zbytes = NULL;
    if (f == NULL) {
        return -1;
    }
    fseek(f, 0, SEEK_END);
    zlen = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    zbytes = malloc(zlen);
    if (zbytes == NULL || fread(zbytes, 1, zlen, f) != zlen || zlen < 22 || rd32(zbytes + zlen - 22) != 0x06054b50u) {
        fclose(f);
        return -1;
    }
    fclose(f);
    n = (int)rd16(zbytes + zlen - 22 + 10);
    at = rd32(zbytes + zlen - 22 + 16);
    for (int i = 0; i < n && i < max; i++) {
        const unsigned char *h = zbytes + at;
        unsigned name_len = rd16(h + 28);
        size_t local = rd32(h + 42);
        uint32_t size = rd32(h + 24), crc = rd32(h + 16);

        if (rd32(h) != 0x02014b50u || name_len >= 100 || rd16(h + 10) != 0) {
            return -1;
        }
        memcpy(names[i], h + 46, name_len);
        names[i][name_len] = '\0';
        data[i] = zbytes + local + 30 + rd16(zbytes + local + 26) + rd16(zbytes + local + 28);
        sizes[i] = size;
        if (rd32(zbytes + local) != 0x04034b50u || p4report_crc32(0, data[i], size) != crc || rd32(zbytes + local + 18) != size) {
            return -1;
        }
        at += 46 + name_len;
    }
    return n;
}

int main(void)
{
    char out[700], zip[700], message[300], names[40][100];
    const unsigned char *data[40];
    uint32_t sizes[40];
    Listing l;
    int n;

    /* names */
    CHECK(p4cards_name_valid("Old save") && p4cards_name_valid("a") && p4cards_name_valid("P4_G-2"));
    CHECK(!p4cards_name_valid("") && !p4cards_name_valid(NULL) && !p4cards_name_valid(" x") && !p4cards_name_valid("x "));
    CHECK(!p4cards_name_valid("a/b") && !p4cards_name_valid("..") && !p4cards_name_valid("a\\b") && !p4cards_name_valid("a.b") && !p4cards_name_valid("C:x"));
    CHECK(p4cards_name_valid("123456789012345678901234") && !p4cards_name_valid("1234567890123456789012345"));
    CHECK(!p4cards_name_valid("default") && p4cards_name_valid("defaults") && p4cards_name_valid("Default 2"));
    CHECK(!p4cards_name_valid("na\xC3\xAFve") && !p4cards_name_valid("tab\there"));

    /* the folder of a card */
    CHECK(p4cards_root("/p/Persona4", NULL, out, sizeof out) == 0 && strcmp(out, "/p/Persona4/save") == 0);
    CHECK(p4cards_root("/p/Persona4", "", out, sizeof out) == 0 && strcmp(out, "/p/Persona4/save") == 0);
    CHECK(p4cards_root("/p/Persona4", "Old save", out, sizeof out) == 0 && strcmp(out, "/p/Persona4/cards/Old save") == 0);
    CHECK(p4cards_root("/p/Persona4", "../x", out, sizeof out) == -1 && p4cards_root(NULL, "a", out, sizeof out) == -1 && p4cards_root("", "a", out, sizeof out) == -1);
    CHECK(p4cards_root("/p/Persona4", "Old save", out, 10) == -1);

    /* --card NAME comes out of argv wherever it stands, and the rest keeps its order */
    {
        char *argv[] = {"p4pc", "--card", "Old save", "--import-save", "x.psu", "--card", "Last", NULL};
        int argc = 7;
        char card[P4CARDS_NAME_MAX + 1];

        CHECK(p4cards_strip_card(&argc, argv, card, sizeof card) == 2 && argc == 3 && strcmp(card, "Last") == 0);
        CHECK(strcmp(argv[0], "p4pc") == 0 && strcmp(argv[1], "--import-save") == 0 && strcmp(argv[2], "x.psu") == 0 && argv[3] == NULL);
    }
    {
        char *argv[] = {"p4pc", "SLUS_217.82", NULL};
        int argc = 2;
        char card[P4CARDS_NAME_MAX + 1] = "keep";

        CHECK(p4cards_strip_card(&argc, argv, card, sizeof card) == 0 && argc == 2 && strcmp(card, "keep") == 0);
    }
    {
        char *argv[] = {"p4pc", "--card", "../evil", NULL};
        char *tail[] = {"p4pc", "--card", NULL};
        int argc = 3, argc2 = 2;
        char card[P4CARDS_NAME_MAX + 1];

        CHECK(p4cards_strip_card(&argc, argv, card, sizeof card) == -1 && argc == 3 && strcmp(argv[1], "--card") == 0);
        CHECK(p4cards_strip_card(&argc2, tail, card, sizeof card) == -1 && argc2 == 2);
    }

    snprintf(root, sizeof root, "save_cards_test_%d", (int)getpid());
    remove_tree(root);
    p4_host_mkdir(root);
    make_dir("save");
    make_dir("save/mc0");
    make_dir("save/mc0/BASLUS-21782Save0");
    make_dir("save/mc0/BASLUS-21782Save10");
    make_dir("save/mc0/BASLUS-21782Save2");
    make_dir("save/mc0/BASLUS-21782Save16"); /* not a slot */
    make_dir("save/mc0/Other");
    write_text("save/mc0/BASLUS-21782Save0/BASLUS-21782Save0", "DATA0");
    write_text("save/mc0/BASLUS-21782Save0/icon.sys", "SYS0");
    write_text("save/mc0/BASLUS-21782Save0/.p4save-meta", "META0");
    write_text("save/mc0/BASLUS-21782Save10/BASLUS-21782Save10", "DATA10");
    write_text("save/mc0/BASLUS-21782Save2/BASLUS-21782Save2", "DATA2");
    write_text("save/mc0/stray.txt", "x");
    make_dir("cards");
    make_dir("cards/Old save");
    make_dir("cards/Old save/mc0");
    make_dir("cards/Old save/mc0/BASLUS-21782Save1");
    write_text("cards/Old save/mc0/BASLUS-21782Save1/BASLUS-21782Save1", "OLD1");
    make_dir("cards/bad.name");
    write_text("cards/a file", "not a card");
    make_dir("cards/Empty");

    memset(&l, 0, sizeof l);
    CHECK(p4cards_list(root, visit, &l) == 0);
    CHECK(l.count == 3 && strcmp(l.names[0], "default") == 0 && l.saves[0] == 3);
    CHECK(strcmp(l.names[1], "Empty") == 0 && l.saves[1] == 0 && strcmp(l.names[2], "Old save") == 0 && l.saves[2] == 1);

    /* a profile with no cards folder lists only the default card */
    make_dir("fresh");
    path_of(out, sizeof out, "fresh");
    memset(&l, 0, sizeof l);
    CHECK(p4cards_list(out, visit, &l) == 0 && l.count == 1 && l.saves[0] == 0);

    /* export: every file of every save, slots in order, CRCs right, nothing else */
    path_of(out, sizeof out, "save/mc0");
    path_of(zip, sizeof zip, "export.zip");
    n = p4cards_export(out, zip, message, sizeof message);
    CHECK(n == 3 && strstr(message, "exported 3 save(s)") != NULL);
    n = load_zip(zip, names, data, sizes, 40);
    CHECK(n == 5);
    if (n == 5) {
        int has_meta = 0, has_sys = 0;

        CHECK(strcmp(names[n - 3], "BASLUS-21782Save2/BASLUS-21782Save2") == 0 || strcmp(names[n - 2], "BASLUS-21782Save2/BASLUS-21782Save2") == 0);
        CHECK(strcmp(names[n - 1], "BASLUS-21782Save10/BASLUS-21782Save10") == 0 && sizes[n - 1] == 6 && memcmp(data[n - 1], "DATA10", 6) == 0);
        for (int i = 0; i < n; i++) {
            has_meta |= strcmp(names[i], "BASLUS-21782Save0/.p4save-meta") == 0 && sizes[i] == 5 && memcmp(data[i], "META0", 5) == 0;
            has_sys |= strcmp(names[i], "BASLUS-21782Save0/icon.sys") == 0 && sizes[i] == 4;
            CHECK(strstr(names[i], "stray") == NULL && strstr(names[i], "Other") == NULL && strstr(names[i], "Save16") == NULL && strstr(names[i], "..") == NULL);
        }
        CHECK(has_meta && has_sys);
        CHECK(strncmp(names[0], "BASLUS-21782Save0/", 18) == 0); /* slot 0 first */
    }
    /* it never overwrites, and an empty card or a bad folder is an error in words, with no file left */
    CHECK(p4cards_export(out, zip, message, sizeof message) == -1 && strstr(message, "exists already") != NULL);
    path_of(out, sizeof out, "cards/Empty/mc0");
    make_dir("cards/Empty/mc0");
    path_of(zip, sizeof zip, "empty.zip");
    CHECK(p4cards_export(out, zip, message, sizeof message) == -1 && strstr(message, "no saves") != NULL);
    {
        char part[800];
        P4HostStat st;

        CHECK(p4_host_stat(zip, &st) != 0);
        snprintf(part, sizeof part, "%s.part", zip);
        CHECK(p4_host_stat(part, &st) != 0);
    }
    path_of(out, sizeof out, "nothing/here");
    CHECK(p4cards_export(out, zip, message, sizeof message) == -1 && message[0] != '\0');
    CHECK(p4cards_export(NULL, zip, message, sizeof message) == -1);

    free(zbytes);
    if (getenv("SAVE_CARDS_TEST_KEEP") == NULL) {
        remove_tree(root);
    }
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("save_cards_test: ok\n");
    return 0;
}
