#!/usr/bin/env python3
"""docs/golden_mode/specs/re/first-bosses-golden-vs-ps2.md and golden-first-bosses-map.json: Shadow Yosuke (encounter 512 = BTL_BOSS_200), Shadow Chie (513), the party by date, the castle hubs and the PS2 sprite shells.

Always: the readers on synthetic bytes, the AI model on a synthetic program, the committed map and the document.
With owner data named in the environment:
  P4PC_PS2_BTL_DIR     a directory holding BATTLE/{UNIT,MSG,AICALC,ENCOUNT,SKILL}.TBL, BATTLE/BOSS/E200.BIN, BATTLE/RESULT/*.BIN extracted from the BTL volume
  P4PC_PS2_FIELD_DIR   a directory holding FIELD/SCRIPT/FIELD.BF, FIELD/TABLE/DUNGEON.BIN, SCHEDULER/SCHEDULER_04.BF, FONT/JYOU_01.SPR, MEMCARD/SAVE_LOAD.SPR extracted from the main volume
  P4PC_PS2_ELF         the retail executable: Yu's HP / SP level table
  P4PC_GOLDEN_DIR      the Steam install: Golden's tables, the AI program run on the model, the boss and scheduler scripts, the level table of P4G.exe"""
import hashlib
import json
import os
from pathlib import Path
import struct
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(ROOT / 'tools' / 'golden_mode'))
import golden_bf_proc_index as P  # noqa: E402
import golden_first_bosses as F  # noqa: E402

RE_DIR = ROOT / 'docs' / 'golden_mode' / 'specs' / 're'
MAP = RE_DIR / 'golden-first-bosses-map.json'
DOC = RE_DIR / 'first-bosses-golden-vs-ps2.md'
STEAM = Path(os.environ.get('P4PC_GOLDEN_DIR', 'C:/Program Files (x86)/Steam/steamapps/common/Persona 4 Golden'))
BTL = os.environ.get('P4PC_PS2_BTL_DIR')
FLD = os.environ.get('P4PC_PS2_FIELD_DIR')
ELF = os.environ.get('P4PC_PS2_ELF')


def bank(*blocks):
    out = b''
    for b in blocks:
        out += struct.pack('<I', len(b)) + b
        out += bytes((-len(out)) % 16)
    return out


def program(procs, words, labels=()):
    """A synthetic BF: procs = [(name, pc)], words = [(op, operand)] (PUSHI / PUSHF carry a value in a second word), labels = [(name, pc)]."""
    data = bytearray(P.build_bf([n for n, _ in procs], code_words=sum(2 if op in (0, 1) else 1 for op, _ in words)))
    w, n, o = P.sections(bytes(data))[P.SECTION_PROCS]
    for k, (_, pc) in enumerate(procs):
        struct.pack_into('<I', data, o + k * w + 24, pc)
    w, n, o = P.sections(bytes(data))[P.SECTION_CODE]
    at = 0
    for op, a in words:
        struct.pack_into('<Hh', data, o + 4 * at, op, a if op not in (0, 1) else 0)
        if op in (0, 1):
            struct.pack_into('<i', data, o + 4 * at + 4, a)
            at += 1
        at += 1
    label_off = len(data)
    for name, pc in labels:
        data += name.encode('latin1').ljust(24, bytes((0,))) + struct.pack('<I', pc)
    struct.pack_into('<4I', data, 32 + 16 * 1, 1, 28, len(labels), label_off)
    return bytes(data)


PUSHIS, PUSHREG, COMM, END, EQ, IF = 29, 4, 8, 9, 22, 28


def synthetic_ai():
    """if 0 == BIT_CHK(5568): Wind of Oblivion at a random target, BIT_ON(5568), end;  L1: Power Charge on himself, end."""
    words = [(PUSHIS, 0), (PUSHIS, 5568), (COMM, 10), (PUSHREG, 0), (EQ, 0), (IF, 0),
             (PUSHIS, 352), (COMM, 8254), (COMM, 8236), (PUSHIS, 5568), (COMM, 11), (END, 0),
             (PUSHIS, 227), (COMM, 8254), (COMM, 8243), (END, 0)]
    return program([('ai', 0)], words, [('L1', 12)])


def blank_spr(tex, sprites):
    d = bytearray(0x20 + 8 * (tex + sprites) + 0x100 * tex)
    d[8:12] = b'SPR0'
    struct.pack_into('<HH', d, 0x14, tex, sprites)
    struct.pack_into('<II', d, 0x18, 0x20, 0x20 + 8 * tex)
    for i in range(tex):
        at = 0x20 + 8 * (tex + sprites) + 0x100 * i
        struct.pack_into('<II', d, 0x20 + 8 * i, 0, at)
        struct.pack_into('<HHH', d, at + 0x12, 128, 64, 19)
    return bytes(d)


class Readers(unittest.TestCase):
    def test_bank_blocks(self):
        d = bank(b'abc', bytes(40), b'xy')
        self.assertEqual([len(b) for b in F.bank_blocks(d)], [3, 40, 2])
        self.assertEqual(F.bank_blocks(d)[0], b'abc')
        with self.assertRaises(ValueError):
            F.bank_blocks(struct.pack('<I', 100) + bytes(8))

    def test_affinity_kind(self):
        self.assertEqual([F.affinity_kind(0, w) for w in (0x0014, 0x0100, 0x0200, 0x0400, 0x0814, 0x1000)], ['normal', 'null', 'repel', 'drain', 'weak', 'resist'])
        self.assertEqual([F.affinity_kind(12, w) for w in (0x2000, 0x0014, 0x00FF, 0x000A)], ['null', 'normal', 'weak', 'resist'])

    def test_enemy_row(self):
        unit0 = bytearray(2 * F.ENEMY_ROW)
        row = bytearray(F.ENEMY_ROW)
        row[3] = 6
        struct.pack_into('<HH', row, 4, 1000, 400)
        row[8:13] = bytes((4, 4, 3, 8, 16))
        struct.pack_into('<H', row, 0x0E, 42)
        struct.pack_into('<HH', row, 0x1E, 240, 7000)
        unit0[F.ENEMY_ROW:] = row
        aff = bytearray(2 * F.AFFINITY_ROW)
        struct.pack_into('<16H', aff, F.AFFINITY_ROW, *([0x14] * 4 + [0x0800] + [0x14] * 11))
        names = bytearray(19 * 100)
        names[42 * 19:42 * 19 + 5] = b'Mazio'
        enemies = bytearray(21 * 2)
        enemies[21:21 + 9] = b'Test Boss'
        ai = bytearray(F.AI_ROW * 2)
        ai[F.AI_ROW] = 1
        struct.pack_into('<H', ai, F.AI_ROW + 2, 3)
        e = F.enemy([bytes(unit0), bytes(aff)], [b'', bytes(names), bytes(enemies)], [b''] * 8 + [bytes(ai)], 1)
        self.assertEqual((e['name'], e['level'], e['hp'], e['sp'], e['stats'], e['exp'], e['yen'], e['skills'], e['skill_names'], e['ai_program']),
                         ('Test Boss', 6, 1000, 400, [4, 4, 3, 8, 16], 240, 7000, [42], ['Mazio'], 3))
        self.assertEqual(e['affinity'], {'wind': 'weak'})

    def test_skill_row_projection(self):
        golden = bytearray(44)
        golden[0] = 2
        golden[4:7] = bytes((2, 1, 7))
        golden[8:44] = bytes(range(36))
        table = bytes(44) + bytes(golden)
        ps2 = F.skill_row_ps2_shape(table, 1, True)
        self.assertEqual(len(ps2), 40)
        self.assertEqual(ps2[0:4], bytes((2, 2, 1, 7)))
        self.assertEqual(ps2[4:], bytes(range(36)))
        self.assertEqual(F.skill_row_ps2_shape(bytes(40) + ps2, 1, False), ps2)

    def test_ai_model(self):
        prog = synthetic_ai()
        env = {'bits': {}, 'glob': {}, 'more': 0, 'buff': 0, 'hp': 100, 'yu_hp': 100, 'down': 0}
        self.assertEqual(F.run_ai(prog, 'ai', env), (('skill', 352), 'random', []))
        self.assertEqual(env['bits'], {5568: 1})
        self.assertEqual(F.run_ai(prog, 'ai', env), (('skill', 227), 'self', []))

    def test_party_by_date(self):
        words = [(PUSHIS, 6), (PUSHIS, 6), (PUSHIS, 17), (PUSHIS, 4), (COMM, 64), (PUSHREG, 0), (PUSHIS, 2), (COMM, 56), (END, 0)]
        bf = program([('first', 0), ('into_tv_world', 0)], words)
        self.assertEqual(F.party_in_by_date(bf), [(2, (4, 17, 6, 6))])

    def test_archives(self):
        member = blank_spr(1, 2)
        head = b'jyou.spr'.ljust(0xFC, bytes((0,))) + struct.pack('<I', len(member))
        arc = head + member + bytes((-len(member)) % 0x40) + bytes(0x100)
        self.assertEqual([(n, len(v)) for n, v in F.kind1_members(arc)], [('jyou.spr', len(member))])
        self.assertEqual(F.spr_shape(member), (1, 2, [(128, 64, 19)]))
        self.assertIsNone(F.spr_shape(bytes(64)))

    def test_comm_calls_take_the_operand_run(self):
        words = [(PUSHIS, 5), (COMM, 8414), (PUSHIS, 0), (PUSHIS, 3), (COMM, 35), (PUSHIS, 524), (COMM, 8412), (END, 0)]
        bf = program([('p', 0)], words)
        self.assertEqual(F.comm_calls(bf, {8412, 35}), [(4, 35, [0, 3]), (6, 8412, [524])])


class Committed(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.m = json.loads(MAP.read_text(encoding='utf-8'))
        cls.doc = DOC.read_text(encoding='utf-8')

    def test_shadow_yosuke(self):
        e = self.m['enemies']['256']
        p, g = e['ps2'], e['golden']
        self.assertEqual((p['name'], p['level'], p['hp'], p['sp'], p['stats'], p['exp'], p['yen'], p['ai_program']), ('Shadow Yosuke', 3, 300, 200, [3, 4, 5, 5, 3], 138, 500, 2))
        self.assertEqual((g['name'], g['level'], g['hp'], g['sp'], g['stats'], g['exp'], g['yen'], g['ai_program']), ('Shadow Yosuke', 3, 300, 200, [4, 5, 8, 10, 2], 100, 3000, 2))
        self.assertEqual(p['affinity'], {'physical': 'resist', 'electric': 'weak', 'light': 'null', 'dark': 'null', 'dizzy': 'null'})
        self.assertEqual(g['affinity'], {'electric': 'weak', 'light': 'null', 'dark': 'null', 'dizzy': 'null'})
        self.assertEqual((p['skills'], g['skills']), ([], []))

    def test_shadow_chie_and_yukiko(self):
        c = self.m['enemies']['257']
        self.assertEqual((c['ps2']['level'], c['ps2']['hp'], c['ps2']['sp'], c['ps2']['stats'], c['ps2']['exp'], c['ps2']['yen']), (6, 1000, 500, [4, 3, 2, 5, 4], 280, 3000))
        self.assertEqual((c['golden']['level'], c['golden']['hp'], c['golden']['sp'], c['golden']['stats'], c['golden']['exp'], c['golden']['yen']), (6, 1000, 400, [4, 4, 3, 8, 16], 240, 7000))
        self.assertEqual(c['ps2']['affinity']['physical'], 'resist')
        self.assertEqual(c['golden']['affinity']['wind'], 'weak')
        self.assertEqual((c['ps2']['ai_program'], c['golden']['ai_program']), (3, 3))
        y = self.m['enemies']['258']
        self.assertEqual((y['ps2']['hp'], y['golden']['hp'], y['ps2']['exp'], y['golden']['exp']), (1050, 2500, 1668, 1668))
        self.assertEqual((y['ps2']['ai_program'], y['golden']['ai_program']), (4, 4))
        self.assertNotIn('ice', y['ps2']['affinity'])
        self.assertEqual(y['golden']['affinity']['ice'], 'weak')

    def test_formations(self):
        f = self.m['formations']
        self.assertEqual({k: v['ps2']['enemies'] for k, v in f.items()}, {'512': [256], '513': [257], '514': [258], '524': [268, 268], '532': [275]})
        for k, v in f.items():
            self.assertEqual(v['ps2'], v['golden'], k)

    def test_skills(self):
        s = self.m['skills']
        for i in ('0', '39', '121', '215', '218', '222', '227', '352', '42', '29', '243', '353'):
            self.assertTrue(s[i]['same'], i)
        self.assertEqual(s['352']['fields']['power'], 20)
        self.assertEqual((s['352']['fields']['cost'], s['352']['fields']['element']), (1, 'wind'))
        self.assertEqual((s['39']['fields']['power'], s['39']['fields']['cost'], s['39']['fields']['element'], s['39']['fields']['hit']), (40, 4, 'electric', 98))
        self.assertEqual((s['227']['fields']['buff_bits'], s['227']['fields']['cost']), (1024, 15))
        self.assertEqual((s['121']['fields']['power'], s['121']['fields']['cost_is_hp_percent'], s['121']['fields']['cost']), (65, 1, 5))
        self.assertEqual((s['42']['fields']['target'], s['29']['fields']['target'], s['353']['fields']['target']), ('group', 'group', 'single'))
        self.assertFalse(s['162']['same'])
        self.assertEqual((s['162']['fields']['ailment_chance'], s['162']['golden_fields']['ailment_chance']), (10, 25))

    def test_ai_rotations(self):
        r = self.m['ai_yosuke']['rotation_12_turns']
        cycle = ['skill352', 'skill227', 'attack', 'guard'] * 3
        self.assertEqual(r['plain']['ps2'], cycle)
        self.assertEqual(r['knocked_down_every_call']['ps2'], cycle)
        self.assertEqual(r['plain']['golden'], ['skill352', 'skill227'] + ['attack'] * 10)
        self.assertEqual(r['knocked_down_every_call']['golden'], r['plain']['golden'])
        self.assertEqual(r['yu_hp_30_or_less_from_call_4']['golden'], ['skill352', 'skill227', 'attack'] + ['message'] * 9)
        self.assertEqual(r['one_more_on_odd_calls']['golden'][:4], ['skill352', 'skill352', 'skill227', 'message'])

    def test_party_and_yu(self):
        for g in ('ps2', 'golden'):
            self.assertEqual(self.m['party_by_date'][g], [[2, [4, 17, 6, 6]], [3, [4, 18, 6, 6]], [4, [4, 30, 6, 6]]], g)
        lv = self.m['yu_hp_sp']['levels_1_to_5']
        self.assertEqual(lv['1'], {'ps2': [70, 41], 'golden': [70, 41]})
        for k, v in lv.items():
            self.assertEqual(v['ps2'], v['golden'], k)
        self.assertEqual(self.m['yu_hp_sp']['golden_payload_sha256'], '88795bd395dc2bc08bed4ac39607d1359de8a8091d0f9234367108e838eff677')
        curve = self.m['persona']['exp_curves']
        self.assertEqual((curve['2']['ps2'][:3], curve['2']['golden'][:3]), ([20, 47, 99], [28, 66, 139]))
        self.assertEqual(curve['9']['ps2'], curve['9']['golden'])
        self.assertEqual([e[3] for e in self.m['persona']['izanagi']['events'][:3]], ['Zio', 'Cleave', 'Rakukaja'])
        self.assertTrue(self.m['persona']['izanagi']['ps2_equals_golden'])

    def test_scheduler(self):
        s = self.m['scheduler_04_15_pm_c']
        enc = lambda calls: [v[0] for c, v in calls if c == 8412]
        self.assertEqual((enc(s['ps2']), enc(s['golden'])), ([524, 512], [524, 512]))
        self.assertEqual({c for c, v in s['golden']} - {c for c, v in s['ps2']}, {16385, 16386, 16387, 34, 150})
        self.assertEqual([v for c, v in s['golden'] if c == 34], [[0, 34], [0, 34]])

    def test_result_screens_and_sprite_shells(self):
        r = self.m['result_screens']['ps2']
        for k in ('SIMPLE_W.BIN', 'SIMPLE_S.BIN'):
            self.assertEqual([(n, size, sh[0], sh[1], sh[2][0][:2]) for n, size, sh in r[k]],
                             [('reslt1.spr', 20096, 1, 26, [256, 128]), ('reslt02.spr', 16832, 1, 2, [256, 128]), ('reslt03.spr' if k == 'SIMPLE_W.BIN' else 'reslt04.spr', 67072, 1, 10, [256, 512])])
        self.assertEqual(r['BR_MSG.BIN'], [['sysmsg0_br.bmd', 3113], ['sysmsg1_br.bmd', 967]])
        spr = self.m['ps2_spr_files']
        self.assertEqual(len(spr), 46)
        jyou = [k for k in spr if k.startswith('FONT/JYOU_')]
        self.assertEqual(len(jyou), 15)
        for k in jyou:
            self.assertEqual((spr[k]['size'], spr[k]['textures'], spr[k]['sprites'], spr[k]['texture_shapes']), (17792, 1, 2, [[128, 128, 19]]), k)
        s = spr['MEMCARD/SAVE_LOAD.SPR']
        self.assertEqual((s['size'], s['textures'], s['sprites'], s['texture_shapes']), (64224, 4, 76, [[256, 256, 20], [64, 128, 20], [256, 64, 20], [256, 64, 20]]))
        self.assertEqual(sum(v['sprites'] for k, v in spr.items() if k.startswith('CAMP/PARTY/FLD_KAO0')), 7)
        self.assertEqual(spr['FACILITY/VELVET01.SPR']['sprites'], 489)

    def test_castle(self):
        c = self.m['castle']
        rows = c['dungeon_bin_rows_5_to_13']
        self.assertEqual([k for k, v in rows.items() if v['ps2'] != v['golden']], ['6'])
        self.assertEqual((rows['6']['ps2'][16:20], rows['6']['golden'][16:20]), ('2846', '283c'))
        for i, hub in ((5, (23, 1)), (7, (23, 3)), (13, (23, 2))):
            self.assertEqual(struct.unpack('<HH', bytes.fromhex(rows[str(i)]['ps2'])[:4]), hub)
        hubs = c['hub_event_tables']
        for room, proc in (('2', 'bossroom_door'), ('2', 'castle_item'), ('3', 'dressroom_door_1')):
            p = [e for e in hubs[room]['ps2'] if e['proc'] == proc][0]
            g = [e for e in hubs[room]['golden'] if e['proc'] == proc][0]
            self.assertEqual(g['flags'][0] - p['flags'][0], 96, proc)
        self.assertEqual([e for e in hubs['2']['ps2'] if e['proc'] == 'save_point'][0]['flags'], [-1, -1, -1])
        self.assertEqual([e for e in hubs['2']['golden'] if e['proc'] == 'save_point'][0]['flags'], [3110, -1, -1])
        self.assertEqual((len(c['dungeon_bf_ps2_only']), len(c['dungeon_bf_golden_only'])), (14, 35))
        for tag in ('ps2', 'golden'):
            self.assertEqual((c['boss_encounter_callers'][tag]['513'], c['boss_encounter_callers'][tag]['514'], c['boss_encounter_callers'][tag]['532']),
                             ('eve_dressroom_chie', 'eve_danceroom_yukiko', 'first_door'))

    def test_boss_scripts(self):
        b = self.m['boss_scripts']['e200']
        self.assertEqual(b['ps2_procs'], ['BTL_BOSS_200_ENCOUNT', 'BTL_BOSS_200_BTLSTART', 'BTL_BOSS_200_ACTSTART', 'BTL_BOSS_200_ACTEND', 'BTL_BOSS_200_BTLEND'])
        self.assertEqual(b['golden_procs'][:5], b['ps2_procs'])
        self.assertIn('InfoDefence', b['golden_procs'])
        self.assertEqual(len(self.m['boss_scripts']['e201']['golden_procs']), 22)

    def test_document(self):
        for needle in ('BTL_BOSS_200', 'encounter 512', 'sdl04_15_PM_C', 'into_tv_world', 'PARTY_IN', 'Zio', 'guard=256', 'enemyAI_d_yousuke', 'InfoDefence', 'eve_dressroom_chie',
                       'reslt1.spr', 'JYOU', 'SAVE_LOAD', '76', 'Not verified', '15 files'):
            self.assertIn(needle, self.doc, needle)
        self.assertNotIn('E:/', self.doc)
        self.assertNotIn('C:/p4pc', self.doc)


@unittest.skipUnless(BTL and (Path(BTL) / 'BATTLE' / 'UNIT.TBL').is_file(), 'P4PC_PS2_BTL_DIR not set')
class Ps2Battle(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.m = json.loads(MAP.read_text(encoding='utf-8'))
        cls.f = lambda self, p: (Path(BTL) / p).read_bytes()
        cls.b = {n: F.bank_blocks(cls.f(cls, 'BATTLE/%s.TBL' % n)) for n in ('UNIT', 'MSG', 'AICALC', 'ENCOUNT', 'SKILL')}

    def test_hashes(self):
        for k, v in self.m['sources']['ps2_files'].items():
            if k.startswith('BATTLE/'):
                d = self.f('' + k)
                self.assertEqual((len(d), hashlib.sha256(d).hexdigest()), (v['size'], v['sha256']), k)

    def test_enemies_formations_skills(self):
        for i, e in self.m['enemies'].items():
            self.assertEqual(F.enemy(self.b['UNIT'], self.b['MSG'], self.b['AICALC'], int(i), 21, 19), e['ps2'], i)
        for i, f in self.m['formations'].items():
            self.assertEqual(F.formation(self.b['ENCOUNT'][0], int(i)), f['ps2'], i)
        for i, s in self.m['skills'].items():
            self.assertEqual(F.skill_row_ps2_shape(self.b['SKILL'][1], int(i), False).hex(), s['ps2_row'], i)

    def test_rotation(self):
        def plain(t, env):
            env['more'] = 0
            env['down'] = 0
        seq = F.rotation(self.b['AICALC'][10], 'enemyAI_d_yousuke', 12, plain)
        self.assertEqual([('skill%d' % a[1]) if a[0] == 'skill' else a[0] for a in seq], self.m['ai_yosuke']['rotation_12_turns']['plain']['ps2'])

    def test_boss_and_result_files(self):
        pk = dict(F.kind1_members(self.f('BATTLE/BOSS/E200.BIN')))
        self.assertEqual({k: len(v) for k, v in pk.items()}, self.m['boss_scripts']['e200']['ps2_members'])
        self.assertEqual([n for n, _ in P.proc_table(pk['script/e200.bf'])], self.m['boss_scripts']['e200']['ps2_procs'])
        for k in ('SIMPLE_W', 'SIMPLE_S'):
            got = [[n, len(v), list(F.spr_shape(v)[:2]) + [[list(x) for x in F.spr_shape(v)[2]]]] for n, v in F.kind1_members(self.f('BATTLE/RESULT/%s.BIN' % k))]
            exp = [[n, s, [sh[0], sh[1], sh[2]]] for n, s, sh in self.m['result_screens']['ps2'][k + '.BIN']]
            self.assertEqual(got, exp)
        self.assertEqual([[n, len(v)] for n, v in F.kind1_members(self.f('BATTLE/RESULT/BR_MSG.BIN'))], self.m['result_screens']['ps2']['BR_MSG.BIN'])


@unittest.skipUnless(FLD and (Path(FLD) / 'FIELD' / 'SCRIPT' / 'FIELD.BF').is_file(), 'P4PC_PS2_FIELD_DIR not set')
class Ps2Field(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.m = json.loads(MAP.read_text(encoding='utf-8'))
        cls.f = lambda self, p: (Path(FLD) / p).read_bytes()

    def test_party_by_date(self):
        got = [[w, list(r)] for w, r in F.party_in_by_date(self.f('FIELD/SCRIPT/FIELD.BF'))]
        self.assertEqual(got, self.m['party_by_date']['ps2'])

    def test_scheduler(self):
        bf = self.f('SCHEDULER/SCHEDULER_04.BF')
        table = P.proc_table(bf)
        start = dict(table)['sdl04_15_PM_C']
        end = sorted(pc for _, pc in table if pc > start)[0]
        got = [[c, v] for p, c, v in F.comm_calls(bf, {8412, 34, 35, 8414, 8415, 8413, 50, 102, 150, 16385, 16386, 16387}) if start <= p < end]
        self.assertEqual(got, self.m['scheduler_04_15_pm_c']['ps2'])

    def test_dungeon_rows_and_sprites(self):
        d = self.f('FIELD/TABLE/DUNGEON.BIN')
        for i, r in self.m['castle']['dungeon_bin_rows_5_to_13'].items():
            self.assertEqual(d[int(i) * 16:int(i) * 16 + 16].hex(), r['ps2'], i)
        for k in ('FONT/JYOU_01.SPR', 'FONT/JYOU_08_B.SPR', 'MEMCARD/SAVE_LOAD.SPR'):
            sh = F.spr_shape(self.f(k))
            exp = self.m['ps2_spr_files'][k]
            self.assertEqual((sh[0], sh[1], [list(x) for x in sh[2]]), (exp['textures'], exp['sprites'], exp['texture_shapes']), k)


@unittest.skipUnless(ELF and Path(ELF).is_file() and (STEAM / 'P4G.exe').is_file(), 'P4PC_PS2_ELF or the Steam executable is not available')
class LevelTable(unittest.TestCase):
    def test_yu_hp_sp(self):
        m = json.loads(MAP.read_text(encoding='utf-8'))
        elf = Path(ELF).read_bytes()
        e_phoff, = struct.unpack_from('<I', elf, 0x1C)
        n, = struct.unpack_from('<H', elf, 0x2C)
        es, = struct.unpack_from('<H', elf, 0x2A)
        segs = []
        for i in range(n):
            t, off, va, pa, fs, ms, fl, al = struct.unpack_from('<8I', elf, e_phoff + i * es)
            segs.append((t, off, va, fs))

        def rd(addr, ln):
            for t, off, va, fs in segs:
                if t == 1 and va <= addr < va + fs:
                    return elf[off + addr - va:off + addr - va + ln]
        with open(STEAM / 'P4G.exe', 'rb') as f:
            f.seek(0x90B6E0)
            g = f.read(4356)
        self.assertEqual(hashlib.sha256(g).hexdigest(), m['yu_hp_sp']['golden_payload_sha256'])
        for lv, v in m['yu_hp_sp']['levels_1_to_5'].items():
            lv = int(lv)
            self.assertEqual(list(struct.unpack('<HH', rd(0x5DD844 + lv * 0x2C + 4, 4))), v['ps2'])
            self.assertEqual(list(struct.unpack_from('<HH', g, (lv - 1) * 44 + 4)), v['golden'])


@unittest.skipUnless((STEAM / 'data.cpk').is_file(), 'Golden install not available')
class GoldenData(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        import formats
        cls.formats = formats
        cls.m = json.loads(MAP.read_text(encoding='utf-8'))
        cls.cpk = {}
        for name in ('data_e.cpk', 'data.cpk'):
            if (STEAM / name).is_file():
                f = open(STEAM / name, 'rb')
                rd = formats.file_reader(f)
                cls.cpk[name] = (rd, {p.lower(): (o, s, x) for p, o, s, x in formats.cpk_entries(rd)})
        init = cls.get(cls, 'init_free.bin')
        var, es = formats.pak_entries(init)
        cls.init = {n: init[o:o + s] for n, o, s in es}
        cls.b = {n: F.bank_blocks(cls.init['battle/%s.TBL' % n]) for n in ('UNIT', 'MSG', 'AICALC', 'ENCOUNT', 'SKILL')}

    def get(self, p):
        for name in ('data_e.cpk', 'data.cpk'):
            rd, ents = self.cpk.get(name, (None, {}))
            if p.lower() in ents:
                o, s, x = ents[p.lower()]
                d = rd(o, s)
                return self.formats.crilayla(d) if x != s else d
        raise KeyError(p)

    def test_enemies_formations_skills(self):
        for i, e in self.m['enemies'].items():
            self.assertEqual(F.enemy(self.b['UNIT'], self.b['MSG'], self.b['AICALC'], int(i), 21, 23), e['golden'], i)
        for i, f in self.m['formations'].items():
            self.assertEqual(F.formation(self.b['ENCOUNT'][0], int(i)), f['golden'], i)
        for i, s in self.m['skills'].items():
            self.assertEqual(F.skill_row_ps2_shape(self.b['SKILL'][1], int(i), True).hex(), s['golden_row'], i)

    def test_rotations_on_the_golden_program(self):
        def plain(t, env):
            env['more'] = 0
            env['down'] = 0

        def yu_low(t, env):
            env['more'] = 0
            env['down'] = 0
            env['yu_hp'] = 20 if t >= 3 else 100
        for name, pol in (('plain', plain), ('yu_hp_30_or_less_from_call_4', yu_low)):
            seq = F.rotation(self.b['AICALC'][10], 'enemyAI_d_yousuke', 12, pol)
            self.assertEqual([('skill%d' % a[1]) if a[0] == 'skill' else a[0] for a in seq], self.m['ai_yosuke']['rotation_12_turns'][name]['golden'], name)

    def test_party_and_scripts(self):
        got = [[w, list(r)] for w, r in F.party_in_by_date(self.init['field/script/field.bf'])]
        self.assertEqual(got, self.m['party_by_date']['golden'])
        var, es = self.formats.pak_entries(self.get('battle/boss/e200.bin'))
        members = {n: (o, s) for n, o, s in es}
        self.assertEqual({n: s for n, (o, s) in members.items()}, self.m['boss_scripts']['e200']['golden_members'])
        o, s = members['script/e200.bf']
        script = self.get('battle/boss/e200.bin')[o:o + s]
        self.assertEqual([n for n, _ in P.proc_table(script)], self.m['boss_scripts']['e200']['golden_procs'])
        sched = self.get('scheduler/scheduler_04.bf')
        table = P.proc_table(sched)
        start = dict(table)['sdl04_15_PM_C']
        end = sorted(pc for _, pc in table if pc > start)[0]
        got = [[c, v] for p, c, v in F.comm_calls(sched, {8412, 34, 35, 8414, 8415, 8413, 50, 102, 150, 16385, 16386, 16387}) if start <= p < end]
        self.assertEqual(got, self.m['scheduler_04_15_pm_c']['golden'])

    def test_castle_golden_only_commands_are_handled(self):
        """Every Golden-only id used by the castle scripts has an entry in the stage-A table of golden_bf_field.c."""
        import re
        src = (ROOT / 'src' / 'platform' / 'golden' / 'golden_bf_field.c').read_text(encoding='utf-8')
        handled = {int(x, 0) for x in re.findall(r'\{(0x[0-9A-Fa-f]+|\d+)u,', src)}

        def golden_only(i):
            limits = ((0, 0x1000, 121), (0x1000, 0x2000, 51), (0x2000, 0x3000, 276), (0x3000, 0x4000, 61))
            for lo, hi, n in limits:
                if lo <= i < hi:
                    return i - lo >= n
            return True
        scripts = [self.init['field/script/field.bf'], self.init['field/script/support.bf'], self.get('field/script/dungeon.bf'), self.get('field/script/dungeon01.bf')]
        for room in (1, 2, 3):
            var, es = self.formats.pak_entries(self.get('field/pack/fd023_00%d.arc' % room))
            scripts += [self.get('field/pack/fd023_00%d.arc' % room)[o:o + s] for n, o, s in es if n.endswith('.bf')]
        used = set()
        for bf in scripts:
            used |= {a & 0xFFFF for p, op, a in F.code(bf) if op == 8}
        missing = sorted(i for i in used if golden_only(i) and i not in handled)
        self.assertEqual(missing, [])
        self.assertTrue({150, 154, 155, 156, 4150, 4163, 12363} <= used)

    def test_golden_result_files(self):
        w = self.formats.pak_entries(self.get('battle/result/simple_w.arc'))[1]
        self.assertEqual([[n, s] for n, o, s in w], self.m['result_screens']['golden']['simple_w.arc'])


if __name__ == '__main__':
    unittest.main()
