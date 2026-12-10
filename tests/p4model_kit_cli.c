/* Test driver for the animation kit cooker (src/platform/models/p4model_donor.c): cooks a kit from a host and a donor
 * pack member the way a [resource-animation] declaration does, and dumps a cooked slot animation.
 *
 *   p4model_kit_cli cook <host.pac> <host member> <donor.pac> <donor member> <MODEL.TBL|-> <donor row> <grip 0|1> <out.p4ak>
 *   p4model_kit_cli gcook <host.pac> <host member> <Golden install> <Golden host pac key> <Golden donor pac key> <grip.pac> <grip member>
 *                         <Golden MODEL.TBL row> <out.p4ak>     (Golden keys as in data.cpk: model/pack/bc008_c12.pac)
 *   p4model_kit_cli dump <kit.p4ak> <slot>
 *   p4model_kit_cli stream <kit.p4ak> <slot> <out.bin>
 *
 * cook prints "kit <bytes> animations <n>"; dump prints the slot's duration and, per host node, its decoded keys
 * ("node <id> <time> qx qy qz qw tx ty tz"). stream writes the RtAnimAnimation chunk of the slot. */
#include "../src/platform/models/p4model_donor.h"
#include "../src/platform/models/p4model_rmd.h"
#include "p4pc/golden_source.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int read_all(const char *path, uint8_t **data, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    *data = malloc((size_t)n);
    *size = fread(*data, 1, (size_t)n, f);
    fclose(f);
    return *size == (size_t)n ? 0 : -1;
}

static float unpack(uint16_t v)
{
    uint32_t bits = (uint32_t)(v & 0x8000u) << 16;
    if (v & 0x7FFFu) bits |= (((uint32_t)(v & 0x7800u) << 12) + 0x38000000u) | ((uint32_t)(v & 0x07FFu) << 12);
    float f;
    memcpy(&f, &bits, 4);
    return f;
}

int main(int argc, char **argv)
{
    char error[512] = "";
    if (argc >= 10 && !strcmp(argv[1], "cook")) {
        uint8_t *hp, *dp, *tbl = NULL;
        size_t hs, ds, ts = 0;
        const uint8_t *hm, *dm;
        size_t hms, dms;
        if (read_all(argv[2], &hp, &hs) || read_all(argv[4], &dp, &ds) || p4_pack_member(hp, hs, argv[3], &hm, &hms) ||
            p4_pack_member(dp, ds, argv[5], &dm, &dms)) {
            fprintf(stderr, "cannot read the packs\n");
            return 1;
        }
        uint8_t row[P4_KIT_ROW_BYTES];
        P4KitRmdDonor in;
        memset(&in, 0, sizeof in);
        if (strcmp(argv[6], "-")) {
            unsigned r = (unsigned)atoi(argv[7]);
            if (read_all(argv[6], &tbl, &ts) || ts < 4 + (r + 1) * 332) {
                fprintf(stderr, "cannot read the table row\n");
                return 1;
            }
            memcpy(row, tbl + 4 + r * 332 + P4_KIT_ROW_FIRST, sizeof row);
            in.row = row;
        }
        in.host = hm; in.hostSize = hms; in.donor = dm; in.donorSize = dms;
        in.unit = 1;
        in.source = "0000000000000000000000000000000000000000000000000000000000000000";
        in.grip = atoi(argv[8]);
        in.gripDummy = P4_KIT_GRIP_DUMMY;
        uint8_t *blob;
        size_t size;
        if (p4_kit_cook_rmd_donor(&in, &blob, &size, error, sizeof error)) {
            fprintf(stderr, "refused: %s\n", error);
            return 1;
        }
        FILE *f = fopen(argv[9], "wb");
        fwrite(blob, 1, size, f);
        fclose(f);
        printf("kit %zu animations %u\n", size, (unsigned)p4_kit_header(blob)->animations);
        return 0;
    }
    if (argc >= 11 && !strcmp(argv[1], "gcook")) {
        uint8_t *hp, *gp;
        size_t hs, gs;
        const uint8_t *hm, *gm;
        size_t hms, gms;
        if (read_all(argv[2], &hp, &hs) || p4_pack_member(hp, hs, argv[3], &hm, &hms) || read_all(argv[7], &gp, &gs) ||
            p4_pack_member(gp, gs, argv[8], &gm, &gms)) {
            fprintf(stderr, "cannot read the PS2 packs\n");
            return 1;
        }
        char path[1200], reason[256] = "";
        P4GoldenCpk cpk;
        P4GoldenCpkEntry entry;
        uint8_t *pacs[2] = {NULL, NULL}, *bin = NULL;
        size_t sizes[2] = {0, 0}, bin_size = 0;
        const uint8_t *members[2];
        size_t member_sizes[2];
        snprintf(path, sizeof path, "%s/data.cpk", argv[4]);
        if (p4_golden_cpk_open(&cpk, path, reason, sizeof reason)) {
            fprintf(stderr, "data.cpk: %s\n", reason);
            return 1;
        }
        for (int i = 0; i < 2; ++i) {
            if (p4_golden_cpk_find(&cpk, argv[5 + i], &entry) || p4_golden_cpk_read(&cpk, &entry, &pacs[i], &sizes[i], reason, sizeof reason)) {
                fprintf(stderr, "cannot read %s\n", argv[5 + i]);
                return 1;
            }
            const char *base = strrchr(argv[5 + i], '/');
            char name[80];
            snprintf(name, sizeof name, "%.*s.AMD", (int)strlen(base ? base + 1 : argv[5 + i]) - 4, base ? base + 1 : argv[5 + i]);
            if (p4_golden_pak2_find(pacs[i], sizes[i], name, &members[i], &member_sizes[i]) && p4_golden_bin_find(pacs[i], sizes[i], name, &members[i], &member_sizes[i])) {
                fprintf(stderr, "%s has no %s\n", argv[5 + i], name);
                return 1;
            }
        }
        p4_golden_cpk_close(&cpk);
        uint8_t *row = NULL;
        if (strcmp(argv[9], "-")) {
            snprintf(path, sizeof path, "%s/data_e.cpk", argv[4]);
            if (p4_golden_cpk_open(&cpk, path, reason, sizeof reason) || p4_golden_cpk_find(&cpk, "init_free.bin", &entry) ||
                p4_golden_cpk_read(&cpk, &entry, &bin, &bin_size, reason, sizeof reason)) {
                fprintf(stderr, "init_free.bin: %s\n", reason);
                return 1;
            }
            const uint8_t *tbl;
            size_t ts;
            if (p4_golden_bin_find(bin, bin_size, "battle/MODEL.TBL", &tbl, &ts) || ts < 4 + (size_t)(atoi(argv[9]) + 1) * 382) {
                fprintf(stderr, "no Golden MODEL.TBL\n");
                return 1;
            }
            row = (uint8_t *)tbl + 4 + (size_t)atoi(argv[9]) * 382;
        }
        P4KitGoldenDonor in;
        memset(&in, 0, sizeof in);
        in.host = hm; in.hostSize = hms;
        in.goldenHost = members[0]; in.goldenHostSize = member_sizes[0];
        in.donor = members[1]; in.donorSize = member_sizes[1];
        in.gripRmd = gm; in.gripRmdSize = gms;
        in.row = row;
        in.unit = 1;
        in.source = "0000000000000000000000000000000000000000000000000000000000000000";
        uint8_t *blob;
        size_t size;
        if (p4_kit_cook_golden_donor(&in, &blob, &size, error, sizeof error)) {
            fprintf(stderr, "refused: %s\n", error);
            return 1;
        }
        FILE *f = fopen(argv[10], "wb");
        fwrite(blob, 1, size, f);
        fclose(f);
        printf("kit %zu animations %u grip %u node %d\n", size, (unsigned)p4_kit_header(blob)->animations, (unsigned)p4_kit_header(blob)->gripMode, (int)p4_kit_header(blob)->gripNode);
        return 0;
    }
    if (argc >= 4 && (!strcmp(argv[1], "dump") || !strcmp(argv[1], "stream"))) {
        uint8_t *blob;
        size_t size;
        if (read_all(argv[2], &blob, &size) || p4_kit_check(blob, size)) {
            fprintf(stderr, "bad kit\n");
            return 1;
        }
        const unsigned slot = (unsigned)atoi(argv[3]);
        const P4KitHeader *h = p4_kit_header(blob);
        for (uint32_t i = 0; i < h->animations; ++i) {
            const P4ModelCookedAnimation *a = p4_kit_animation(blob, i);
            if (a->slot != slot) continue;
            if (!strcmp(argv[1], "stream")) {
                size_t n = p4_kit_animation_stream(blob, i, NULL, 0, error, sizeof error);
                uint8_t *out = malloc(n);
                p4_kit_animation_stream(blob, i, out, n, error, sizeof error);
                FILE *f = fopen(argv[4], "wb");
                fwrite(out, 1, n, f);
                fclose(f);
                printf("stream %zu\n", n);
                return 0;
            }
            printf("duration %.6f\n", (double)a->duration);
            const P4ModelCookedTrack *tracks = (const P4ModelCookedTrack *)(const void *)(blob + a->tracksOffset);
            for (uint32_t t = 0; t < a->tracks; ++t) {
                const P4ModelCookedKey *keys = (const P4ModelCookedKey *)(const void *)(blob + tracks[t].keysOffset);
                for (uint32_t k = 0; k < tracks[t].keys; ++k) {
                    printf("node %d %.6f", (int)tracks[t].nodeId, (double)keys[k].time);
                    for (int c = 0; c < 4; ++c) printf(" %.6f", (double)unpack(keys[k].rotation[c]));
                    for (int c = 0; c < 3; ++c)
                        printf(" %.5f", (double)(unpack(keys[k].translation[c]) * a->translationScale[c] + a->translationOffset[c]));
                    printf("\n");
                }
            }
            return 0;
        }
        fprintf(stderr, "no slot %u\n", slot);
        return 1;
    }
    fprintf(stderr, "usage: see the file header\n");
    return 2;
}
