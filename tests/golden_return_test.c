/* Golden's dungeon return handshake (src/platform/golden/golden_return.c): the flags the item and skill steps raise around the camp trigger,
 * the refund while the floor forbids the escape, the Sacred Branch override, its clearing when the field is left, and the extra boundary step.
 * Guest accessors are stubbed over plain arrays; the P4G.exe addresses are in docs/golden_mode/specs/re/dungeon-return-golden-vs-ps2.md. */
#include "p4pc/game_mode.h"
#include "p4pc/golden_return.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static P4GameMode mode = P4_GAME_MODE_GOLDEN;
P4GameMode p4_game_mode(void) { return mode; }
static uint32_t flag_bits[0x1600 / 32];
static int32_t counts[2560];
static unsigned sounds;
static int32_t unit_hp = 50, unit_sp = 20;
uint32_t datGetFlag(int32_t id) { assert(id >= 0 && id < 0x1600); return (flag_bits[id / 32] >> (id % 32)) & 1u; }
void datSetFlag(int32_t id, int32_t on)
{
    assert(id >= 0 && id < 0x1600);
    if (on) flag_bits[id / 32] |= 1u << (id % 32); else flag_bits[id / 32] &= ~(1u << (id % 32));
}
int32_t datItemCount(int16_t id) { assert(id >= 0 && id < 2560); return counts[id]; }
void datItemSetCount(int16_t id, int32_t n) { assert(id >= 0 && id < 2560 && n >= 0 && n <= 99); counts[id] = n; }
uint32_t datCalcGetHpById(int16_t unit) { assert(unit == 3); return (uint32_t)unit_hp; }
uint32_t datCalcGetSpById(int16_t unit) { assert(unit == 3); return (uint32_t)unit_sp; }
void datSetUnitHp(int16_t unit, int16_t hp) { assert(unit == 3); unit_hp = hp; }
void datSetUnitSp(int16_t unit, int16_t sp) { assert(unit == 3); unit_sp = sp; }
void sdkSndStartStream(int32_t a, int32_t b, int32_t c, int32_t d) { assert(a == 1 && b == 3 && c == 2 && d == 22); ++sounds; }
int main(void)
{
    counts[0x316] = 2;
    p4_golden_item_native_return_commit(0x316);                 /* Goho-M, the floor allows the escape: the request only */
    assert(datGetFlag(5121) && !datGetFlag(3165) && counts[0x316] == 2 && !sounds);
    datSetFlag(5121, 0); datSetFlag(3164, 1);
    p4_golden_item_native_return_commit(0x316);                 /* a floor that forbids it: the item comes back, the request is still raised */
    assert(datGetFlag(5121) && counts[0x316] == 3 && sounds == 1);
    datSetFlag(5121, 0);
    p4_golden_item_native_return_commit(0x375);                 /* the Sacred Branch forces the escape and is not refunded */
    assert(datGetFlag(5121) && datGetFlag(3165) && counts[0x375] == 0 && sounds == 1);
    p4_golden_return_field_left();                              /* the field root task's destruction clears the override only */
    assert(!datGetFlag(3165) && datGetFlag(3164) && datGetFlag(5121));
    datSetFlag(5121, 0);
    p4_golden_skill_native_return_commit(3, 12, 5);             /* a Persona's Traesto on a forbidding floor: HP and SP come back */
    assert(datGetFlag(5121) && unit_hp == 62 && unit_sp == 25 && sounds == 2);
    datSetFlag(5121, 0); datSetFlag(3164, 0);
    p4_golden_skill_native_return_commit(3, 12, 5);             /* an allowing floor: the request only */
    assert(datGetFlag(5121) && unit_hp == 62 && unit_sp == 25 && sounds == 2);
    assert(p4_golden_step_is_return_boundary(0xA0) && !p4_golden_step_is_return_boundary(0x8C) && !p4_golden_step_is_return_boundary(6));
    mode = P4_GAME_MODE_PS2;
    assert(!p4_golden_step_is_return_boundary(0xA0));
    puts("golden_return: ok");
    return 0;
}
