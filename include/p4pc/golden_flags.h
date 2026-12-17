/* Golden mode's flag bank and script-value table beyond the PS2 arrays.
 *
 * The PS2 engine keeps 0x1600 persistent flags (176 words at 0x79B1CC) and 0x80 script values (0x79B48C; BF commands 10/11/12 and 33/34 reach them through datGetFlag / datSetFlag
 * and datGetScriptValue / datSetScriptValue). The original Golden executable's own accessors (BF handlers at 0x797C10.. / 0x7980D0..) index a bank of 0x1A00 flags (832 bytes) and a table of
 * 0x100 values (1,024 bytes): its play-data initialiser (0x72B6C0, see docs/golden_mode/specs/re/bf-field-golden-only-commands-table.md section 3) stores both pointers and both counts (DAT_04E1CE40 / 44 = 0x1A00 at play-data +0x11AC, DAT_04E1CE4C / 48 = 0x100 dwords at +0x14EC). The 1,235 Golden BF scripts
 * stay inside that: the highest flag id any of them names is 6562 (field/pack/fd006_001.arc, f006.bf NPC_KASHIWAGI) and the highest value index is 255 (field/script/costume.bf COStalk_KUMA).
 * The retail accessors only call kAssertFail (an empty function in retail), so a larger id wrote past the array: flag n >= 0x1600 landed in script-value word (n >> 5) - 176 (flag 5696 is
 * script value 2, bit 0), and a value index >= 0x80 landed in the state that follows the table (0x79B68C.., the money, party and quest blocks of the save image).
 *
 * In Golden mode the ids and indices inside the retail range keep using the retail arrays (so the inlined readers, the save image and everything else that walks those arrays are
 * untouched), the rest live in an extension owned by this module, saved in the Golden save image as its own tagged section. PS2 mode never calls any of this. */
#ifndef P4PC_GOLDEN_FLAGS_H
#define P4PC_GOLDEN_FLAGS_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    P4_FLAGS_RETAIL = 0x1600,      /* flag ids in the retail array */
    P4_FLAGS_GOLDEN = 0x1A00,      /* flag ids Golden's bank holds (ids >= this are diagnosed and ignored) */
    P4_VALUES_RETAIL = 0x80,       /* script values in the retail table */
    P4_VALUES_GOLDEN = 0x100,      /* script values Golden's table holds */
    P4_FLAGS_EXT_WORDS = (P4_FLAGS_GOLDEN - P4_FLAGS_RETAIL) / 32,
    P4_VALUES_EXT_WORDS = P4_VALUES_GOLDEN - P4_VALUES_RETAIL,
    P4_FLAGS_SAVE_TAG = 0x2100,    /* the extension's section tag in the save image (0x2000 is the checksum, -1 the terminator; retail restore code ignores unknown tags) */
    P4_FLAGS_SAVE_MAGIC = 0x31584647u,   /* "GFX1": version 1 of the section */
    P4_FLAGS_SAVE_HEADER = 12,     /* magic, flag words, value words */
    P4_FLAGS_SAVE_BYTES = P4_FLAGS_SAVE_HEADER + 4 * (P4_FLAGS_EXT_WORDS + P4_VALUES_EXT_WORDS)
};

/* 1 in Golden mode, 0 otherwise (the overrides of the retail accessors take their retail body when this is 0). */
int p4_golden_flags_active(void);

/* Flag bank: `retail` is the retail array (176 words). Returns 0 / 1. An id outside 0..0x19FF is diagnosed once, reads 0 and writes nothing. */
uint32_t p4_golden_flag_get(const uint32_t *retail, int32_t id);
void p4_golden_flag_set(uint32_t *retail, int32_t id, int enabled);
/* Script values: `retail` is the retail table (0x80 words). An index outside 0..0xFF is diagnosed once, reads 0 and writes nothing. */
uint32_t p4_golden_value_get(const uint32_t *retail, int32_t index);
void p4_golden_value_set(uint32_t *retail, int32_t index, uint32_t value);

/* The extension is part of the play data: cleared with it (new game, load) and written/read by the save image. The retail clear functions clear the flag words and the value words
 * separately, so the extension has the same two clears; `clear_extension` does both (the save restore). */
void p4_golden_flags_clear_flag_extension(void);
void p4_golden_flags_clear_value_extension(void);
void p4_golden_flags_clear_extension(void);
/* Writes the section payload (P4_FLAGS_SAVE_BYTES bytes) at `payload`; returns the byte count. */
size_t p4_golden_flags_save_payload(uint8_t *payload);
/* Section restore: a payload of the current layout is taken as it is; an older/smaller one fills the prefix it has (the rest stays zero); an unknown magic or a malformed length is ignored
 * (the extension stays as the caller cleared it). Returns 1 when the payload was taken. */
int p4_golden_flags_restore_payload(const uint8_t *payload, uint32_t length);

#ifdef __cplusplus
}
#endif
#endif
