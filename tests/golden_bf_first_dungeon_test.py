#!/usr/bin/env python3
"""docs/golden_mode/specs/re/bf-first-dungeon-commands-i386.md and bf-trophy-events-i386.json: the first-dungeon BF
command contracts read from the 2020 i386 build, as executable reference models with fixed vectors, plus a check that
the document's tables agree with bf-i386-registry.json. Reads only committed documents; no Golden or retail bytes."""
import json
from pathlib import Path
import re
import unittest

RE_DIR = Path(__file__).resolve().parents[1] / 'docs' / 'golden_mode' / 'specs' / 're'
DOC = RE_DIR / 'bf-first-dungeon-commands-i386.md'
STAMP_DOC = RE_DIR / 'bf-scheduler-save-commands-i386.md'
TROPHY = RE_DIR / 'bf-trophy-events-i386.json'
REGISTRY = RE_DIR / 'bf-i386-registry.json'
ROW = re.compile(r'^\| (\d+) \(0x[0-9A-Fa-f]+\) \| (\d+) \| ([\d,]+) \| `(0x[0-9A-Fa-f]+)` \|')
WAVE = {125: 0, 126: 0, 127: 0, 130: 0, 131: 2, 132: 2, 141: 0, 150: 2, 154: 0, 155: 0, 156: 0, 12363: 0}


class Trophy:
    """Command 150 as read from 0x76AA30: kind i0, value i1. Returns the unlock ids enqueued by one call."""

    def __init__(self, doc):
        self.table = {row['kind']: row for row in doc['kinds']}
        self.counters = {}
        self.bits = set()
        self.distinct = 0

    def _bump(self, offset):
        self.counters[offset] = min(self.counters.get(offset, 0) + 1, 255)
        return self.counters[offset]

    def call(self, kind, value):
        row = self.table.get(kind)
        if row is None or row['mode'] == 'none':
            return []
        mode = row['mode']
        if mode == 'direct':
            return [row['unlock']]
        if mode == 'counter':
            count = self._bump(row['counter_offset'])
            return [row['unlock']] if count >= row['threshold'] else []
        if mode == 'counter-tiers':
            count = self._bump(row['counter_offset'])
            return [next(unlock for floor, unlock in row['tiers'] if count >= floor)]
        if mode == 'value':
            if 'tiers' in row:
                return [unlock for floor, unlock in row['tiers'] if value >= floor][:1]
            return [row['unlock_below'] if value < row['limit'] else row['unlock_at_or_above']]
        if mode == 'set':
            if value >> 5 >= row['words']:
                return []
            if value not in self.bits:
                self.bits.add(value)
                self.distinct = (self.distinct + 1) & 0xFF
            return [row['unlock']] if self.distinct >= row['threshold'] else []
        raise AssertionError(mode)


class Queue:
    """0x748E20: a trophy id waits in the queue at most once; nothing is queued without the trophy task."""

    def __init__(self, task=True):
        self.task, self.items = task, []

    def push(self, ids):
        for ident in ids:
            if self.task and ident not in self.items:
                self.items.append(ident)


class StateSwap:
    """Commands 154 and 155 over a staging block, a live state and the scene-present bit (flag block +0x28C bit 0x10)."""

    DEFAULT = {'items': 'zero', 'party': 'default', 'flags': 'default', 'cash': None}

    def __init__(self, live):
        self.live, self.block, self.present = dict(live), {'items': 'zero', 'party': 'zero', 'flags': 'zero', 'cash': 0}, False

    def c154(self):
        saved = dict(self.block)
        self.block = dict(self.live)
        self.live = dict(saved) if self.present else dict(self.DEFAULT, cash=self.live['cash'])
        return 1

    def c155(self):
        scene = dict(self.live)
        self.live = dict(self.block)
        self.block = scene
        self.present = True
        return 1


def clone_slot(records):
    """Command 12363 over a list of 23 records {id, flags, data}: returns 1, mutating the records."""
    if any(r['id'] == 0x20 for r in records):
        return 1
    source = next((dict(r) for r in records if r['id'] == 0x1F), None)
    if source is None:
        raise ValueError('slot 0x1F absent: retail copies uninitialised stack bytes; a port refuses by name')
    free = next(r for r in records if r['id'] == 0)
    free.update(id=0x20, flags=0, data=source['data'])
    free['flags'] |= 4
    return 1


MONTH_DAYS = (31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31)   # table at 0x95A674, January first, February has 29
PERIODS = ('AM_A', 'AM_B', 'PM_A', 'PM_B', 'PM_C', 'PM_D', 'PM_E')   # the 8-byte name table of the scheduler task


def decode_day(index):
    """0x4F0180: day-of-game-year index (0 = April 1st, 366 days) -> (month 1..12, day 1..31)."""
    index %= 366
    month = 3                                                      # zero-based April
    for _ in range(12):
        if index < MONTH_DAYS[month]:
            break
        index -= MONTH_DAYS[month]
        month = (month + 1) % 12
    return month + 1, index + 1


def scheduler_names(day_index, period):
    """The two names the sdlScheduler task (0x4F8300) builds: the month's BF file and the script label."""
    month, day = decode_day(day_index)
    return 'scheduler/scheduler_%02d.bf' % month, 'sdl%02d_%02d_%s' % (month, day, PERIODS[period])



class GameStamp:
    """Tasks 0x73A6E0 (windows 3/5) and 0x73A930 (windows 6/8): the save prompt flow behind commands 144/145 and 146/147.
    step() returns 0 (yield) or -1 (end of task). `answers` / `save` are callables standing in for the window poll
    (0 = no answer yet, 1/2 = choice + 1) and for the memory-card result (0 = running, 1 = saved, 2/3 = failed)."""

    def __init__(self, first_kind, second_kind, window_answer, save_result):
        self.kinds = (first_kind, second_kind)
        self.state = 0
        self.window = None
        self.window_answer = window_answer
        self.save_result = save_result
        self.started_save = False
        self.log = []

    def _open(self, which):
        self.window = self.kinds[which]
        self.log.append(('window', self.window))

    def step(self):
        if self.state == 0:
            self.state = 1
            return 0
        if self.state == 1:
            self._open(0)
            self.state = 2
            return 0
        if self.state == 2:
            a = self.window_answer(self.window)
            if a == 1:
                self.state = 5
            elif a == 2:
                self._open(1)
                self.state = 4
            return 0
        if self.state == 4:
            a = self.window_answer(self.window)
            if a == 1:
                return -1
            if a == 2:
                self.state = 1
            return 0
        if self.state == 5:
            self.started_save = True
            self.log.append(('mcProc', 3))
            self.state = 6
        if self.state == 6:
            r = self.save_result()
            if r == 0:
                return 0
            if r == 1:
                return -1
            self._open(1)
            self.state = 4
            return 0
        raise AssertionError('state %d is never entered' % self.state)


class TaskTable:
    """The 'finished' observation of 145/147: a task whose body returned -1 lingers in list 3 until its end delay
    (at least 2 passes) runs out; the handle test needs the task to exist AND to be in list 3."""

    def __init__(self):
        self.listed = {}                      # handle -> [list number, end delay]

    def create(self, handle):
        self.listed[handle] = [2, 2]

    def task_returned_end(self, handle):
        self.listed[handle][0] = 3

    def end_of_pass(self):
        for h in list(self.listed):
            if self.listed[h][0] == 3:
                self.listed[h][1] -= 1
                if self.listed[h][1] <= 0:
                    del self.listed[h]

    def wait_145(self, handle):
        """Returns 1 (continue) or 0 (yield)."""
        t = self.listed.get(handle)
        return 1 if t is not None and t[0] == 3 else 0



class FirstDungeonTest(unittest.TestCase):
    def setUp(self):
        self.trophy_doc = json.loads(TROPHY.read_text(encoding='utf-8'))
        self.registry = {row['id']: row for row in json.loads(REGISTRY.read_text(encoding='utf-8'))['commands']}

    def test_document_tables_match_the_registry(self):
        found = {}
        for line in DOC.read_text(encoding='utf-8').splitlines():
            match = ROW.match(line)
            if match:
                ident, argc, uses, handler = match.groups()
                found[int(ident)] = (int(argc), int(uses.replace(',', '')), handler.lower())
        for ident in (131, 132, 150, 154, 155, 156, 141, 12363):
            self.assertIn(ident, found, ident)
        for ident, (argc, uses, handler) in found.items():
            row = self.registry[ident]
            self.assertEqual((row['i386']['argc'], row['uses'], row['i386']['handler'].lower()), (argc, uses, handler), ident)
        for ident, argc in WAVE.items():
            self.assertEqual(self.registry[ident]['i386']['argc'], argc, ident)
            self.assertIn(str(ident), DOC.read_text(encoding='utf-8'))

    def test_trophy_table_is_complete(self):
        self.assertEqual(self.trophy_doc['schema'], 'golden-bf-trophy-events-v1')
        kinds = [row['kind'] for row in self.trophy_doc['kinds']]
        self.assertEqual(kinds, list(range(1, 47)))
        unlocks = set()
        for row in self.trophy_doc['kinds']:
            for key in ('unlock', 'unlock_below', 'unlock_at_or_above'):
                unlocks.add(row.get(key))
            unlocks.update(unlock for _floor, unlock in row.get('tiers', []))
        unlocks.discard(None)
        self.assertEqual(unlocks, set(range(1, 50)))
        offsets = [row['counter_offset'] for row in self.trophy_doc['kinds'] if 'counter_offset' in row]
        self.assertEqual(len(offsets), len(set(offsets)))
        self.assertTrue(all(0 <= o <= 0xFD for o in offsets))

    def test_trophy_direct_and_unknown_kinds(self):
        t = Trophy(self.trophy_doc)
        self.assertEqual(t.call(1, 0), [1])
        self.assertEqual(t.call(46, 7), [49])
        self.assertEqual(t.call(15, 0), [35])
        for kind in (0, 45, 47, 255, -1):
            self.assertEqual(t.call(kind, 5), [], kind)

    def test_trophy_counters_saturate_and_threshold(self):
        t = Trophy(self.trophy_doc)
        for _ in range(49):
            self.assertEqual(t.call(10, 0), [])
        self.assertEqual(t.call(10, 0), [10])
        for _ in range(400):
            t.call(10, 0)
        self.assertEqual(t.counters[0], 255)
        self.assertEqual(t.call(10, 0), [10])
        t = Trophy(self.trophy_doc)
        self.assertEqual([t.call(37, 0) for _ in range(3)], [[], [], [45]])
        self.assertEqual([t.call(32, 0) for _ in range(5)], [[], [], [], [], [29]])

    def test_trophy_tiers_and_values(self):
        t = Trophy(self.trophy_doc)
        self.assertEqual([t.call(14, v) for v in (0, 99, 100, 5000)], [[14], [14], [15], [15]])
        self.assertEqual([t.call(16, v) for v in (0, 49, 50, 99, 100)], [[], [], [36], [36], [37]])
        t = Trophy(self.trophy_doc)
        got = [t.call(42, 0)[0] for _ in range(25)]
        self.assertEqual(got, [41] * 9 + [42] * 13 + [43] * 3)

    def test_trophy_set_counts_distinct_values(self):
        t = Trophy(self.trophy_doc)
        for v in range(249):
            self.assertEqual(t.call(18, v), [])
        self.assertEqual(t.call(18, 3), [])          # repeat: no new member
        self.assertEqual(t.call(18, 249), [17])      # the 250th distinct member
        self.assertEqual(t.call(18, 3), [17])        # repeats enqueue again once the byte is at least 250
        self.assertEqual(t.call(18, 1920), [])       # word index 60 is out of range
        self.assertEqual(t.distinct, 250)

    def test_queue_deduplicates_and_needs_the_task(self):
        q = Queue()
        q.push([3, 4, 3, 4, 5])
        self.assertEqual(q.items, [3, 4, 5])
        q = Queue(task=False)
        q.push([3])
        self.assertEqual(q.items, [])

    def test_state_swap_pair(self):
        player = {'items': 'P', 'party': 'P', 'flags': 'P', 'cash': 100}
        s = StateSwap(player)
        self.assertEqual(s.c154(), 1)                       # first entry: defaults, player kept in the block
        self.assertEqual(s.block, player)
        self.assertEqual(s.live['items'], 'zero')
        self.assertFalse(s.present)
        s.live.update(items='S', party='S', flags='S')      # the scene changes its own state
        scene = dict(s.live)
        self.assertEqual(s.c155(), 1)                       # back: player restored, scene state stored, bit set
        self.assertEqual(s.live, player)
        self.assertEqual(s.block, scene)
        self.assertTrue(s.present)
        s.c154()                                            # second entry: the stored scene state returns
        self.assertEqual(s.live, scene)
        self.assertEqual(s.block, player)
        s.c155()
        self.assertEqual(s.live, player)

    def test_clone_slot(self):
        records = [{'id': 0, 'flags': 0, 'data': 0} for _ in range(23)]
        records[3].update(id=0x1F, flags=9, data=77)
        self.assertEqual(clone_slot(records), 1)
        new = next(r for r in records if r['id'] == 0x20)
        self.assertEqual((new['data'], new['flags']), (77, 4))
        before = [dict(r) for r in records]
        self.assertEqual(clone_slot(records), 1)            # idempotent
        self.assertEqual(records, before)
        with self.assertRaises(ValueError):
            clone_slot([{'id': 0, 'flags': 0, 'data': 0} for _ in range(23)])


    def test_scheduler_date_and_names(self):
        self.assertEqual(decode_day(0), (4, 1))
        self.assertEqual(decode_day(29), (4, 30))
        self.assertEqual(decode_day(30), (5, 1))
        self.assertEqual(decode_day(365), (3, 31))
        self.assertEqual(decode_day(366), (4, 1))              # modulo 366
        self.assertEqual(sum(MONTH_DAYS), 366)
        days = [decode_day(i) for i in range(366)]
        self.assertEqual(len(set(days)), 366)                  # every date of the game year, once
        self.assertIn((2, 29), days)
        self.assertEqual(scheduler_names(0, 0), ('scheduler/scheduler_04.bf', 'sdl04_01_AM_A'))
        self.assertEqual(scheduler_names(31 + 30, 6), ('scheduler/scheduler_06.bf', 'sdl06_01_PM_E'))


    def run_stamp(self, kinds, answers, saves):
        answers = list(answers)
        saves = list(saves)
        t = GameStamp(kinds[0], kinds[1], lambda w: answers.pop(0) if answers else 0, lambda: saves.pop(0) if saves else 0)
        for n in range(40):
            if t.step() == -1:
                return t, n
        return t, None

    def test_game_stamp_flow(self):
        t, n = self.run_stamp((3, 5), [0, 1], [0, 1])             # first prompt answered 'save', card saves
        self.assertIsNotNone(n)
        self.assertEqual(t.log, [('window', 3), ('mcProc', 3)])
        t, n = self.run_stamp((6, 8), [2, 1], [])                 # first prompt 'no', second prompt 'give up'
        self.assertEqual(t.log, [('window', 6), ('window', 8)])
        self.assertFalse(t.started_save)
        self.assertIsNotNone(n)
        t, n = self.run_stamp((3, 5), [1, 2, 2, 1], [3])      # save fails (3) -> prompt 2 -> back to prompt 1 -> 'no' -> prompt 2 -> give up
        self.assertEqual([e[1] for e in t.log], [3, 3, 5, 3, 5])
        self.assertTrue(t.started_save)
        self.assertIsNotNone(n)

    def test_wait_observes_the_finished_window_once(self):
        tab = TaskTable()
        tab.create(7)
        self.assertEqual(tab.wait_145(7), 0)                      # running: yield
        tab.task_returned_end(7)
        tab.end_of_pass()                                         # same pass: end delay 2 -> 1, still listed
        self.assertEqual(tab.wait_145(7), 1)                      # the BF poll of the next frame sees it
        tab.end_of_pass()
        self.assertEqual(tab.wait_145(7), 0)                      # gone: the 2020 build yields forever
        self.assertEqual(tab.wait_145(0), 0)                      # never started: yields forever

    def test_stamp_document_rows_match_the_registry(self):
        registry = {c['id']: c for c in json.loads(REGISTRY.read_text(encoding='utf-8'))['commands']}
        seen = set()
        for line in STAMP_DOC.read_text(encoding='utf-8').splitlines():
            m = ROW.match(line)
            if not m:
                continue
            cid = int(m.group(1))
            seen.add(cid)
            self.assertEqual(int(m.group(2)), registry[cid]['i386']['argc'], cid)
            self.assertEqual(m.group(4).upper().replace('0X', '0x'), registry[cid]['i386']['handler'], cid)
            self.assertEqual(int(m.group(3).replace(',', '')), registry[cid]['uses'], cid)
        self.assertEqual(seen, {144, 145, 146, 147, 151, 4147, 16385, 16386, 16387})


if __name__ == '__main__':
    unittest.main()
