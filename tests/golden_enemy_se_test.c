/* Golden enemy model sounds (src/platform/golden/golden_enemy_se.c): the cue-name -> sequence-slot rules, the SPU ADPCM encoder (round trip), and the .hd/.sq files read back by the
 * port's own SE parsers (src/platform/sound/hd_bank.c). Synthetic data only: the cue-sheet/HCA walk is exercised by real-install runs. */
#include "../src/platform/golden/golden_enemy_se.c"
#include "hd_bank.h"
#include <assert.h>
#include <math.h>

/* the audio readers are not linked into this test: the pure parts above never reach them */
int p4_golden_acb_open(P4GoldenAcb *acb, uint8_t *bytes, size_t size) { (void)acb; (void)bytes; (void)size; abort(); }
void p4_golden_acb_close(P4GoldenAcb *acb) { (void)acb; }
int p4_golden_acb_cue(const P4GoldenAcb *acb, uint32_t id, P4GoldenCue *cue) { (void)acb; (void)id; (void)cue; abort(); }
const P4GoldenWave *p4_golden_awb_find(const P4GoldenAwb *awb, uint32_t id) { (void)awb; (void)id; abort(); }
int p4_golden_hca_info(const uint8_t *bytes, size_t size, P4GoldenHcaInfo *info) { (void)bytes; (void)size; (void)info; abort(); }
int p4_golden_hca_open(P4GoldenHca **d, const uint8_t *b, size_t s, uint64_t k, uint16_t sk, char *r, size_t c) { (void)d; (void)b; (void)s; (void)k; (void)sk; (void)r; (void)c; abort(); }
int p4_golden_hca_pull(P4GoldenHca *d, int16_t *p, uint32_t c) { (void)d; (void)p; (void)c; abort(); }
void p4_golden_hca_close(P4GoldenHca *d) { (void)d; }
int p4_golden_utf_u64(const P4GoldenUtf *u, uint32_t r, const char *c, uint64_t *o) { (void)u; (void)r; (void)c; (void)o; abort(); }
int p4_golden_utf_blob(const P4GoldenUtf *u, uint32_t r, const char *c, uint8_t **d, size_t *s) { (void)u; (void)r; (void)c; (void)d; (void)s; abort(); }
int p4cfg_hca_key(uint64_t *key) { *key = 0; return 0; }

/* the reference SPU ADPCM decoder */
static size_t vag_decode(const uint8_t *in, size_t blocks, int16_t *out, unsigned *last_flag_seen)
{
    int h1 = 0, h2 = 0;
    size_t n = 0;
    for (size_t b = 0; b < blocks; ++b) {
        const uint8_t *p = in + b * 16;
        int shift = p[0] & 15, filter = p[0] >> 4;
        assert(shift <= 12 && filter < 5);
        if (p[1] == 7) { *last_flag_seen = 7; break; }
        for (unsigned i = 0; i < 28; ++i) {
            int nib = (p[2 + i / 2] >> (4 * (i & 1))) & 15;
            if (nib & 8) nib -= 16;
            int rec = ((nib * 4096) >> shift) + (h1 * vag_f0[filter] + h2 * vag_f1[filter]) / 64;
            if (rec > 32767) rec = 32767;
            if (rec < -32768) rec = -32768;
            out[n++] = (int16_t)rec;
            h2 = h1; h1 = rec;
        }
        *last_flag_seen = p[1];
    }
    return n;
}

int main(void)
{
    /* slot rules */
    assert(p4_golden_enemy_se_slot("em001", "slimemove", 1, 2) == 0 && p4_golden_enemy_se_slot("em001", "slimegrowl", 0, 2) == 1);
    assert(p4_golden_enemy_se_slot("em064", "slimegrowl", 0, 2) == 0 && p4_golden_enemy_se_slot("EM064", "slimemove", 1, 2) == 1);
    assert(p4_golden_enemy_se_slot("em0c7", "diceattack", 0, 2) == 1 && p4_golden_enemy_se_slot("em0c6", "diceattack", 0, 2) == 0);
    assert(p4_golden_enemy_se_slot("em0df", "swordattack", 0, 2) == 0 && p4_golden_enemy_se_slot("em0df", "swordmagic", 1, 2) == 1);
    assert(p4_golden_enemy_se_slot("em150", "foomagic", 0, 2) == 1 && p4_golden_enemy_se_slot("em150", "fooattack", 1, 2) == 0);
    assert(p4_golden_enemy_se_slot("em150", "bar01", 1, 2) == 0 && p4_golden_enemy_se_slot("em150", "bar02", 0, 2) == 1);
    assert(p4_golden_enemy_se_slot("em150", "dummy", 0, 1) == -1 && p4_golden_enemy_se_slot("em150", "", 0, 1) == -1);

    /* the encoder: 2200 samples of a decaying tone, decoded back */
    enum { N = 2200 };
    static int16_t pcm[N], back[N + 28];
    for (unsigned i = 0; i < N; ++i) pcm[i] = (int16_t)(12000.0 * exp(-(double)i / 900.0) * sin(i * 0.21) + 3000.0 * sin(i * 0.9));
    static uint8_t vag[8192];
    size_t bytes = p4_golden_vag_encode(pcm, N, vag);
    assert(bytes == p4_golden_vag_size(N) && bytes == ((N + 27) / 28 + 1) * 16);
    unsigned flag = 0;
    size_t decoded = vag_decode(vag, bytes / 16, back, &flag);
    assert(decoded == (N + 27) / 28 * 28 && flag == 7 && vag[bytes - 32 + 1] == 1 && vag[bytes - 16 + 1] == 7);
    double signal = 0, noise = 0;
    for (unsigned i = 0; i < N; ++i) { signal += (double)pcm[i] * pcm[i]; double d = (double)pcm[i] - back[i]; noise += d * d; }
    assert(10.0 * log10(signal / (noise + 1.0)) > 22.0);
    for (size_t b = 0; b + 2 < bytes / 16; ++b) assert(vag[b * 16 + 1] == 0);   /* only the last data block carries the end flag */

    /* the files: three waves, slot 0 plays two (a tone per note), slot 1 one */
    const uint32_t offsets[3] = {0, 3200, 5008}, rates[3] = {44100, 32000, 44100};
    const uint16_t tone_vag[3] = {1, 2, 0};
    size_t hd_size = 0, sq_size = 0;
    uint8_t *hd = make_hd(3, offsets, rates, 3, tone_vag, 9000, &hd_size);
    SlotNote notes[2][MAX_NOTES] = {{{0, 0}, {350, 1}}, {{120, 2}}};
    const unsigned count[2] = {2, 1};
    uint8_t *sq = make_sq((const SlotNote (*)[MAX_NOTES])notes, count, 2, &sq_size);
    assert(hd && sq && hd_size % 16 == 0);
    P4HdBank bank;
    assert(p4hd_parse(hd, (uint32_t)hd_size, &bank) == 0);
    assert(bank.nvags == 3 && bank.vags[1].offset == 3200 && bank.vags[1].rate == 32000 && bank.vags[2].offset == 5008);
    assert(bank.nsets == 1 && bank.sets[0].ntones == 3 && bank.sets[0].lowest == 0);
    for (unsigned t = 0; t < 3; ++t) assert(bank.sets[0].tones[t].vag == tone_vag[t] && bank.sets[0].tones[t].vol == 0x7f && bank.sets[0].tones[t].pan == 0x40);
    assert(hd[0x20] == (9000 & 255) && hd[0x21] == (9000 >> 8));
    P4Sq parsed;
    assert(p4sq_parse(sq, (uint32_t)sq_size, &parsed) == 0);
    assert(parsed.nsets == 1 && parsed.sets[0].nseqs == 2 && parsed.sets[0].ticks_per_sec == 1000);
    P4SqEvent ev;
    uint32_t pos = 0;
    const P4SqSeq *s0 = &parsed.sets[0].seqs[0], *s1 = &parsed.sets[0].seqs[1];
    assert(p4sq_next_event(s0, &pos, &ev) == 1 && ev.type == P4SQ_NOTE_ON && ev.delta == 0 && ev.tone == 0 && ev.vel == 0x7f);
    assert(p4sq_next_event(s0, &pos, &ev) == 1 && ev.type == P4SQ_NOTE_ON && ev.delta == 350 && ev.tone == 1);
    assert(p4sq_next_event(s0, &pos, &ev) == 1 && ev.type == P4SQ_END);
    pos = 0;
    assert(p4sq_next_event(s1, &pos, &ev) == 1 && ev.type == P4SQ_NOTE_ON && ev.delta == 120 && ev.tone == 2);
    assert(p4sq_next_event(s1, &pos, &ev) == 1 && ev.type == P4SQ_END);
    p4sq_free(&parsed);
    p4hd_free(&bank);
    free(hd); free(sq);
    /* an empty slot is an empty sequence */
    const unsigned none[2] = {0, 0};
    sq = make_sq((const SlotNote (*)[MAX_NOTES])notes, none, 2, &sq_size);
    assert(sq && p4sq_parse(sq, (uint32_t)sq_size, &parsed) == 0);
    pos = 0;
    assert(p4sq_next_event(&parsed.sets[0].seqs[0], &pos, &ev) == 1 && ev.type == P4SQ_END);
    p4sq_free(&parsed);
    free(sq);
    /* boss cue names: two hex digits (the PS2 animation id), '_', a letter or two-digit variant; nothing else qualifies */
    {
        unsigned a = 99, v = 99;
        assert(p4_golden_enemy_se_boss_cue("04_a", &a, &v) && a == 4 && v == 0);
        assert(p4_golden_enemy_se_boss_cue("0b_c", &a, &v) && a == 0xb && v == 2);
        assert(p4_golden_enemy_se_boss_cue("16_b", &a, &v) && a == 0x16 && v == 1);
        assert(p4_golden_enemy_se_boss_cue("14_01", &a, &v) && a == 0x14 && v == 1);
        assert(p4_golden_enemy_se_boss_cue("0D_00", &a, &v) && a == 0xd && v == 0);
        assert(!p4_golden_enemy_se_boss_cue("stomp", NULL, NULL) && !p4_golden_enemy_se_boss_cue("SE_00", NULL, NULL) && !p4_golden_enemy_se_boss_cue("04", NULL, NULL));
        assert(!p4_golden_enemy_se_boss_cue("toad_a", NULL, NULL) && !p4_golden_enemy_se_boss_cue("04_ab", NULL, NULL) && !p4_golden_enemy_se_boss_cue("04_0", NULL, NULL));
        assert(!p4_golden_enemy_se_boss_cue("aniki01a", NULL, NULL) && !p4_golden_enemy_se_boss_cue("01", NULL, NULL) && !p4_golden_enemy_se_boss_cue(NULL, NULL, NULL));
    }
    /* a bank with five sequences (a boss): the files read back, every sequence has its own notes */
    {
        SlotNote bn[5][MAX_NOTES];
        unsigned bc[5] = {1, 2, 0, 1, 1};
        memset(bn, 0, sizeof bn);
        bn[0][0] = (SlotNote){0, 0}; bn[1][0] = (SlotNote){10, 1}; bn[1][1] = (SlotNote){2000, 2}; bn[3][0] = (SlotNote){5, 3}; bn[4][0] = (SlotNote){0, 4};
        uint8_t *bsq = make_sq((const SlotNote (*)[MAX_NOTES])bn, bc, 5, &sq_size);
        P4Sq bp;
        P4SqEvent e;
        uint32_t at = 0;
        assert(bsq && p4sq_parse(bsq, (uint32_t)sq_size, &bp) == 0 && bp.nsets == 1 && bp.sets[0].nseqs == 5);
        assert(p4sq_next_event(&bp.sets[0].seqs[1], &at, &e) == 1 && e.type == P4SQ_NOTE_ON && e.delta == 10 && e.tone == 1);
        assert(p4sq_next_event(&bp.sets[0].seqs[1], &at, &e) == 1 && e.type == P4SQ_NOTE_ON && e.delta == 1990 && e.tone == 2);
        at = 0;
        assert(p4sq_next_event(&bp.sets[0].seqs[2], &at, &e) == 1 && e.type == P4SQ_END);
        at = 0;
        assert(p4sq_next_event(&bp.sets[0].seqs[4], &at, &e) == 1 && e.type == P4SQ_NOTE_ON && e.tone == 4);
        p4sq_free(&bp); free(bsq);
        assert(!make_sq((const SlotNote (*)[MAX_NOTES])bn, bc, 1, &sq_size) && !make_sq((const SlotNote (*)[MAX_NOTES])bn, bc, MAX_SEQ + 1, &sq_size));
    }
    /* the animation map: registered per model (any case), a sequence range per animation id; unknown models and ids have none */
    {
        BossMap map;
        unsigned first = 77;
        memset(&map, 0, sizeof map);
        map.count = 2; map.entry[0].anim = 4; map.entry[0].first = 0; map.entry[0].n = 2; map.entry[1].anim = 0xb; map.entry[1].first = 2; map.entry[1].n = 1;
        boss_map_set("em100", &map);
        assert(p4_golden_enemy_se_anim_sequences("em100", 4, &first) == 2 && first == 0);
        assert(p4_golden_enemy_se_anim_sequences("EM100", 0xb, &first) == 1 && first == 2);
        assert(p4_golden_enemy_se_anim_sequences("em100", 5, &first) == 0 && p4_golden_enemy_se_anim_sequences("em101", 4, &first) == 0 && !p4_golden_enemy_se_anim_sequences(NULL, 4, &first));
        map.entry[0].n = 3; boss_map_set("em100", &map);                              /* a rebuilt bank replaces the map */
        assert(p4_golden_enemy_se_anim_sequences("em100", 4, &first) == 3);
    }
    puts("golden_enemy_se: passed");
    return 0;
}
