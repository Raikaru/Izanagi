#!/usr/bin/env python3
"""Reference for docs/golden_mode/specs/re/first-bosses-golden-vs-ps2.md: the first two boss fights of the story (encounter 512 = Shadow Yosuke = BTL_BOSS_200, encounter 513 = Shadow Chie),
read from the battle tables of both games, the AI program of Shadow Yosuke run on a small model of the AI interpreter, the party-by-date rule, and the shapes of the PS2 sprite packs the
stage-A stand-ins have to match.

Pure functions over bytes.  No game data in this file.

Layouts used (docs/golden_mode/specs/battle_tables.md, src/platform/mods/game_data_edit.c for the enemy row offsets):
  packed-bank TBL: repeated (u32 length, payload, zero padding to 16);
  UNIT.TBL block 0 enemy rows of 60 bytes: +3 level, +4 u16 HP, +6 u16 SP, +8..+12 St Ma En Ag Lu, +0xE eight u16 skills, +0x1E u16 exp, +0x20 u16 yen; block 1 enemy affinity rows of 16 x u16;
  MSG.TBL block 1 skill names (PS2 19 bytes, Golden 23), block 2 enemy names (21 bytes);
  AICALC.TBL block 8 enemy AI rows of 164 bytes: byte 0 = 1 when the enemy has a program, u16 at +2 = the procedure index in block 10 (the enemy AI programs, a BF script);
  ENCOUNT.TBL block 0 formations of 24 bytes (five u16 enemy ids at +8)."""
import struct

ELEMENTS = ('physical', 'fire', 'ice', 'electric', 'wind', 'almighty', 'light', 'dark',
            'confusion', 'poison', 'fear', 'rage', 'dizzy', 'exhaustion', 'enervation', 'silence')
ENEMY_ROW = 60
AFFINITY_ROW = 32
AI_ROW = 164
NAME_WIDTH = 21


def bank_blocks(data):
    """The blocks of a packed-bank TBL (u32 length, payload, zero padding so the next block starts on a 16-byte boundary)."""
    out, o = [], 0
    while o + 4 <= len(data):
        n = struct.unpack_from('<I', data, o)[0]
        if n == 0 and o + 16 >= len(data):
            break
        if o + 4 + n > len(data):
            raise ValueError('block exceeds the file')
        out.append(data[o + 4:o + 4 + n])
        o = (o + 4 + n + 15) & ~15
    return out


def cstr(b):
    return b.split(bytes((0,)))[0].decode('latin1')


def affinity_kind(column, packed):
    """The affinity of one element column (mirror of p4_data_affinity_kind, src/platform/mods/game_data.c): flags in the high byte (1 null, 2 repel, 4 drain, 8 weak, 0x10 resist)."""
    flags = packed >> 8
    if column >= 8:
        rate = (packed & 0xFF) * 5
        if (flags & 0x21) or not rate:
            return 'null'
        return 'weak' if rate > 100 else 'resist' if rate < 100 else 'normal'
    if flags & 1:
        return 'null'
    if flags & 2:
        return 'repel'
    if flags & 4:
        return 'drain'
    if flags & 8:
        return 'weak'
    if flags & 0x10:
        return 'resist'
    return 'normal'


def affinities(words):
    """{element: kind} for the 16 columns; 'normal' columns are listed too."""
    return {ELEMENTS[c]: affinity_kind(c, words[c]) for c in range(16)}


def enemy(unit, msg, aicalc, i, name_width=NAME_WIDTH, skill_width=19):
    """One enemy of both tables as a dict: unit = bank_blocks(UNIT.TBL), msg = bank_blocks(MSG.TBL), aicalc = bank_blocks(AICALC.TBL)."""
    m = unit[0][i * ENEMY_ROW:(i + 1) * ENEMY_ROW]
    a = struct.unpack_from('<16H', unit[1], i * AFFINITY_ROW)
    row = aicalc[8][i * AI_ROW:(i + 1) * AI_ROW]
    skills = [s for s in struct.unpack_from('<8H', m, 0x0E) if s]
    return {
        'id': i,
        'name': cstr(msg[2][i * name_width:(i + 1) * name_width]),
        'flags0': m[0], 'level': m[3],
        'hp': struct.unpack_from('<H', m, 4)[0], 'sp': struct.unpack_from('<H', m, 6)[0],
        'stats': list(m[8:13]),
        'skills': skills, 'skill_names': [cstr(msg[1][s * skill_width:(s + 1) * skill_width]) for s in skills],
        'exp': struct.unpack_from('<H', m, 0x1E)[0], 'yen': struct.unpack_from('<H', m, 0x20)[0],
        'affinity_words': list(a), 'affinity': {k: v for k, v in affinities(a).items() if v != 'normal'},
        'ai_program': struct.unpack_from('<H', row, 2)[0] if row[0] == 1 else None,
        'row': m.hex(),
    }


def formation(enc0, i):
    r = enc0[i * 24:(i + 1) * 24]
    return {'id': i, 'head': r[:8].hex(), 'enemies': [e for e in struct.unpack_from('<5H', r, 8) if e], 'tail': r[18:].hex()}


def skill_row_ps2_shape(table1, i, golden):
    """The 40-byte PS2 shape of active skill i: PS2 rows as they are, Golden's 44-byte row projected (byte 0, bytes 4..6, bytes 8..43; battle_tables.md)."""
    if not golden:
        return table1[i * 40:(i + 1) * 40]
    r = table1[i * 44:(i + 1) * 44]
    return r[0:1] + r[4:7] + r[8:44]


def skill_fields(r, element):
    """The fields of a PS2-shaped skill row that decide a fight (offsets as the PS2 row: cost +4, target +8, side +9, hit +0xE, hits +0xF/+0x10, effect +0x11, power +0x12, ailment +0x18/+0x19, buff +0x20)."""
    return {
        'element': ELEMENTS[element] if element < len(ELEMENTS) else {16: 'heal', 17: 'support', 18: 'special'}.get(element, element),
        'power_class': r[2], 'cost': struct.unpack_from('<H', r, 4)[0], 'cost_is_hp_percent': struct.unpack_from('<H', r, 6)[0],
        'target': ('single', 'group', 'all')[r[8]] if r[8] < 3 else r[8], 'side': r[9],
        'hit': r[0x0E], 'hits': [r[0x0F], r[0x10]], 'effect_kind': r[0x11], 'power': struct.unpack_from('<H', r, 0x12)[0],
        'ailment_mode': r[0x18], 'ailment_chance': r[0x19], 'buff_bits': struct.unpack_from('<H', r, 0x20)[0],
    }


# ---- BF scripts (docs/golden_mode/specs/re/bf-proc-index-golden-vs-ps2.md) -------------------------------------------------

SECTION_PROCS, SECTION_LABELS, SECTION_CODE = 0, 1, 2
OP = {'PUSHI': 0, 'PUSHF': 1, 'PUSHREG': 4, 'PROC': 7, 'COMM': 8, 'END': 9, 'GOTO': 13, 'ADD': 14, 'SUB': 15, 'OR': 20, 'AND': 21, 'EQ': 22, 'NEQ': 23, 'S': 24, 'L': 25,
      'SE': 26, 'LE': 27, 'NOT': 19, 'IF': 28, 'PUSHIS': 29, 'PUSHLIX': 30, 'POPLIX': 32}


def _sections(data):
    if len(data) < 112 or data[8:12] != b'FLW0':
        raise ValueError('not a BF script')
    return {k: (w, n, o) for k, w, n, o in (struct.unpack_from('<4I', data, 32 + 16 * i) for i in range(5))}


def procs(data):
    w, n, o = _sections(data)[SECTION_PROCS]
    return [(data[o + k * w:o + k * w + 24].split(bytes((0,)))[0].decode('latin1'), struct.unpack_from('<I', data, o + k * w + 24)[0]) for k in range(n)]


def labels(data):
    w, n, o = _sections(data).get(SECTION_LABELS, (0, 0, 0))
    return [(data[o + k * w:o + k * w + 24].split(bytes((0,)))[0].decode('latin1'), struct.unpack_from('<I', data, o + k * w + 24)[0]) for k in range(n)]


def code(data):
    """[(word pc, op, operand)]; PUSHI / PUSHF take two words and carry the value."""
    w, n, o = _sections(data)[SECTION_CODE]
    p, out = 0, []
    while p < n:
        op, arg = struct.unpack_from('<Hh', data, o + 4 * p)
        if op in (0, 1):
            out.append((p, op, struct.unpack_from('<i' if op == 0 else '<f', data, o + 4 * p + 4)[0]))
            p += 2
        else:
            out.append((p, op, arg))
            p += 1
    return out


def comm_calls(data, ids):
    """[(pc, command, [the operands pushed just before it, oldest first])] for the commands in `ids`: the run of PUSHIS / PUSHI words directly in front of the command (any other word ends the run)."""
    c = code(data)
    res = []
    for i, (p, op, a) in enumerate(c):
        if op == 8 and (a & 0xFFFF) in ids:
            j = i
            while j > 0 and c[j - 1][1] in (0, 29):
                j -= 1
            res.append((p, a & 0xFFFF, [x[2] for x in c[j:i]]))
    return res


def party_in_by_date(field_bf):
    """The procedure `into_tv_world` of field.bf: [(character id, (month1, day1, month2, day2))].  It runs DATE_IN_RANGE (command 64, four operands pushed in the order
    month2, day2, day1, month1 so that scrGetParamInt(0) = the LAST pushed = month1) in front of every PARTY_IN (56)."""
    table = procs(field_bf)
    names = [n for n, _ in table]
    if 'into_tv_world' not in names:
        raise ValueError('no into_tv_world')
    start = dict(table)['into_tv_world']
    later = sorted(pc for _, pc in table if pc > start)
    end = later[0] if later else 1 << 30
    out, last = [], None
    c = code(field_bf)
    for i, (p, op, a) in enumerate(c):
        if p < start or p >= end:
            continue
        if op == 8 and (a & 0xFFFF) == 64:
            vals = [x[2] for x in c[max(0, i - 4):i] if x[1] in (0, 29)]
            if len(vals) == 4:
                last = (vals[3], vals[2], vals[1], vals[0])      # param0 = the last pushed
        elif op == 8 and (a & 0xFFFF) == 56:
            who = [x[2] for x in c[max(0, i - 2):i] if x[1] in (0, 29)][-1]
            out.append((who, last))
    return out


# ---- the AI model for enemyAI_d_yousuke -----------------------------------------------------------------------------------

ARITY = {10: 1, 11: 1, 12: 1, 8192: 1, 8236: 0, 8243: 0, 8253: 0, 8254: 1, 8256: 0, 8263: 0, 8350: 2, 8365: 1, 8366: 2, 8396: 1, 8408: 2, 8469: 0}


def run_ai(data, proc, env, limit=5000):
    """One call of an enemy AI procedure on a model of the interpreter: `env` = {bits, glob, more, buff, hp, yu_hp, down} (hp / yu_hp are percents; `down` = the enemy is knocked down).
    Returns (action, target, unknown commands).  The operand order is the interpreter's: scrGetParamInt(0) is the LAST value pushed.
    Commands: 10/11/12 BIT_CHK/ON/OFF, 8192 AI_CHK_MYHP(percent): HP*100 <= maxHP*percent, 8350 AI_FUNCTION_009E(percent, unit): that opposite-side unit's HP% test, 8263 AI_CHK_MORE:
    the actor is on an extra (One More) turn, 8396 AI_CHK_MYHOJO(mask): mask 1024 = charged, 8408 AI_FUNCTION_00D8(unit, side): the unit is knocked down, 8365/8366 AI_GET_/SET_GLOBAL,
    8254 AI_ACT_SKILL, 8253 AI_ACT_ATTACK, 8256 AI_ACT_DEFENSE, 8236 AI_TAR_RND, 8243 AI_TAR_MINE, 8469 AI_ACT_MSGYOSUKE."""
    start = dict(procs(data))[proc]
    lab = labels(data)
    w, count, off = _sections(data)[SECTION_CODE]
    st, loc, ret, act, tar, unknown = [], {}, 0, None, None, []
    p = start
    for _ in range(limit):
        op, arg = struct.unpack_from('<Hh', data, off + 4 * p)
        size = 1
        if op in (0, 1):
            size = 2
            arg = struct.unpack_from('<i' if op == 0 else '<f', data, off + 4 * p + 4)[0]
            st.append(arg)
        elif op == 29:
            st.append(arg)
        elif op == 4:
            st.append(ret)
        elif op == 7:
            pass
        elif op in (14, 15, 20, 21, 22, 23, 24, 25, 26, 27):
            b, a = st.pop(), st.pop()
            st.append({14: a + b, 15: a - b, 20: int(bool(a) or bool(b)), 21: int(bool(a) and bool(b)), 22: int(a == b), 23: int(a != b),
                       24: int(a < b), 25: int(a > b), 26: int(a <= b), 27: int(a >= b)}[op])
        elif op == 19:
            st.append(int(not st.pop()))
        elif op == 32:
            loc[arg] = st.pop()
        elif op == 30:
            st.append(loc.get(arg, 0))
        elif op == 28:
            if not st.pop():
                p = lab[arg][1]
                continue
        elif op == 13:
            p = lab[arg][1]
            continue
        elif op == 9:
            return act, tar, unknown
        elif op == 8:
            cid = arg & 0xFFFF
            args = [st.pop() for _ in range(ARITY.get(cid, 0))]      # args[0] = param 0 = the last pushed
            if cid == 10:
                ret = int(env['bits'].get(args[0], 0))
            elif cid == 11:
                env['bits'][args[0]] = 1
            elif cid == 12:
                env['bits'][args[0]] = 0
            elif cid == 8263:
                ret = int(env['more'])
            elif cid == 8396:
                ret = int(bool(env['buff']))
            elif cid == 8192:
                ret = int(env['hp'] <= args[0])
            elif cid == 8350:
                ret = int(env['yu_hp'] <= args[1])
            elif cid == 8408:
                ret = int(env['down'])
            elif cid == 8365:
                ret = env['glob'].get(args[0], 0)
            elif cid == 8366:
                env['glob'][args[0]] = args[1]
            elif cid == 8254:
                act = ('skill', args[0])
            elif cid == 8253:
                act = ('attack',)
            elif cid == 8256:
                act = ('guard',)
            elif cid == 8236:
                tar = 'random'
            elif cid == 8243:
                tar = 'self'
            elif cid == 8469:
                act = ('message',)
            else:
                unknown.append(cid)
        else:
            unknown.append(('op', op))
        p += size
    raise ValueError('the procedure does not end')


def rotation(data, proc, turns, policy):
    """The actions of `turns` consecutive calls; policy(turn, env) sets the situation before each call.  A charge (skill 227) sets the charged flag, the next attack clears it."""
    env = {'bits': {}, 'glob': {}, 'more': 0, 'buff': 0, 'hp': 100, 'yu_hp': 100, 'down': 0}
    seq = []
    for t in range(turns):
        policy(t, env)
        a, _tar, unknown = run_ai(data, proc, env)
        seq.append(a)
        if a == ('skill', 227):
            env['buff'] = 1
        elif a == ('attack',) and env['buff']:
            env['buff'] = 0
    return seq


# ---- PS2 archives and sprite packs ------------------------------------------------------------------------------------------

def kind1_members(data):
    """The PS2 kind-1 archive: entries of a 0x100-byte header (0xFC name, u32 size) and the payload padded to 0x40 (the reader of golden_pac_kind1.py)."""
    out, o = [], 0
    while o + 0x100 <= len(data):
        name = data[o:o + 0xFC].split(bytes((0,)))[0]
        if not name:
            break
        size = struct.unpack_from('<I', data, o + 0xFC)[0]
        out.append((name.decode('latin1'), data[o + 0x100:o + 0x100 + size]))
        o += 0x100 + ((size + 0x3F) & ~0x3F)
    return out


def spr_shape(data):
    """(texture count, sprite count, [(width, height, format)]) of an SPR0 (header: counts u16 at 0x14 / 0x16, the texture and sprite tables at 0x18 / 0x1C, entries (u32, u32 offset); TMX0
    width / height / format u16 at +0x12 / +0x14 / +0x16), or None."""
    if len(data) < 0x20 or data[8:12] != b'SPR0':
        return None
    tex, spr = struct.unpack_from('<HH', data, 0x14)
    table = struct.unpack_from('<I', data, 0x18)[0]
    dims = []
    for i in range(tex):
        at = struct.unpack_from('<I', data, table + 8 * i + 4)[0]
        dims.append(struct.unpack_from('<HHH', data, at + 0x12))
    return tex, spr, dims
