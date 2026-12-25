/* hsyn_se_test: the SE voice (engine/src/platform/sound/hsyn_se.c) against the registers MODHSYN.IRX writes.
 *
 * tests/hsyn_se_expected.h holds hashes of the SPU2 pitch and left/right volume registers per 240 Hz tick of the retail
 * module (run offline on an IOP interpreter, with a model of the SPU's voice envelope level for the module's end-of-release
 * check): 56 synthetic tones that exercise every wave, unit state, random start phase, pan fold and ramp, and, when P4PC_ISO
 * names the disc image, every tone of spu/bse and spu/comse at two velocity and pan settings (0 differences from the module
 * over all 696). The synthetic part always runs. */
#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hd_bank.h"
#include "hsyn_se.h"
#include "vfs.h"

#include "hsyn_se_expected.h"

#define SYN_RATE 32000u /* the VAG of the synthetic tones (bse VAG 13) */

static int failures;

static uint32_t fnv_add(uint32_t h, uint32_t word)
{
    int i;

    for (i = 0; i < 2; i++) {
        h ^= (word >> (8 * i)) & 255u;
        h *= 0x01000193u;
    }
    return h;
}

/* Runs the voice for n ticks and hashes its registers; release at `hold`, ramps at their ticks. */
static uint32_t run(const uint8_t *tone, int note, int vel, int pan, int hold, int n, uint32_t rate, const int *ev, int nev,
                    const unsigned *evv)
{
    P4SeVoice v;
    uint32_t h = 0x811c9dc5u;
    int t, e;

    p4se_reset_random();
    p4se_start(&v, tone, note, vel, pan, rate);
    for (t = 0; t < n; t++) {
        if (t == hold) {
            p4se_release(&v);
        }
        for (e = 0; e < nev; e++) {
            if (ev[2 * e] == t) {
                p4se_ramp(&v, ev[2 * e + 1], evv[2 * e], evv[2 * e + 1]);
            }
        }
        p4se_tick(&v);
        h = fnv_add(h, v.pitch);
        h = fnv_add(h, v.vol_l);
        h = fnv_add(h, v.vol_r);
    }
    return h;
}

static void synthetic(void)
{
    size_t i;

    for (i = 0; i < sizeof syn_cases / sizeof syn_cases[0]; i++) {
        const SynCase *c = &syn_cases[i];
        int ev[4];
        unsigned evv[4];
        int k;
        uint32_t got;

        for (k = 0; k < c->nev && k < 2; k++) {
            ev[2 * k] = c->ev[k].tick;
            ev[2 * k + 1] = c->ev[k].up;
            evv[2 * k] = c->ev[k].ms;
            evv[2 * k + 1] = c->ev[k].val;
        }
        got = run(c->tone, 5, c->vel, c->pan, c->hold, c->n, SYN_RATE, ev, c->nev, evv);
        if (got != c->digest) {
            fprintf(stderr, "hsyn_se_test: FAIL synthetic case %zu: %08x, expected %08x\n", i, (unsigned)got, (unsigned)c->digest);
            failures++;
        }
    }
}

static uint8_t *read_disc(const char *path, uint32_t *size)
{
    int fd = vfs_open(path, 0);
    long long end, got = 0;
    uint8_t *buf;

    if (fd < 0) {
        return NULL;
    }
    end = vfs_seek(fd, 0, 2);
    vfs_seek(fd, 0, 0);
    buf = malloc((size_t)end);
    while (buf != NULL && got < end) {
        int n = vfs_read(fd, buf + got, (int)(end - got > (1 << 20) ? (1 << 20) : end - got));

        if (n <= 0) {
            break;
        }
        got += n;
    }
    vfs_close(fd);
    if (got != end) {
        free(buf);
        return NULL;
    }
    *size = (uint32_t)end;
    return buf;
}

static void disc_bank(const char *name, const DiscDigest *expect, size_t count)
{
    char path[64];
    uint32_t size, s, k;
    uint8_t *hd;
    P4HdBank bank;
    size_t idx = 0;
    int bad = 0;

    snprintf(path, sizeof path, "spu/%s.hd", name);
    hd = read_disc(path, &size);
    if (hd == NULL || p4hd_parse(hd, size, &bank) != 0) {
        fprintf(stderr, "hsyn_se_test: FAIL %s: header\n", name);
        failures++;
        free(hd);
        return;
    }
    for (s = 0; s < bank.nsets; s++) {
        for (k = 0; k < bank.sets[s].ntones; k++) {
            const P4HdTone *t = &bank.sets[s].tones[k];
            uint32_t rate = t->vag < bank.nvags ? bank.vags[t->vag].rate : 22050;
            int c;

            for (c = 0; c < 2; c++, idx++) {
                uint32_t got;

                if (idx >= count) {
                    break;
                }
                got = run(t->raw, (int)(bank.sets[s].lowest + k), c ? 33 : 100, c ? 0x10 : 0x40, 48, expect[idx].n, rate, NULL, 0, NULL);
                if (got != expect[idx].digest) {
                    if (bad++ < 8) {
                        fprintf(stderr, "hsyn_se_test: FAIL %s tone %u/%u setting %d: %08x, expected %08x\n", name, (unsigned)s,
                                (unsigned)k, c, (unsigned)got, (unsigned)expect[idx].digest);
                    }
                    failures++;
                }
            }
        }
    }
    if (idx != count) {
        fprintf(stderr, "hsyn_se_test: FAIL %s: %zu settings run, %zu expected\n", name, idx, count);
        failures++;
    }
    p4hd_free(&bank);
    free(hd);
}

int main(void)
{
    const char *iso = getenv("P4PC_ISO");

    synthetic();
    if (iso != NULL && iso[0] != 0) {
        if (vfs_mount(iso, NULL) != 0) {
            fprintf(stderr, "hsyn_se_test: cannot mount %s\n", iso);
            return 1;
        }
        disc_bank("bse", disc_bse, sizeof disc_bse / sizeof disc_bse[0]);
        disc_bank("comse", disc_comse, sizeof disc_comse / sizeof disc_comse[0]);
    } else {
        fprintf(stderr, "hsyn_se_test: P4PC_ISO not set, disc banks skipped\n");
    }
    if (failures != 0) {
        fprintf(stderr, "hsyn_se_test: %d failure(s)\n", failures);
        return 1;
    }
    puts("hsyn_se_test: ok");
    return 0;
}
