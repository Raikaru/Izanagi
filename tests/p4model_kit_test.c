/* Animation kits (src/platform/models/p4model_retarget.c, p4model_donor.c, p4model_kit.c): synthetic RMDs (a host and a donor
 * skeleton, one animated slot, an attach entry) are read, retargeted and cooked; the test checks the world-rotation copy, the
 * pelvis-height scale of root motion, that the driven grip dummy puts the weapon relative to the hand as on the donor, the kit's
 * own check, its cache and the RtAnim chunk. No retail bytes. */
#include "../src/platform/models/p4model_donor.h"
#include "../src/platform/models/p4model_rmd.h"
#include "../src/platform/models/p4model_retarget.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "p4model_kit_fixture.h"

static double keys_error;

int main(void)
{
    const float *grip_pos = kit_grip_position;
    const float no_attach[3] = {0, 0, 0};
    Buf host_rmd, donor_rmd;
    kit_fixture_pair(&host_rmd, &donor_rmd);

    P4Rmd h, d;
    char error[256];
    assert(!p4_rmd_parse(host_rmd.p, host_rmd.n, &h, error, sizeof error));
    assert(!p4_rmd_parse(donor_rmd.p, donor_rmd.n, &d, error, sizeof error));
    assert(h.nodeCount == 4 && h.frameCount == 4 && h.nodeId[3] == 5023 && h.attachCount == 1 && h.slotCount == 1 &&
           h.slots[0].animation == 0);
    assert(p4_rmd_attach(&d, 500)->node == 5019 && p4_rmd_node_index(&d, 1075) == 2);
    P4RmdClip clip;
    assert(!p4_rmd_clip(&d, 0, &clip, error, sizeof error));
    assert(clip.nodes == 4 && clip.tracks[0].count == 2 && fabs(clip.duration - 1.0) < 1e-9);
    p4_rmd_clip_free(&clip);
    /* a truncated file is refused with a reason, not read */
    P4Rmd bad;
    assert(p4_rmd_parse(donor_rmd.p, 40, &bad, error, sizeof error) && error[0]);

    /* cook a kit */
    uint8_t row[P4_KIT_ROW_BYTES];
    for (size_t i = 0; i < sizeof row; ++i) row[i] = (uint8_t)(i * 7 + 1);
    const char *source = "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff";
    P4KitRmdDonor in;
    memset(&in, 0, sizeof in);
    in.host = host_rmd.p; in.hostSize = host_rmd.n;
    in.donor = donor_rmd.p; in.donorSize = donor_rmd.n;
    in.row = row;
    in.hasKind = 1;
    in.kind = 5;
    in.unit = 1;
    in.source = source;
    in.grip = 1;
    in.gripDummy = P4_KIT_GRIP_DUMMY;
    uint8_t *blob;
    size_t size;
    int cooked = p4_kit_cook_rmd_donor(&in, &blob, &size, error, sizeof error);
    if (cooked) fprintf(stderr, "cook: %s\n", error);
    assert(!cooked);
    const P4KitHeader *kit = p4_kit_header(blob);
    assert(!p4_kit_check(blob, size));
    assert(kit->animations == 1 && kit->nodes == 4 && kit->gripMode == P4_KIT_GRIP_DRIVEN && kit->gripNode == 5023 && kit->hasRow &&
           !memcmp(kit->row, row, sizeof row) && kit->hasKind && kit->kind == 5 && !strcmp(kit->source, source) && p4_kit_node_ids(blob)[3] == 5023);

    /* decode the kit's slot-0 keys at t = 1 and do forward kinematics on the host skeleton */
    const P4ModelCookedAnimation *a = p4_kit_animation(blob, 0);
    assert(a->slot == 0 && fabs(a->duration - 1.0) < 1e-6);
    /* whole-frame durations never divide to a frame short: the field attack waits for (u32)(time / (1/30f)) to reach its end frame */
    {
        const volatile float frame = 1.0f / 30.0f;
        assert((uint32_t)(a->duration / frame) == 30);
    }
    const P4ModelCookedTrack *tracks = (const P4ModelCookedTrack *)(const void *)(blob + a->tracksOffset);
    double q[4][4], t[4][3];
    for (int n = 0; n < 4; ++n) {
        /* the pelvis and hand turn evenly (two keys); the weapon dummy swings the weapon on an arc, so it keeps keys in between */
        assert(tracks[n].keys >= 2 && (n != 1 || tracks[n].keys == 2) && (n != 3 || tracks[n].keys > 2));
        const P4ModelCookedKey *k = (const P4ModelCookedKey *)(const void *)(blob + tracks[n].keysOffset) + tracks[n].keys - 1;
        for (int c = 0; c < 4; ++c) {
            uint32_t bits = (uint32_t)(k->rotation[c] & 0x8000u) << 16;
            if (k->rotation[c] & 0x7FFF) bits |= (((uint32_t)(k->rotation[c] & 0x7800u) << 12) + 0x38000000u) | ((uint32_t)(k->rotation[c] & 0x07FFu) << 12);
            float f;
            memcpy(&f, &bits, 4);
            q[n][c] = f;
        }
        double norm = sqrt(q[n][0] * q[n][0] + q[n][1] * q[n][1] + q[n][2] * q[n][2] + q[n][3] * q[n][3]);
        for (int c = 0; c < 4; ++c) q[n][c] /= norm;
        for (int c = 0; c < 3; ++c) {
            uint32_t bits = (uint32_t)(k->translation[c] & 0x8000u) << 16;
            if (k->translation[c] & 0x7FFF) bits |= (((uint32_t)(k->translation[c] & 0x7800u) << 12) + 0x38000000u) | ((uint32_t)(k->translation[c] & 0x07FFu) << 12);
            float f;
            memcpy(&f, &bits, 4);
            t[n][c] = f * a->translationScale[c] + a->translationOffset[c];
        }
    }
    /* the pelvis took the donor's yaw (world rotation copy) and rose by the donor's 10 units scaled by 90 / 100 */
    assert(fabs(q[1][1] - sin(M_PI / 4)) < 2e-3 && fabs(q[1][3] - cos(M_PI / 4)) < 2e-3);
    assert(fabs(t[1][1] - (90 + 10 * 0.9)) < 0.05);
    /* bone lengths stay the host's: the hand sits 10 units from the pelvis, not the donor's 12 */
    assert(fabs(t[2][0] - 10) < 0.05 && fabs(t[2][1]) < 0.05);
    /* the hand's world rotation is the donor's: pelvis yaw 90 + hand yaw 45 = 135 in the donor, so the host's local hand is 45 */
    assert(fabs(q[2][1] - sin(M_PI / 8)) < 2e-3);

    /* the weapon, relative to the hand, as on the donor: donor weapon = attach (0,2,3) on dummy under hand, dummy local (0,5,0) yaw 30 */
    {
        /* column convention: v_hand = R_hand_inv * (weapon_world - hand_world); donor: weapon = hand + R_hand * (R_dummy * attach + dummy_t) */
        const double yawd = M_PI / 6, c = cos(yawd), s = sin(yawd);
        const double ar[3] = {c * grip_pos[0] + s * grip_pos[2], grip_pos[1], -s * grip_pos[0] + c * grip_pos[2]}; /* R_y(30) * attach */
        const double expect[3] = {ar[0] + 0, ar[1] + 5, ar[2] + 0};                                              /* + dummy_t (0,5,0) */
        /* host: weapon = dummy (identity attach) = hand + R_hand * t_dummy_local ... the dummy's world rotation is R_hand * R_dummy_local */
        /* weapon position in the hand frame on the host is the dummy's local translation (identity attach) */
        assert(fabs(t[3][0] - expect[0]) < 0.05 && fabs(t[3][1] - expect[1]) < 0.05 && fabs(t[3][2] - expect[2]) < 0.05);
        /* and the dummy's local rotation is the donor dummy's yaw (the weapon's orientation in the hand frame) */
        assert(fabs(2 * atan2(q[3][1], q[3][3]) - yawd) < 6e-3);
        keys_error = fabs(t[3][0] - expect[0]);
    }

    /* the RtAnim chunk the kit builds */
    {
        char why[128];
        size_t n = p4_kit_animation_stream(blob, 0, NULL, 0, why, sizeof why);
        assert(n > 12 + 20);
        uint8_t *chunk = malloc(n);
        assert(p4_kit_animation_stream(blob, 0, chunk, n, why, sizeof why) == n);
        uint32_t kind, flags;
        memcpy(&kind, chunk, 4);
        memcpy(&flags, chunk + 12 + 16 - 4, 4);
        assert(kind == 0x1B);
        free(chunk);
    }

    /* the cache: stored, loaded, a different source misses, a damaged file misses */
    {
        const char *dir = "p4model_kit_test_cache";
        uint8_t *loaded;
        size_t loaded_size;
        assert(!p4_kit_cache_store(dir, blob, size));
        assert(!p4_kit_cache_load(dir, source, &loaded, &loaded_size) && loaded_size == size && !memcmp(loaded, blob, size));
        free(loaded);
        assert(p4_kit_cache_load(dir, "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff", &loaded, &loaded_size));
        uint8_t *damaged = malloc(size);
        memcpy(damaged, blob, size);
        damaged[size / 2] ^= 0x40;
        assert(p4_kit_check(damaged, size));
        free(damaged);
        char path[256];
        snprintf(path, sizeof path, "%s/%s.p4ak", dir, source);
        remove(path);
        remove(dir);
    }

    /* the donor and host skeletons without the grip dummy: a driven grip is refused with a reason */
    {
        Buf nohost;
        const Frame host2[] = {{9000, -1, {0, 0, 0}}, {1000, 0, {0, 90, 0}}, {1075, 1, {10, 0, 0}}};
        float k2[6 * 8], p2[6] = {0};
        for (int n = 0; n < 3; ++n)
            for (int tt = 0; tt < 2; ++tt) {
                float *k = k2 + (tt * 3 + n) * 8;
                memset(k, 0, 8 * sizeof(float));
                k[0] = (float)tt;
                k[4] = 1;
                k[5] = host2[n].pos[0]; k[6] = host2[n].pos[1];
            }
        rmd(&nohost, host2, 3, k2, 6, 1.0f, 1075, no_attach, p2);
        in.host = nohost.p;
        in.hostSize = nohost.n;
        uint8_t *none;
        size_t none_size;
        assert(p4_kit_cook_rmd_donor(&in, &none, &none_size, error, sizeof error) && strstr(error, "5023"));
        free(nohost.p);
    }

    p4_rmd_free(&h);
    p4_rmd_free(&d);
    free(blob);
    free(host_rmd.p);
    free(donor_rmd.p);
    printf("p4model_kit ok (grip error %.4f)\n", keys_error);
    return 0;
}
