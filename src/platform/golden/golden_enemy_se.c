/* Golden enemy model sounds -> the PS2 model sound bank (golden_enemy_se.h). Original code: the SPU ADPCM encoder is the textbook predictor/shift search, the chunk
 * shapes are those src/platform/sound/hd_bank.h documents. */
#include "golden_enemy_se.h"
#include "p4pc/golden_audio.h"
#include "../config/p4cfg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* bank limits: notes per cue, waves, cues, sequences, tones (one per note; a tone index is one byte in a sequence set) */
enum { MAX_NOTES = 16, MAX_WAVES = 32, MAX_CUES = 32, MAX_SEQ = 32, MAX_TONES = 250 };

static int refuse(char *reason, size_t capacity, const char *text)
{
    if (reason && capacity) snprintf(reason, capacity, "%s", text);
    return -1;
}
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static void wr16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) { for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8 * i)); }

/* ---- cue name -> sequence slot -------------------------------------------------------------------------------------------------------------------------
 * Measured against the disc's 295 enemy banks (every one has two sequences): each Golden cue's waves and start offsets were matched to the notes of the disc sequences
 * (same sounds: the wave lengths agree to a few hundred samples), 556 cues, 461 fully covered, and the slot of a cue name is the same in 94 of the 95 names that occur
 * (slot 0 is the attack voice, 1 the magic voice; family names like slimemove/slimegrowl and rock_drop/rock_move do not follow the attack/magic words, hence the table).
 * The per-model exceptions are the banks where the measured slot differs from the name's usual one. */
typedef struct NameSlot { const char *name; uint8_t slot; } NameSlot;
static const NameSlot name_slots[] = {
    {"8bit01", 0},
    {"8bit07", 1},
    {"aniki01a", 0},
    {"aniki01b", 1},
    {"aniki02a", 0},
    {"aniki02b", 1},
    {"baby01", 0},
    {"baby02", 1},
    {"balanceattack", 0},
    {"balancemagic", 1},
    {"beetleattack", 0},
    {"beetlefly", 1},
    {"butterfly", 0},
    {"butterfly_0", 1},
    {"castlecanon", 0},
    {"castlemove", 1},
    {"cursespell", 1},
    {"deathbreath", 0},
    {"deathbreath_0", 1},
    {"diceattack", 0},
    {"dicedrop", 1},
    {"diceroll", 0},
    {"dna01", 1},
    {"eagleattack", 0},
    {"eaglemagic", 1},
    {"gearchain", 1},
    {"gearround", 0},
    {"growlfat", 0},
    {"growlfat_0", 1},
    {"guardattack", 0},
    {"guardroar", 1},
    {"ironhorseattack", 0},
    {"ironhorsemagic", 1},
    {"king01", 0},
    {"king02", 1},
    {"knightattack", 0},
    {"knightmagic", 1},
    {"lexy01", 0},
    {"lexy03", 1},
    {"lion", 0},
    {"lionmagic", 1},
    {"loversfm1", 0},
    {"loversfm2", 1},
    {"minitank01", 0},
    {"minitank02", 1},
    {"minosattack", 0},
    {"minosmagic", 1},
    {"mothermagic", 1},
    {"motoherattack", 0},
    {"null", 0},
    {"null_0", 1},
    {"old01", 0},
    {"old02", 1},
    {"old03", 0},
    {"phantomattack", 0},
    {"phantommagic", 1},
    {"qpattack", 0},
    {"qpmagic", 1},
    {"ravenattack", 0},
    {"ravenmagic", 1},
    {"robo03", 0},
    {"robo04", 1},
    {"rock_drop", 0},
    {"rock_move", 1},
    {"samuraiattack", 0},
    {"samuraimagic", 1},
    {"sandgrassattack", 0},
    {"sandgrassmagic", 1},
    {"searchattack", 0},
    {"searchmagic", 1},
    {"slimegrowl", 1},
    {"slimemove", 0},
    {"slimesnap", 0},
    {"slimesnap_0", 1},
    {"slimewet", 0},
    {"snakeattack", 0},
    {"snakemagic", 1},
    {"statueopen", 0},
    {"statueopen_0", 1},
    {"steam1", 0},
    {"steam2", 1},
    {"swishjump", 0},
    {"swordattack", 0},
    {"swordmagic", 1},
    {"swordmove", 0},
    {"tamerattack", 0},
    {"tamermagic", 1},
    {"tankattack", 0},
    {"tankmagic", 1},
    {"tongue01", 0},
    {"tongue02", 1},
    {"toon2", 1},
    {"trinitycry", 1},
    {"trinityroll", 0},
    {"twinsattack", 0},
    {"twinsmagic", 1},
    {"water01", 0},
    {"water02", 1},
    {"witch01", 0},
    {"witch02", 1},
    {"witchattack", 0},
    {"witchmagic", 1},
    {"wizardattack", 0},
    {"wizardmagic", 1},
    {"wood01", 0},
    {"wood02", 1},
    {"wrestlerattack", 0},
    {"wrestlermagic", 1},
};
typedef struct ModelSlot { const char *model, *name; uint8_t slot; } ModelSlot;
static const ModelSlot model_slots[] = {
    {"em064", "slimegrowl", 0}, {"em064", "slimemove", 1}, {"em065", "slimegrowl", 0}, {"em065", "slimemove", 1},
    {"em066", "slimegrowl", 0}, {"em066", "slimemove", 1}, {"em067", "slimegrowl", 0}, {"em067", "slimemove", 1},
    {"em131", "slimegrowl", 0}, {"em131", "slimemove", 1}, {"em13c", "slimegrowl", 0}, {"em13c", "slimemove", 1},
    {"em0c7", "diceattack", 1}, {"em0c8", "diceattack", 1}, {"em0c9", "diceattack", 1}, {"em0ca", "diceattack", 1},
};
static int ieq(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return 0;
    }
    return *a == *b;
}
static int ends_with(const char *s, const char *suffix)
{
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && !strcmp(s + n - m, suffix);
}
int p4_golden_enemy_se_slot(const char *model, const char *cue_name, unsigned cue_order, unsigned cue_count)
{
    if (!cue_name || !*cue_name || !strcmp(cue_name, "dummy")) return -1;
    for (size_t i = 0; model && i < sizeof model_slots / sizeof model_slots[0]; ++i)
        if (ieq(model, model_slots[i].model) && !strcmp(cue_name, model_slots[i].name)) return model_slots[i].slot;
    for (size_t i = 0; i < sizeof name_slots / sizeof name_slots[0]; ++i)
        if (!strcmp(cue_name, name_slots[i].name)) return name_slots[i].slot;
    /* a name no measured bank has (the Golden-only enemies reuse the families' names; the rest follow the words) */
    if (ends_with(cue_name, "attack")) return 0;
    if (ends_with(cue_name, "magic")) return 1;
    size_t n = strlen(cue_name);
    if (n && cue_name[n - 1] == '1') return 0;
    if (n && cue_name[n - 1] == '2') return 1;
    return cue_count > 1 ? (int)(cue_order & 1u) : 0;
}

/* ---- boss cue sheets ------------------------------------------------------------------------------------------------------------------------------------
 * A boss model's PS2 sound is asked for by animation id (4 attack, 5 magic, 0x0b, 0x0c, 0x0d, 0x10, 0x11, ...); Golden's boss cue sheets (em100..em105, em109, em112, em114,
 * em115) name their cues after those ids: two hex digits, an underscore and a variant, a letter ("04_a", "04_b") or two digits ("04_00", "04_01"). Their bank gets one sequence
 * per such cue, in (animation id, variant) order; the model sound request (golden_model_game.c) starts one of the sequences of its animation id. Cues with any other name
 * (stomp, swish, whip, SE_00...) have no animation id and stay unbound. */
int p4_golden_enemy_se_boss_cue(const char *name, unsigned *anim, unsigned *variant)
{
    unsigned a = 0, v = 0;
    if (!name) return 0;
    for (unsigned i = 0; i < 2; ++i) {
        const char c = name[i];
        if (c >= '0' && c <= '9') a = a * 16 + (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') a = a * 16 + (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') a = a * 16 + (unsigned)(c - 'A' + 10);
        else return 0;
    }
    if (name[2] != '_') return 0;
    if (name[3] >= 'a' && name[3] <= 'z' && !name[4]) v = (unsigned)(name[3] - 'a');
    else if (name[3] >= '0' && name[3] <= '9' && name[4] >= '0' && name[4] <= '9' && !name[5]) v = (unsigned)((name[3] - '0') * 10 + (name[4] - '0'));
    else return 0;
    if (anim) *anim = a;
    if (variant) *variant = v;
    return 1;
}
typedef struct BossMap { char model[8]; unsigned count; struct { uint16_t anim; uint8_t first, n; } entry[MAX_SEQ]; } BossMap;
static BossMap boss_maps[16];
static unsigned boss_map_count;
static void boss_map_set(const char *model, const BossMap *map)
{
    unsigned i;
    for (i = 0; i < boss_map_count; ++i) if (ieq(boss_maps[i].model, model)) break;
    if (i == boss_map_count) { if (i == sizeof boss_maps / sizeof boss_maps[0]) return; ++boss_map_count; }
    boss_maps[i] = *map;
    snprintf(boss_maps[i].model, sizeof boss_maps[i].model, "%s", model);
}
unsigned p4_golden_enemy_se_anim_sequences(const char *model, unsigned animation, unsigned *first)
{
    for (unsigned i = 0; model && i < boss_map_count; ++i) {
        if (!ieq(boss_maps[i].model, model)) continue;
        for (unsigned e = 0; e < boss_maps[i].count; ++e)
            if (boss_maps[i].entry[e].anim == animation) { if (first) *first = boss_maps[i].entry[e].first; return boss_maps[i].entry[e].n; }
        return 0;
    }
    return 0;
}

/* ---- SPU ADPCM ---------------------------------------------------------------------------------------------------------------------------------------- */
size_t p4_golden_vag_size(size_t samples) { return ((samples + 27) / 28 + 1) * 16; }
static const int vag_f0[5] = {0, 60, 115, 98, 122}, vag_f1[5] = {0, 0, -52, -55, -60};
size_t p4_golden_vag_encode(const int16_t *pcm, size_t samples, uint8_t *out)
{
    size_t blocks = (samples + 27) / 28, at = 0;
    int h1 = 0, h2 = 0;
    for (size_t b = 0; b < blocks; ++b) {
        int src[28];
        for (unsigned i = 0; i < 28; ++i) src[i] = b * 28 + i < samples ? pcm[b * 28 + i] : 0;
        double best = -1;
        int best_filter = 0, best_shift = 0, best_nibble[28] = {0}, best_h1 = h1, best_h2 = h2;
        for (int filter = 0; filter < 5; ++filter) {
            for (int shift = 0; shift <= 12; ++shift) {
                int s1 = h1, s2 = h2, nib[28];
                double error = 0;
                for (unsigned i = 0; i < 28; ++i) {
                    int predicted = (s1 * vag_f0[filter] + s2 * vag_f1[filter]) / 64;
                    int want = src[i] - predicted;
                    /* a nibble n reconstructs as ((n << 12) >> shift) */
                    int q = (int)((double)want * (double)(1 << shift) / 4096.0 + (want >= 0 ? 0.5 : -0.5));
                    if (q > 7) q = 7;
                    if (q < -8) q = -8;
                    int value = (q * 4096) >> shift;
                    int rec = predicted + value;
                    if (rec > 32767) rec = 32767;
                    if (rec < -32768) rec = -32768;
                    double d = (double)(src[i] - rec);
                    error += d * d;
                    nib[i] = q & 15;
                    s2 = s1; s1 = rec;
                }
                if (best < 0 || error < best) {
                    best = error; best_filter = filter; best_shift = shift;
                    memcpy(best_nibble, nib, sizeof nib); best_h1 = s1; best_h2 = s2;
                }
            }
        }
        out[at] = (uint8_t)(best_shift | best_filter << 4);
        out[at + 1] = b + 1 == blocks ? 1 : 0;
        for (unsigned i = 0; i < 14; ++i) out[at + 2 + i] = (uint8_t)(best_nibble[2 * i] | best_nibble[2 * i + 1] << 4);
        at += 16;
        h1 = best_h1; h2 = best_h2;
    }
    memset(out + at, 0, 16);
    out[at + 1] = 7;   /* the PS2 tools' trailing loop-end block */
    return at + 16;
}

/* ---- the cue graph -------------------------------------------------------------------------------------------------------------------------------------- */
typedef struct Note { uint32_t start_ms; unsigned wave; } Note;   /* wave: index into the bank's decoded wave list */
typedef struct Cue { char name[48]; Note notes[MAX_NOTES]; unsigned count; } Cue;
typedef struct Wave { uint32_t table_row, rate, id; int16_t *pcm; uint32_t frames; } Wave;
typedef struct Build { const P4GoldenAcb *acb; Wave waves[MAX_WAVES]; unsigned wave_count; } Build;

static int number(const P4GoldenUtf *t, uint32_t row, const char *name, uint32_t *out)
{
    uint64_t v;
    if (!t->table || p4_golden_utf_u64(t, row, name, &v) || v > UINT32_MAX) return -1;
    *out = (uint32_t)v;
    return 0;
}
/* a note's reference (type 1 waveform, 2 synth: its first waveform item) -> the table row of the waveform */
static int note_waveform(const P4GoldenAcb *acb, uint32_t type, uint32_t index, uint32_t *row, unsigned depth)
{
    if (depth > 4) return -1;
    if (type == 1) { *row = index; return 0; }
    if (type != 2) return -1;
    uint8_t *data; size_t size;
    if (p4_golden_utf_blob(&acb->tables[P4_ACB_SYNTH], index, "ReferenceItems", &data, &size) || size % 4) return -1;
    for (size_t p = 0; p + 4 <= size; p += 4) {
        uint32_t kind = be16(data + p);
        if (!kind) break;
        return note_waveform(acb, kind, be16(data + p + 2), row, depth + 1);
    }
    return -1;
}
static int wave_slot(Build *b, uint32_t row, unsigned *slot, char *reason, size_t capacity)
{
    for (unsigned i = 0; i < b->wave_count; ++i)
        if (b->waves[i].table_row == row) { *slot = i; return 0; }
    if (b->wave_count == MAX_WAVES) return refuse(reason, capacity, "enemy sound bank: too many waves");
    const P4GoldenUtf *t = &b->acb->tables[P4_ACB_WAVE];
    uint32_t codec, rate, channels, streaming = 0, id;
    if (row >= t->row_count || number(t, row, "EncodeType", &codec) || number(t, row, "SamplingRate", &rate) || number(t, row, "NumChannels", &channels)) return refuse(reason, capacity, "enemy sound bank: bad waveform row");
    number(t, row, "Streaming", &streaming);
    if (codec != 2 || streaming || !rate || !channels || channels > 2) return refuse(reason, capacity, "enemy sound bank: waveform is not a memory HCA");
    if (number(t, row, "MemoryAwbId", &id) && number(t, row, "Id", &id)) return refuse(reason, capacity, "enemy sound bank: waveform has no memory id");
    Wave *w = &b->waves[b->wave_count];
    memset(w, 0, sizeof *w);
    w->table_row = row; w->rate = rate; w->id = id;
    *slot = b->wave_count++;
    return 0;
}
static int cue_events(Build *b, uint32_t track, Cue *cue, char *reason, size_t capacity)
{
    const P4GoldenAcb *acb = b->acb;
    uint32_t event;
    const P4GoldenUtf *events = &acb->tables[P4_ACB_EVENT];
    uint8_t *bytes; size_t size, pos = 0;
    if (number(&acb->tables[P4_ACB_TRACK], track, "EventIndex", &event)) return refuse(reason, capacity, "enemy sound bank: track without an event");
    if (!events->table) events = &acb->tables[P4_ACB_COMMAND];
    if (p4_golden_utf_blob(events, event, "Command", &bytes, &size)) return refuse(reason, capacity, "enemy sound bank: track event program missing");
    uint64_t time = 0;
    while (pos < size) {
        if (size - pos < 3) return refuse(reason, capacity, "enemy sound bank: truncated event program");
        uint16_t code = be16(bytes + pos);
        size_t length = bytes[pos + 2];
        pos += 3;
        if (length > size - pos) return refuse(reason, capacity, "enemy sound bank: truncated event payload");
        if (!code) break;
        if (code == 2001 && length == 4) time += (uint64_t)be16(bytes + pos) << 16 | be16(bytes + pos + 2);
        else if (code == 2000 && length == 4) {
            uint32_t row; unsigned slot;
            if (note_waveform(acb, be16(bytes + pos), be16(bytes + pos + 2), &row, 0)) return refuse(reason, capacity, "enemy sound bank: note reference");
            if (wave_slot(b, row, &slot, reason, capacity)) return -1;
            if (cue->count == MAX_NOTES) return refuse(reason, capacity, "enemy sound bank: too many notes in a cue");
            cue->notes[cue->count].start_ms = time > 60000 ? 60000u : (uint32_t)time;
            cue->notes[cue->count++].wave = slot;
        }
        pos += length;
    }
    return 0;
}
static int decode_wave(Build *b, Wave *w, uint64_t key, char *reason, size_t capacity)
{
    const P4GoldenWave *source = p4_golden_awb_find(&b->acb->memory, w->id);
    P4GoldenHca *decoder = NULL;
    if (!source) return refuse(reason, capacity, "enemy sound bank: the wave is not in the cue sheet's bank");
    P4GoldenHcaInfo info;
    if (p4_golden_hca_info(source->payload.bytes, source->payload.size, &info) || info.rate != w->rate || !info.frames || info.frames > 4u * 1024 * 1024)
        return refuse(reason, capacity, "enemy sound bank: bad HCA wave");
    if (p4_golden_hca_open(&decoder, source->payload.bytes, source->payload.size, key, b->acb->memory.subkey, reason, capacity)) return -1;
    unsigned channels = info.channels;
    int16_t *interleaved = malloc((size_t)info.frames * channels * sizeof *interleaved);
    w->pcm = malloc((size_t)info.frames * sizeof *w->pcm);
    if (!interleaved || !w->pcm) { free(interleaved); p4_golden_hca_close(decoder); return refuse(reason, capacity, "out of memory"); }
    uint32_t done = 0;
    while (done < info.frames) {
        int n = p4_golden_hca_pull(decoder, interleaved + (size_t)done * channels, info.frames - done);
        if (n <= 0) break;
        done += (uint32_t)n;
    }
    p4_golden_hca_close(decoder);
    if (!done) { free(interleaved); return refuse(reason, capacity, "enemy sound bank: the wave did not decode"); }
    for (uint32_t i = 0; i < done; ++i) {
        int sum = 0;
        for (unsigned c = 0; c < channels; ++c) sum += interleaved[(size_t)i * channels + c];
        w->pcm[i] = (int16_t)(sum / (int)channels);
    }
    w->frames = done;
    free(interleaved);
    return 0;
}

/* ---- the bank files ------------------------------------------------------------------------------------------------------------------------------------- */
static void chunk_id(uint8_t *p, const char *type) { memcpy(p, "IECS", 4); p[4] = (uint8_t)type[3]; p[5] = (uint8_t)type[2]; p[6] = (uint8_t)type[1]; p[7] = (uint8_t)type[0]; }
static size_t align(size_t n, size_t a) { return (n + a - 1) / a * a; }
enum { TONE = 50 };
static const uint8_t tone_template[TONE] = {   /* the disc's enemy tone: full volume, centre, flat ADSR; byte 0 = the VAG index */
    0, 0, 0, 0x7f, 0x40, 0, 0, 0, 0, 0x0a, 0xff, 0xff, 1, 3, 0xff, 0x80, 0xcb, 0x5f, 0, 0, 0, 0, 0, 0, 0x64, 0, 0x64, 0, 0x80, 0, 0x80, 0, 0x0a, 0x0a,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x3c, 0x3c, 0, 0, 0xff, 0};
/* one tone per note (tone n plays the VAG of note n) */
static uint8_t *make_hd(unsigned vags, const uint32_t *vag_offset, const uint32_t *vag_rate, unsigned tones, const uint16_t *tone_vag, uint32_t body, size_t *size)
{
    size_t vagi_size = align(0x10 + 12u * vags, 16), vagi_off = 0x50, setb_off = vagi_off + vagi_size;
    size_t setb_size = align(0x1c + 8 + (size_t)TONE * tones, 16), total = setb_off + setb_size;
    uint8_t *out = calloc(1, total);
    if (!out) return NULL;
    memcpy(out, "IECS", 4); memcpy(out + 4, "sreV", 4); wr32(out + 8, 0x10); wr32(out + 12, 0x20000);
    uint8_t *head = out + 0x10;
    chunk_id(head, "Head"); wr32(head + 8, 0x40); wr32(head + 12, (uint32_t)total); wr32(head + 16, body);
    wr32(head + 20, 0xFFFFFFFFu); wr32(head + 24, 0xFFFFFFFFu); wr32(head + 28, 0xFFFFFFFFu);
    wr32(head + 0x20, (uint32_t)vagi_off); wr32(head + 0x24, (uint32_t)setb_off);
    memset(head + 0x28, 0xff, 0x18);
    uint8_t *vagi = out + vagi_off;
    memset(vagi, 0xff, vagi_size);
    chunk_id(vagi, "Vagi"); wr32(vagi + 8, (uint32_t)vagi_size); wr32(vagi + 12, vags - 1);
    for (unsigned i = 0; i < vags; ++i) {
        uint32_t entry = 0x10 + 4u * vags + 8u * i;
        wr32(vagi + 0x10 + 4u * i, entry);
        wr32(vagi + entry, vag_offset[i]); wr16(vagi + entry + 4, vag_rate[i]); vagi[entry + 6] = 0; vagi[entry + 7] = 0xFF;
    }
    uint8_t *setb = out + setb_off;
    chunk_id(setb, "Setb"); wr32(setb + 8, (uint32_t)setb_size); wr32(setb + 12, 0); wr32(setb + 16, 0x14);
    wr32(setb + 0x14, 0); wr32(setb + 0x18, 0x1c);
    uint8_t *set = setb + 0x1c;
    wr32(set, 8); set[4] = TONE; set[5] = 0; set[6] = (uint8_t)(tones - 1); set[7] = 0xff;
    for (unsigned t = 0; t < tones; ++t) {
        uint8_t *tone = set + 8 + (size_t)TONE * t;
        memcpy(tone, tone_template, TONE);
        wr16(tone, tone_vag[t]);
    }
    *size = total;
    return out;
}
/* `n` sequences (n >= 2: slots 0 and 1 are the attack and magic voices of an ordinary enemy): the notes of each, in start order, as note-ons of their tone; a sequence with no notes is
 * empty. tps = 1000 (ticks are ms) */
typedef struct SlotNote { uint32_t start_ms; uint16_t tone; } SlotNote;
static uint8_t *make_sq(const SlotNote notes[][MAX_NOTES], const unsigned *count, unsigned n, size_t *size)
{
    uint8_t events[MAX_SEQ][MAX_NOTES * 8 + 4];
    size_t event_len[MAX_SEQ], seq_at[MAX_SEQ];
    if (n < 2 || n > MAX_SEQ) return NULL;
    for (unsigned s = 0; s < n; ++s) {
        size_t len = 0;
        uint32_t last = 0;
        for (unsigned i = 0; i < count[s]; ++i) {
            uint32_t delta = notes[s][i].start_ms - last;
            last = notes[s][i].start_ms;
            uint8_t v[4]; unsigned vn = 0;
            v[vn++] = delta & 0x7f;
            for (delta >>= 7; delta; delta >>= 7) v[vn++] = (uint8_t)(0x80 | (delta & 0x7f));
            while (vn) events[s][len++] = v[--vn];
            events[s][len++] = 0x90; events[s][len++] = (uint8_t)(notes[s][i].tone >> 8); events[s][len++] = (uint8_t)notes[s][i].tone; events[s][len++] = 0x7f;
        }
        events[s][len++] = 0; events[s][len++] = 0xff;
        event_len[s] = len;
    }
    /* the set: {u32 max index, u32 0x0c, u8 vol, u8 pan, u16 tps, u32 -1, u32 offsets[n]}, then the sequences */
    size_t at = 0x24 + align(0x10 + 4u * n, 4), sesq_size, total;
    for (unsigned s = 0; s < n; ++s) { seq_at[s] = at; at += align(0x10 + event_len[s], 4); }
    sesq_size = align(at, 16); total = 0x30 + sesq_size;
    uint8_t *out = calloc(1, total);
    if (!out) return NULL;
    memcpy(out, "IECS", 4); memcpy(out + 4, "sreV", 4); wr32(out + 8, 0x10); wr32(out + 12, 0x20000);
    uint8_t *sequ = out + 0x10;
    chunk_id(sequ, "Sequ"); wr32(sequ + 8, 0x20); wr32(sequ + 12, (uint32_t)total); wr32(sequ + 16, 0xFFFFFFFFu); wr32(sequ + 20, 0xFFFFFFFFu);
    wr32(sequ + 24, 0x30); wr32(sequ + 28, 0xFFFFFFFFu);
    uint8_t *sesq = out + 0x30;
    chunk_id(sesq, "Sesq"); wr32(sesq + 8, (uint32_t)sesq_size); wr32(sesq + 12, 0); wr32(sesq + 16, 0x10); sesq[20] = 0x7F; sesq[21] = 0x40;
    wr16(sesq + 22, 1000); wr32(sesq + 24, 0xFFFFFFFFu); wr32(sesq + 28, 0xFFFFFFFFu);
    wr32(sesq + 0x20, 0x24);
    uint8_t *set = sesq + 0x24;
    wr32(set, n - 1); wr32(set + 4, 0x0C); set[8] = 0x7F; set[9] = 0x40; wr16(set + 10, 1000); wr32(set + 12, 0xFFFFFFFFu);
    for (unsigned s = 0; s < n; ++s) wr32(set + 0x10 + 4u * s, (uint32_t)seq_at[s]);
    for (unsigned s = 0; s < n; ++s) {
        uint8_t *q = sesq + seq_at[s];
        wr32(q, 0x10); q[4] = 0x7F; q[5] = 0x40; wr16(q + 6, 1000); wr32(q + 8, (uint32_t)event_len[s]); wr32(q + 12, 0);
        memcpy(q + 0x10, events[s], event_len[s]);
    }
    *size = total;
    return out;
}

void p4_golden_enemy_se_free(P4GoldenEnemySeBank *bank)
{
    if (!bank) return;
    free(bank->hd); free(bank->bd); free(bank->sq);
    memset(bank, 0, sizeof *bank);
}

int p4_golden_enemy_se_build(const uint8_t *member, size_t size, const char *model, uint64_t user_key, P4GoldenEnemySeBank *out, char *reason, size_t capacity)
{
    P4GoldenAcb acb;
    Build build;
    Cue cues[MAX_CUES];
    uint8_t *acb_bytes = NULL;
    int result = -1;
    memset(&build, 0, sizeof build);
    if (out) memset(out, 0, sizeof *out);
    if (!out || !member || size < 48) return refuse(reason, capacity, "enemy sound bank: no sound member");
    if (!model || (model[0] != 'e' && model[0] != 'E') || (model[1] != 'm' && model[1] != 'M')) return 1;   /* enemies only: the party's model sounds are another family */
    uint32_t acb_size = (uint32_t)member[36] | (uint32_t)member[37] << 8 | (uint32_t)member[38] << 16 | (uint32_t)member[39] << 24;
    if (acb_size < 16 || acb_size > size - 40) return refuse(reason, capacity, "enemy sound bank: the sound member is not a one-member pack");
    acb_bytes = malloc(acb_size);
    if (!acb_bytes) return refuse(reason, capacity, "out of memory");
    memcpy(acb_bytes, member + 40, acb_size);
    if (p4_golden_acb_open(&acb, acb_bytes, acb_size)) { free(acb_bytes); return refuse(reason, capacity, "enemy sound bank: the cue sheet does not open"); }
    build.acb = &acb;
    const P4GoldenUtf *cue_table = &acb.tables[P4_ACB_CUE];
    unsigned cue_count = 0;
    for (uint32_t row = 0; row < cue_table->row_count && cue_count < MAX_CUES; ++row) {
        uint32_t id, type, index;
        P4GoldenCue named;
        Cue *cue = &cues[cue_count];
        memset(cue, 0, sizeof *cue);
        if (number(cue_table, row, "CueId", &id) || number(cue_table, row, "ReferenceType", &type) || number(cue_table, row, "ReferenceIndex", &index) || p4_golden_acb_cue(&acb, id, &named)) {
            result = refuse(reason, capacity, "enemy sound bank: cue row"); goto done;
        }
        snprintf(cue->name, sizeof cue->name, "%s", named.name ? named.name : "");
        if (type == 3) {
            uint8_t *tracks; size_t tracks_size;
            if (p4_golden_utf_blob(&acb.tables[P4_ACB_SEQUENCE], index, "TrackIndex", &tracks, &tracks_size) || tracks_size % 2) { result = refuse(reason, capacity, "enemy sound bank: cue sequence"); goto done; }
            for (size_t t = 0; t < tracks_size / 2; ++t) if (cue_events(&build, be16(tracks + 2 * t), cue, reason, capacity)) goto done;
        } else {
            uint32_t row_wave; unsigned slot;
            if (note_waveform(&acb, type, index, &row_wave, 0) || wave_slot(&build, row_wave, &slot, reason, capacity)) { result = reason && *reason ? -1 : refuse(reason, capacity, "enemy sound bank: cue reference"); goto done; }
            cue->notes[0].start_ms = 0; cue->notes[0].wave = slot; cue->count = 1;
        }
        ++cue_count;
    }
    /* bind the cues to the sequences. An ordinary enemy has two slots (a slot takes its first cue; a cue without notes or a slot stays unbound). A boss sheet (cues named after the
     * PS2 animation ids) gets one sequence per cue, in (animation id, variant) order, and the model sound request picks among the sequences of an animation id. */
    const Cue *seq_cue[MAX_SEQ];
    unsigned seq_count = 2, boss_cues = 0;
    BossMap boss;
    memset(seq_cue, 0, sizeof seq_cue);
    memset(&boss, 0, sizeof boss);
    for (unsigned c = 0; c < cue_count; ++c) if (cues[c].count && p4_golden_enemy_se_boss_cue(cues[c].name, NULL, NULL)) ++boss_cues;
    if (boss_cues) {
        unsigned order[MAX_CUES], n = 0, anim_of[MAX_CUES], variant_of[MAX_CUES];
        for (unsigned c = 0; c < cue_count; ++c)
            if (cues[c].count && p4_golden_enemy_se_boss_cue(cues[c].name, &anim_of[c], &variant_of[c])) order[n++] = c;
        for (unsigned i = 1; i < n; ++i)   /* (animation id, variant) order */
            for (unsigned j = i; j > 0; --j) {
                const unsigned x = order[j - 1], y = order[j];
                if (anim_of[x] < anim_of[y] || (anim_of[x] == anim_of[y] && variant_of[x] <= variant_of[y])) break;
                order[j - 1] = y; order[j] = x;
            }
        seq_count = n < 2 ? 2 : n;
        for (unsigned i = 0; i < n; ++i) {
            const unsigned c = order[i];
            seq_cue[i] = &cues[c];
            if (!boss.count || boss.entry[boss.count - 1].anim != anim_of[c]) { boss.entry[boss.count].anim = (uint16_t)anim_of[c]; boss.entry[boss.count].first = (uint8_t)i; boss.entry[boss.count++].n = 0; }
            ++boss.entry[boss.count - 1].n;
        }
    } else {
        for (unsigned c = 0; c < cue_count; ++c) {
            if (!cues[c].count) continue;
            int slot = p4_golden_enemy_se_slot(model, cues[c].name, c, cue_count);
            if (slot < 0 || slot > 1 || seq_cue[slot]) continue;
            seq_cue[slot] = &cues[c];
        }
    }
    unsigned bound = 0;
    for (unsigned s = 0; s < seq_count; ++s) bound += seq_cue[s] != NULL;
    if (!bound) { result = 1; goto done; }
    /* only the waves a bound cue plays are decoded and stored; one tone per note */
    unsigned used_wave[MAX_WAVES], used_count = 0, wave_used_index[MAX_WAVES];
    for (unsigned i = 0; i < MAX_WAVES; ++i) wave_used_index[i] = MAX_WAVES;
    SlotNote notes[MAX_SEQ][MAX_NOTES];
    unsigned note_count[MAX_SEQ], tone_count = 0;
    uint16_t tone_vag[MAX_TONES];
    memset(note_count, 0, sizeof note_count);
    for (unsigned s = 0; s < seq_count; ++s) {
        const Cue *cue = seq_cue[s];
        for (unsigned i = 0; cue && i < cue->count; ++i) {
            unsigned w = cue->notes[i].wave;
            if (tone_count == MAX_TONES) { result = refuse(reason, capacity, "enemy sound bank: too many notes in a bank"); goto done; }
            if (wave_used_index[w] == MAX_WAVES) { wave_used_index[w] = used_count; used_wave[used_count++] = w; }
            SlotNote *n = &notes[s][note_count[s]++];
            n->start_ms = cue->notes[i].start_ms; n->tone = (uint16_t)tone_count;
            tone_vag[tone_count++] = (uint16_t)wave_used_index[w];
        }
        /* start order (insertion sort: stable for notes at the same time) */
        for (unsigned i = 1; i < note_count[s]; ++i)
            for (unsigned j = i; j > 0 && notes[s][j - 1].start_ms > notes[s][j].start_ms; --j) { SlotNote t = notes[s][j]; notes[s][j] = notes[s][j - 1]; notes[s][j - 1] = t; }
    }
    uint32_t vag_offset[MAX_WAVES], vag_rate[MAX_WAVES];
    size_t body = 0;
    for (unsigned u = 0; u < used_count; ++u) {
        Wave *w = &build.waves[used_wave[u]];
        if (decode_wave(&build, w, user_key, reason, capacity)) goto done;
        vag_offset[u] = (uint32_t)body; vag_rate[u] = w->rate;
        body += p4_golden_vag_size(w->frames);
    }
    out->bd = calloc(1, body);
    if (!out->bd) { result = refuse(reason, capacity, "out of memory"); goto done; }
    for (unsigned u = 0; u < used_count; ++u) {
        Wave *w = &build.waves[used_wave[u]];
        p4_golden_vag_encode(w->pcm, w->frames, out->bd + vag_offset[u]);
    }
    out->bd_size = body;
    out->hd = make_hd(used_count, vag_offset, vag_rate, tone_count, tone_vag, (uint32_t)body, &out->hd_size);
    out->sq = make_sq((const SlotNote (*)[MAX_NOTES])notes, note_count, seq_count, &out->sq_size);
    if (!out->hd || !out->sq) { result = refuse(reason, capacity, "out of memory"); goto done; }
    out->cues_bound = bound;
    if (boss_cues) boss_map_set(model, &boss);
    result = 0;
done:
    for (unsigned i = 0; i < MAX_WAVES; ++i) free(build.waves[i].pcm);
    p4_golden_acb_close(&acb);
    free(acb_bytes);
    if (result) p4_golden_enemy_se_free(out);
    return result;
}

int p4_golden_enemy_se_pac(const uint8_t *member, size_t size, const char *model, uint8_t **hd, size_t *hd_size, uint8_t **bd, size_t *bd_size, uint8_t **sq, size_t *sq_size, char *reason, size_t capacity)
{
    P4GoldenEnemySeBank bank;
    uint64_t key = 0;
    if (p4cfg_hca_key(&key) < 0) key = 0;
    int result = p4_golden_enemy_se_build(member, size, model, key, &bank, reason, capacity);
    *(volatile uint64_t *)&key = 0;
    if (result) return result;
    *hd = bank.hd; *hd_size = bank.hd_size; *bd = bank.bd; *bd_size = bank.bd_size; *sq = bank.sq; *sq_size = bank.sq_size;
    return 0;
}
