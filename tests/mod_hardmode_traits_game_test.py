"""CHARACTER TRAITS of the bundled hard mode in the real game (the MOD_WITNESS lane of tests/mod_hardmode_game_test.py,
which imports this module and runs its scenarios: `--scenario traits-yosuke` and so on).

Each scenario puts ONE party member alone against a lone, durable, all-neutral ordinary enemy (encounter 253, enemy 138: the
protagonist-less lineup of the gear witnesses) and drives that member's commands from a probe package: the schedule is a list
of "attack" and "skill <ids>" tokens (the first id the member's skill list holds). The game's own damage and cost traces
(P4PC_DAMAGE_TRACE, P4PC_COST_TRACE) show every step the priority-60 gear/traits stage took for each resolved hit, and the mod
logs HARDMODE_TRAIT lines when a trait primes, applies or arms. Every scenario has:
  * a TRIGGER leg (the shipped TUNING): the steps and log lines the trait's rule predicts for the schedule, with the factor of
    the tier the member is at (HARDMODE_TRAIT tiers ... in the log);
  * a CONTROL leg (CHARACTER TRAITS off): the same schedule, no priority-60 step and no trait line at all;
  * a CAP leg (TUNING damage_cap 1.10, cost_floor 0.90 in the leg's copy of the mod): the same steps, clamped by the shared stage.
"""
from pathlib import Path
import os
import re
import shutil
import types

B = types.SimpleNamespace()     # the harness of mod_hardmode_game_test.py (Leg, need, STAGE_STEP, ...), set by register()
SEEDS: dict = {}

TRAIT_PROBE = "witness.hm-traits"
TRAIT_ENCOUNTER = 253            # one durable lone enemy, every elemental word 100% (the gear witnesses' neutral target)
TRAIT_SEED_BASE = os.environ.get("HT_BASE_SEED", "playthrough0604postkanji")
TRAIT_SEED_LATE = os.environ.get("HT_LATE_SEED", "playthrough1224evening")
SKILL_FIRE, SKILL_WIND, SKILL_DIA, SKILL_DIA_LINE = (1, 2, 3), (14, 15, 16), (0xC0, 0xC1, 0xC2), (0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5)
CAP_DAMAGE, CAP_COST = 1.10, 0.90
FIRE_SKILLS = range(1, 7)       # Agi .. Maragidyne: every Fire spell of Yukiko is priced through the cost stage
LIGHT_SKILL, DARK_SKILL = 702, 716   # the severe tier's own Kouga (Light, element 6) and Maeiga (Dark, element 7): data/severe.xml

# name -> (caster, base seed, schedule tokens). A token is ("attack",) or ("skill", id, id, ...).
CASES = {
    "yosuke": (2, TRAIT_SEED_BASE, (("attack",), ("skill", *SKILL_WIND), ("attack",))),
    "yukiko": (4, TRAIT_SEED_BASE, (("skill", *SKILL_FIRE), ("skill", *SKILL_DIA), ("skill", *SKILL_FIRE))),
    "kanji": (6, TRAIT_SEED_BASE, (("attack",),) * 4),
    # Yu: a skill, then a Persona switch (the second carried Persona) and a skill again, twice
    "yu": (1, TRAIT_SEED_BASE, (("skill", *SKILL_FIRE), ("persona", "2"), ("skill", *SKILL_FIRE))),
    "chie": (3, TRAIT_SEED_BASE, (("attack",),) * 8),
    # Naoto's real Light and Dark damage skills (Kouga, Maeiga: hard mode's severe tier teaches them from her join); the probe
    # writes them into the save's Persona skill slots, which hold what the save learned before the mod
    "naoto": (7, "playthrough1104school", (("skill", LIGHT_SKILL), ("skill", DARK_SKILL), ("skill", LIGHT_SKILL))),
}
GIVE = {"naoto": (LIGHT_SKILL, DARK_SKILL)}
CHARACTER_KEY = {1: "yu", 2: "yosuke", 3: "chie", 4: "yukiko", 6: "kanji", 7: "naoto"}
BASE_FACTOR = {"yosuke": (1.15, 1.20), "yukiko": (1.15, 1.20), "kanji": (1.15, 1.20), "naoto": (1.20, 1.25), "yu": (1.0, 1.10),
               "chie": (1.0, 1.10)}
YU_COST = (0.80, 0.75)
KANJI_LOW = 1.25
YUKIKO_EVOLVED_SP = 0.85

TIERS_LINE = re.compile(r"HARDMODE_TRAIT tiers yosuke=(\d) chie=(\d) yukiko=(\d) kanji=(\d) teddie=(\d) naoto=(\d)")
CMD_LINE = re.compile(r"TRAIT_PROBE cmd (\d+) (.*)")
TRAIT_LINE = re.compile(r"HARDMODE_TRAIT (yu|yosuke|chie|yukiko|kanji|teddie|naoto) (applied|primed|armed)(?: (\S+))?(?: (\S+))? tier=(\d) turn=(\d+)")
DAMAGE_HEAD = re.compile(r"p4pc: damage stage: skill 0x([0-9a-f]+) (party|enemy):(\d+) -> (party|enemy):(\d+) .*?(resolved|estimate)")
COST_HEAD = re.compile(r"p4pc: cost stage: skill 0x([0-9a-f]+) (party|enemy):(\d+) (sp|hp)")
STEP_LINE = re.compile(r"p4pc: (?:damage|cost) stage:\s+p4pc\.hardmode priority 60 load \d+ (?:multiply|add) ([-\d.e+]+): ")


def probe_package(mods, caster, schedule, encounter, give=(), hurt=False):
    """A MOD_WITNESS-only package beside hard mode: the lineup is the caster alone (p4.battle.formation); at the first frame
    with its command menu the probe issues the schedule's tokens one command at a time (p4.battle.choose, p4.battle.point), and
    logs every resolved party hit the frame after (so the game's stage traces are tied to a real hit)."""
    package = Path(mods) / TRAIT_PROBE
    package.mkdir(parents=True, exist_ok=True)
    (package / "mod.ini").write_text(
        f"[mod]\nid = {TRAIT_PROBE}\nname = Traits probe\nversion = 1.0.0\napi = 1.6\n"
        "requires = battle.formation, encounter, scene, stage.damage, battle.menu, advanced\npriority = 0\norder = 1\n", encoding="ascii")
    tokens = ", ".join("{" + ", ".join('"%s"' % part for part in token) + "}" for token in schedule)
    (package / "main.luau").write_text(f"""--!strict
local CASTER: number = {caster}
local TOKENS: {{{{string}}}} = {{{tokens}}}
local ENCOUNTER: number = {encounter}
local GIVE: {{number}} = {{{", ".join(str(k) for k in give)}}}
local SKILLS_BY_PC, REPLACE = 0x001094e0, 0x0010cd70
local given, HURT = false, {"true" if hurt else "false"}
p4.battle.formation(function(context): {{number}}?
    return {{CASTER}} -- a snapshot callback: no logging here
end)
local seen: {{string}} = {{}}
p4.damage.on({{kind = "multiply", priority = -100, fn = function(hit)
    if hit.resolved and hit.source_side == "party" then
        table.insert(seen, string.format("TRAIT_HIT who=%d skill=%d element=%s hit_kind=%s stock=%d", hit.source_id, hit.skill,
            tostring(hit.element), hit.hit_kind, hit.stock))
    end
    return nil
end}})
local personaRow, warpTries = 0, 0
local index, wanted: {{number}}?, launched, warped, waitUntil, frames, lastPanel, lastAct, lastPoint = 0, nil, false, false, 0, 0, "", -100, -100
local finished = false
p4.events.on("frame_start", function()
    frames += 1
    local menu = p4.battle.menu()
    local panel = if menu then string.format("%s cursor=%d id=%d command=%s", menu.panel, menu.cursor, menu.id, tostring(menu.command)) else ""
    if panel ~= lastPanel then
        lastPanel = panel
        p4.log("TRAIT_PROBE menu " .. panel)
    end
    for _, line in seen do
        p4.log(line)
    end
    table.clear(seen)
    local units = p4.battle.units()
    if units == nil then
        if not launched and p4.scene.state().ready then
            if not warped and warpTries < 4 then
                warpTries += 1
                local ok, why = p4.scene.warp({{ field = 7, room = 1, entry = 0 }})
                p4.log("TRAIT_PROBE warp ok=" .. tostring(ok) .. " why=" .. tostring(why))
                warped = ok
                waitUntil = frames + 120
            elseif frames >= waitUntil then
                local ok, why = p4.encounter.launch(ENCOUNTER)
                p4.log("TRAIT_PROBE launch ok=" .. tostring(ok) .. " why=" .. tostring(why))
                launched = ok
            end
        end
        return
    end
    if not given and #units.party >= 1 then
        given = true
        if #GIVE > 0 then
            -- the skills the caster's first slots hold are replaced by the witness skills (datPersonaReplaceSkill)
            local bySig = (p4.describe(SKILLS_BY_PC) :: any).signature :: string
            local replaceSig = (p4.describe(REPLACE) :: any).signature :: string
            local skills = p4.call(SKILLS_BY_PC, bySig, CASTER) :: number
            for slot, skill in GIVE do
                local old = p4.mem.read("u16", skills + 2 * (slot - 1))
                p4.call(REPLACE, replaceSig, skills - 0xC, old, skill)
                p4.log(string.format("TRAIT_PROBE gave character %d the skill %d in place of %d: now %d", CASTER, skill, old, p4.mem.read("u16", skills + 2 * (slot - 1))))
            end
        end
    end
    if HURT and #units.party >= 1 then
        -- Follow-Through refunds missing HP: the caster starts the battle at half of the HP the game gave her
        HURT = false
        for _, entry in units.party do
            if entry.id == CASTER then
                local hp = p4.mem.read("u16", entry.data + 8)
                local info = p4.describe(0x00231F20) -- datCalcSetHp(unit, hp): the game's own setter (a mod's direct store into a party record is refused)
                local ok, why = pcall(function() p4.call(0x00231F20, (info :: any).signature :: string, entry.data, math.max(1, hp // 2)) end)
                p4.log(string.format("TRAIT_PROBE hurt character %d hp %d -> %d ok=%s %s", CASTER, hp, math.max(1, hp // 2), tostring(ok), tostring(why)))
            end
        end
    end
    if menu == nil or finished then return end
    if menu.panel == "commands" and frames - lastAct > 40 then
        index += 1
        local token = TOKENS[index]
        if token == nil then
            finished = true
            p4.log("TRAIT_PROBE finished")
            return
        end
        lastAct = frames
        if token[1] == "persona" then
            wanted = nil
            personaRow = tonumber(token[2]) :: number
            local ok, why = p4.battle.choose("persona")
            p4.log(string.format("TRAIT_PROBE cmd %d persona %s ok=%s", index, token[2], tostring(ok) .. " " .. tostring(why)))
        elseif token[1] == "attack" then
            wanted = nil
            local ok, why = p4.battle.choose("attack")
            p4.log(string.format("TRAIT_PROBE cmd %d attack ok=%s", index, tostring(ok) .. " " .. tostring(why)))
        else
            local ids: {{number}} = {{}}
            for position = 2, #token do
                table.insert(ids, tonumber(token[position]) :: number)
            end
            wanted = ids
            local ok, why = p4.battle.choose("skill")
            p4.log(string.format("TRAIT_PROBE cmd %d skill %s ok=%s", index, table.concat(token, ",", 2), tostring(ok) .. " " .. tostring(why)))
        end
    elseif menu.panel == "persona" and personaRow > 0 and frames - lastPoint > 20 then
        lastPoint = frames
        local ok, why = p4.battle.point(personaRow)
        p4.log("TRAIT_PROBE persona point " .. personaRow .. " ok=" .. tostring(ok) .. " " .. tostring(why))
        personaRow = 0
    elseif menu.panel == "skills" and wanted ~= nil and frames - lastPoint > 20 then
        lastPoint = frames
        local row = 1
        local list = menu.skills
        if list ~= nil then
            p4.log("TRAIT_PROBE skills " .. table.concat(list :: {{any}}, ","))
            local found = false
            for _, want in wanted do -- the first candidate the list holds (the weakest: the enemy must last the schedule)
                if not found then
                    for position, id in list :: {{number}} do
                        if id == want then
                            row, found = position, true
                        end
                    end
                end
            end
        end
        local ok, why = p4.battle.point(row)
        p4.log("TRAIT_PROBE point " .. row .. " ok=" .. tostring(ok) .. " why=" .. tostring(why))
    end
end)
""", encoding="ascii")


def group_encounter(iso):
    """A durable ordinary retail group of two or three enemies read from the disc: a weakness hit downs one enemy, and a lone
    downed enemy would end the battle at once with an All-Out Attack (the schedule needs the battle to last). The ordinary
    formations are those with a 1 in the first word; the group of the highest summed base HP among low levels is taken."""
    if os.environ.get("HT_ENCOUNTER"):
        return int(os.environ["HT_ENCOUNTER"])
    files = B.retail_tables.battle_files(iso, ["UNIT.TBL", "ENCOUNT.TBL"])
    unit = B.retail_tables.blocks(files["UNIT.TBL"])
    encount = files["ENCOUNT.TBL"]
    records = B.struct.unpack_from("<I", encount, 0)[0] // 0x18
    best = None
    for record in range(records):
        base = 4 + record * 0x18
        enemies = [e for e in B.struct.unpack_from("<5H", encount, base + 8) if e]
        if B.struct.unpack_from("<I", encount, base)[0] != 1 or len(enemies) not in (2, 3) or any(e >= 256 for e in enemies):
            continue
        if any(unit[0][e * 60 + 3] > 20 for e in enemies):
            continue
        hp = sum(B.struct.unpack_from("<H", unit[0], e * 60 + 4)[0] for e in enemies)
        if best is None or (hp, -record) > best:
            best = (hp, -record)
    assert best is not None, "no ordinary group of two or three low-level enemies"
    return -best[1]


def parse(text, caster):
    """The run's log as an ordered event list: ("cmd", n, token text) when the probe issues a command, ("hit", [priority-60
    factors]) for each resolved damage stage of the caster, ("cost", skill, [factors]) for each SP price of the caster's skill
    the cost stage computed, ("enemy_hit",) for a resolved enemy hit on the caster, ("trait", name, what, ...) for the mod's
    own HARDMODE_TRAIT line."""
    events = []
    pending = None      # the stage block being read: [kind, skill, steps]
    for line in text.splitlines():
        match = CMD_LINE.search(line)
        if match:
            events.append(("cmd", int(match.group(1)), match.group(2)))
            pending = None
            continue
        head = DAMAGE_HEAD.search(line)
        if head:
            skill, side, source, tside, target, kind = head.groups()
            pending = None
            if kind == "resolved" and side == "party" and int(source) == caster:
                pending = ["hit", int(skill, 16), []]
            elif kind == "resolved" and side == "enemy" and tside == "party" and int(target) == caster:
                pending = ["enemy_hit", int(skill, 16), []]
            continue
        head = COST_HEAD.search(line)
        if head:
            skill, side, unit, resource = head.groups()
            pending = ["cost", int(skill, 16), []] if side == "party" and int(unit) == caster and resource == "sp" else None
            continue
        step = STEP_LINE.search(line)
        if step and pending is not None:
            pending[2].append(round(float(step.group(1)), 4))
            continue
        if ("p4pc: damage stage:   final" in line or "p4pc: cost stage:   final" in line) and pending is not None:
            kind, skill, steps = pending
            events.append(("enemy_hit",) if kind == "enemy_hit" else (kind, skill, steps) if kind == "cost" else ("hit", steps))
            pending = None
            continue
        match = TRAIT_LINE.search(line)
        if match:
            events.append(("trait", *match.groups()))
    return events


def tier_of(text, name):
    if name == "yu":
        return int(B.need(text, r"HARDMODE_TRAIT tiers .* yu=(\d) compendium=\d+", "Yu's tier at the battle's start").group(1))
    match = B.need(text, TIERS_LINE.pattern, "the tiers line at the battle's start")
    order = ("yosuke", "chie", "yukiko", "kanji", "teddie", "naoto")
    return int(match.group(1 + order.index(name)))


def run_case(leg, seeds, name, mode, seed=None, tuning_caps=False, modes=None):
    """One leg: mode 'on' (the shipped traits), 'off' (the setting off) or 'cap' (lowered caps in the leg's mod copy)."""
    caster, default_seed, schedule = CASES[name]
    seed = seed or default_seed
    settings = {"mode": "Hard", "adopt_on_load": "on", "freeze_shock": "off", "battle_retry": "off",
                "character_traits": "off" if mode == "off" else "on"}
    enabled = (B.PHYSSPLIT, B.PACKAGE, TRAIT_PROBE)
    run = leg(f"traits-{name}-{mode}-{seed}", settings, enabled=enabled)
    if mode == "cap":
        path = Path(run.common["P4PC_MOD_DIR"]) / B.PACKAGE / "files/DATA/HARDMODE/TUNING.TXT"
        text = path.read_text(encoding="utf-8")
        for old, new in (("damage_cap = 1.35", f"damage_cap = {CAP_DAMAGE:.2f}"), ("cost_floor = 0.70", f"cost_floor = {CAP_COST:.2f}")):
            assert old in text, old
            text = text.replace(old, new)
        path.write_text(text, encoding="utf-8")
    probe_package(run.common["P4PC_MOD_DIR"], caster, schedule, group_encounter(os.environ["P4PC_ISO"]), GIVE.get(name, ()), name == "chie")
    shutil.copytree(seeds / seed, run.card)
    text = run.walk("qol_load_free.walk", "600000,-1:-1", timeout=3000, grace=10, allow_timeout=True,
                    stop_on=r"TRAIT_PROBE finished",
                    extra={"P4PC_DAMAGE_TRACE": "1", "P4PC_COST_TRACE": "1", "P4PC_BATTLE_DRIVER": "cross,cross,cross"})
    refused = re.findall(r"p4pc: table-\w+ refused: .*|mods: refused .*", text)
    assert not refused, f"{run.name}: {refused[:3]}"
    B.need(text, r"TRAIT_PROBE launch ok=true", "the probe's battle")
    return text, parse(text, caster), caster


def trigger(name):
    def scenario(leg, seeds, modes, ai):
        for which, seed in (("base", CASES[name][1]), ("late", TRAIT_SEED_LATE)):
            for mode in ("on", "off", "cap"):
                if which not in os.environ.get("HT_SEEDS", "base,late").split(",") or mode not in os.environ.get("HT_LEGS", "on,off,cap").split(","):
                    continue
                text, events, caster = run_case(leg, seeds, name, mode, seed)
                check(name, mode, seed, text, events)
    return scenario


def check(name, mode, seed, text, events):
    """The steps the rule predicts for the schedule, over the game's own log. Yosuke's rule is modelled independently (the hits'
    categories alternate); Yukiko's and Kanji's are checked against the events the game lets happen (a heal, an enemy's hit)."""
    commands = [e for e in events if e[0] == "cmd"]
    hits = [e for e in events if e[0] == "hit"]
    assert len(commands) >= 3 and len(hits) >= 2, f"traits-{name}-{mode}: {len(commands)} commands, {len(hits)} hits: {commands}"
    if mode == "off":
        stray = [e for e in events if (e[0] == "hit" and e[1]) or (e[0] == "cost" and e[2]) or e[0] == "trait"]
        assert not stray, f"traits-{name}-off: a trait stage or line with the setting off: {stray[:4]}"
        print(f"mod_hardmode_game: traits-{name}-off ({seed}): {len(commands)} commands, {len(hits)} hits, no priority-60 step, no trait line")
        return
    tier = tier_of(text, name)
    # A hit after the trait's own "applied" line and before the next command belongs to an action the probe did not issue (an
    # All-Out Attack after a knockdown, a counter): the prime was already spent, so those hits are not part of the model.
    closed, kept = False, []
    for event in events:
        if event[0] == "cmd":
            closed = False
        elif event[0] == "trait" and event[1] == name and event[2] == "applied":
            closed = True
        elif event[0] == "hit" and closed:
            continue
        kept.append(event)
    events = kept
    cap = CAP_DAMAGE if mode == "cap" else None
    factor = expected_factor(name, tier, cap)
    stepped, token = [], ""
    if name == "yosuke":
        primed, category, acted = None, None, False
        for event in events:
            if event[0] == "cmd":
                if acted:
                    primed = "phys" if category == "wind" else "wind"
                acted = False
                token = event[2]
                category = "wind" if token.startswith("skill") else "phys"
            elif event[0] == "hit":
                want = [factor] if primed == category else []
                assert event[1] == want, f"traits-{name}-{mode}: {token}: steps {event[1]}, expected {want} (primed {primed})"
                acted = True
                stepped.append((token, event[1]))
    elif name == "yukiko":
        primed, fire = False, False
        for event in events:
            if event[0] == "cmd":
                token = event[2]
                fire = token.split()[1].split(",")[0] == str(SKILL_FIRE[0])
            elif event[0] == "trait" and event[2] == "primed":
                primed = True
            elif event[0] == "trait" and event[2] == "applied":
                assert primed and fire, f"traits-{name}-{mode}: applied without a heal or on a non-Fire cast"
                primed = False
            elif event[0] == "hit":
                want = [factor] if primed and fire else []
                assert event[1] == want, f"traits-{name}-{mode}: {token}: steps {event[1]}, expected {want} (primed {primed})"
                stepped.append((token, event[1]))
            elif event[0] == "cost" and event[2]:
                assert tier == 2 and primed and event[1] in FIRE_SKILLS, f"traits-{name}-{mode}: a cost step {event} (tier {tier}, primed {primed})"
                assert all(step == max(YUKIKO_EVOLVED_SP, CAP_COST if mode == "cap" else 0.0) for step in event[2]), event
        if tier == 2:
            assert any(e[0] == "cost" and e[2] for e in events), f"traits-{name}-{mode}: evolved, but no SP step on the primed Fire spell"
    elif name == "yu":
        switched = False
        for event in events:
            if event[0] == "cmd":
                token = event[2]
                if token.startswith("persona"):
                    switched = True
            elif event[0] == "cost":
                if event[2]:
                    assert switched and tier_cost_ok(event[2], tier, mode), f"traits-yu-{mode}: cost steps {event} while switched={switched}"
            elif event[0] == "hit":
                want = [factor] if switched and tier == 2 else []
                assert event[1] == want, f"traits-yu-{mode}: {token}: steps {event[1]}, expected {want} (switched {switched})"
                stepped.append((token, event[1]))
            elif event[0] == "trait" and event[2] == "applied":
                switched = False      # the skill's action ended: the price is taken after its hits, so the switch is spent here
        assert any(e[0] == "cost" and e[2] for e in events), f"traits-yu-{mode}: no cost step after a Persona switch"
    elif name == "chie":
        pass     # the HP refund is read from the mod's own lines below
    elif name == "naoto":
        primed, element, acted, applied = None, None, False, False
        for event in events:
            if event[0] == "cmd":
                if acted:          # the previous action ends: the consuming hit arms nothing, any other Light or Dark hit arms the other
                    primed = None if applied else (7 if element == 6 else 6)
                acted, applied = False, False
                token = event[2]
                element = 6 if token.split()[1].split(",")[0] == str(LIGHT_SKILL) else 7
            elif event[0] == "hit":
                want = [factor] if primed == element else []
                assert event[1] == want, f"traits-{name}-{mode}: {token}: steps {event[1]}, expected {want} (primed {primed})"
                acted, applied = True, bool(want)
                stepped.append((token, event[1]))
    elif name == "kanji":
        primed = False
        low_ok = {factor} if tier == 1 else {factor, min(KANJI_LOW, cap) if cap else KANJI_LOW}
        for event in events:
            if event[0] == "cmd":
                token = event[2]
            elif event[0] == "enemy_hit":
                primed = True
            elif event[0] == "hit":
                if primed:
                    assert event[1] and all(step in low_ok for step in event[1]), f"traits-{name}-{mode}: steps {event[1]}, expected {low_ok}"
                    stepped.append((token, event[1]))
                    primed = False
                else:
                    assert not event[1], f"traits-{name}-{mode}: a step without an enemy hit: {event[1]}"
    applied = sum(1 for _, steps in stepped if steps)
    if name == "chie":
        lines = [e for e in events if e[0] == "trait" and e[1] == "chie"]
        hurt = B.need(text, r"TRAIT_PROBE hurt character 3 hp (\d+) -> (\d+) ok=(\w+)", "the probe's hurt Chie")
        assert hurt.group(3) == "true", f"traits-chie-{mode}: the probe could not lower her HP: {hurt.group(0)}"
        assert lines, f"traits-chie-{mode}: no Follow-Through in {len(commands)} commands (a critical hit or a hit on a Down foe is needed)"
        refunds = re.findall(r"HARDMODE_TRAIT chie applied hp=(\d+)>(\d+) max=(\d+)", text)
        assert refunds and all(int(after) - int(before) == max(1, int(full * (0.10 if tier == 2 else 0.06))) or int(after) == int(full)
                               for before, after, full in ((b, a, int(m)) for b, a, m in refunds)), f"traits-chie-{mode}: refund lines {refunds}"
        print(f"mod_hardmode_game: traits-chie-{mode} ({seed}, tier {tier}): {len(commands)} commands, {len(lines)} Follow-Through lines {lines[:3]}")
        return
    assert applied >= 1 or name == "yu" and tier == 1, f"traits-{name}-{mode}: the trait never applied in {len(commands)} commands: {stepped}"
    print(f"mod_hardmode_game: traits-{name}-{mode} ({seed}, tier {tier}): {len(commands)} commands, {len(hits)} hits, {applied} stepped {stepped}")


def tier_cost_ok(steps, tier, mode):
    want = max(YU_COST[tier - 1], CAP_COST if mode == "cap" else 0.0)
    return all(abs(step - want) < 1e-9 for step in steps)


def expected_factor(name, tier, cap):
    base = BASE_FACTOR[name][tier - 1]
    return round(min(base, cap), 4) if cap else base


def register(namespace, scenarios, seeds):
    for key, value in namespace.items():
        setattr(B, key, value)
    for name in CASES:
        scenarios[f"traits-{name}"] = trigger(name)
        seeds[f"traits-{name}"] = (CASES[name][1], TRAIT_SEED_LATE)
