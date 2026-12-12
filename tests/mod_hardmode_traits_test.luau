-- Headless check of mods/p4pc.hardmode's CHARACTER TRAITS Luau (the third chunk run by luau_script_runner, after
-- tests/mod_hardmode_fixture.luau with the "traits" argument and main.luau). It drives the mod the way the game does: the
-- synchronous execution observer (admitted, committed), the damage and cost stages in snapshot mode, and btlActionEndInit
-- (the end of an action, where primes are spent and armed). One line per fact for tests/mod_hardmode_traits_test.py.
-- Synthetic p4: not a gameplay witness (the PC witnesses in tests/mod_hardmode_game_test.py play it).
local F = FIXTURE
local save = F.save
local END = 0x001afa50 -- btlActionEndInit
local HAS_SKILL, MAX_HP = 0x00232730, 0x00231f80
local BATTLE = 0x76449C
local YU, YOSUKE, CHIE, YUKIKO, KANJI, TEDDIE, NAOTO = 1, 2, 3, 4, 6, 8, 7
local WIND, FIRE, LIGHT, DARK, ALMIGHTY, SLASH, STRIKE = 4, 1, 6, 7, 5, 19, 20
local DIA, AGI = 0xC0, 1

local function fmt(value: number?): string
    return if value == nil then "nil" else string.format("%.2f", value)
end
local damage = F.damageHandlers[60]
local cost = F.costHandlers[60]
if F.settings.character_traits ~= true then
    -- The setting off: no stage, no observer of its own, no page.
    emit("OFF " .. tostring(damage == nil) .. " " .. tostring(cost == nil) .. " " .. #F.executionHandlers .. " "
        .. tostring(F.details.traits == nil))
    return
end
emit("REGISTERED " .. tostring(damage ~= nil and cost ~= nil) .. " " .. #F.executionHandlers)
emit("BOOT " .. tostring(damage.enabled) .. " " .. tostring(cost.enabled))

local DATA = {[TEDDIE] = 0x3800, [YU] = 0x3100, [YOSUKE] = 0x3200, [CHIE] = 0x3300, [YUKIKO] = 0x3400, [KANJI] = 0x3600, [NAOTO] = 0x3700}
local function persona(id: number): any
    return {id = id, level = 30, exp = 0, skills = {}}
end
local function setTiers(yosuke: number, yukiko: number, kanji: number, naoto: number)
    F.partyPersonas = {Yosuke = persona(yosuke), Chie = persona(0xC2), Yukiko = persona(yukiko), Kanji = persona(kanji),
        Naoto = persona(naoto), Teddie = persona(0xCA)}
end
F.skills = {[AGI] = {element = "fire", kind = "magic"}, [DIA] = {element = "none", kind = "heal"},
    [2] = {element = "wind", kind = "magic"}, [0x20] = {element = "light", kind = "magic"}}
F.callFns[HAS_SKILL] = function(unit: number, skill: number): number return 0 end
F.callFns[MAX_HP] = function(unit: number): number return 200 end
F.memMap[BATTLE] = 0x9000
F.memMap[0x9000 + 0xDD4] = 0x9100
-- The window bosses' rows (the battle_start handler of the weakness rule reads them).
for _, id in {310, 311, 258, 259, 269, 304} do
    F.rows[id] = {affinities = {}}
end

-- A run adopted from START FROM THE NEXT LOADED SAVE; then a battle starts.
local function startBattle()
    F.fire("battle_start", {name = "battle_start"})
    F.fireExecution({kind = "battle_start", epoch = "1", battle_active = true, reason = 0})
end
save.load(nil, "reset")
save.load(nil, "load")
setTiers(0xC0, 0xC4, 0xC6, 0xCC)
startBattle()
emit("RUN " .. tostring(damage.enabled) .. " " .. tostring(cost.enabled))

local nextAction = 0x5000
local function event(kind: string, unit: number, action: number, base: boolean, command: number, skill: number): any
    return {kind = kind, epoch = "1", battle_active = true, reason = 0, execution = {token = "t" .. action, action_uid = "a",
        actor = {action = action, data = DATA[unit], uid = unit, id = unit, side = "party"}, command = command, skill = skill,
        committed = kind ~= "admitted", base_turn = base, pending_packets = 0, result_packets = 0, uncertainty = 0,
        direct_end = false, end_seen = false, sealed = false, base_boundary = false, outcome = "running"}}
end
local function ask(handler: any, hit: any): number?
    F.snapshot = true
    local value = handler.fn(hit)
    F.snapshot = false
    return value
end
local function hit(source: number, element: number?, origin: string, kind: string?): any
    return {source_side = "party", source_id = source, target_side = "enemy", target_id = 20, element = element, origin = origin,
        reflected = false, hit_kind = kind or "normal", resolved = true, skill = 1, stock = 100}
end
-- One action of a party member: opens it (a base turn unless `follow`), chooses the command, lets every hit through the
-- damage stage, closes it. Returns the stage's factors and what the stance panel was given at the action's end.
local function act(unit: number, command: number, skill: number, hits: {any}, follow: boolean?): (string, string)
    nextAction += 8
    local action = nextAction
    F.fireExecution(event("admitted", unit, action, not follow, 0, 0))
    F.fireExecution(event("committed", unit, action, not follow, command, skill))
    local factors = {}
    for _, one in hits do
        table.insert(factors, fmt(ask(damage, one)))
    end
    table.clear(F.banners)
    F.hookFns[END]({args = {action}})
    return table.concat(factors, " "), table.concat(F.banners, "|")
end
local function idle(unit: number, turns: number)
    for _ = 1, turns do
        act(unit, 4, 0, {})
    end
end
local function enemyHit(target: number, resolved: boolean?, reflected: boolean?)
    ask(damage, {source_side = "enemy", source_id = 20, target_side = "party", target_id = target, element = 0, origin = "skill",
        reflected = reflected == true, hit_kind = "normal", resolved = resolved ~= false, skill = 1, stock = 100})
end

-- YOSUKE: Crosswind Rhythm.
local f, b = act(YOSUKE, 2, 2, {hit(YOSUKE, WIND, "skill")})
emit("YOSUKE_WIND_FIRST " .. f .. " [" .. b .. "]")
f, b = act(YOSUKE, 1, 0, {hit(YOSUKE, STRIKE, "attack")})
emit("YOSUKE_PHYS_AFTER_WIND " .. f .. " [" .. b .. "]")
f, b = act(YOSUKE, 1, 0, {hit(YOSUKE, SLASH, "attack")})
emit("YOSUKE_PHYS_REPEAT " .. f .. " [" .. b .. "]")
f, b = act(YOSUKE, 2, 2, {hit(YOSUKE, WIND, "skill"), hit(YOSUKE, WIND, "skill")})
emit("YOSUKE_WIND_AFTER_PHYS " .. f .. " [" .. b .. "]")
f, b = act(YOSUKE, 2, 2, {hit(YOSUKE, SLASH, "skill")})
emit("YOSUKE_SLASH_SKILL " .. f .. " [" .. b .. "]")
emit("YOSUKE_CONTROLS " .. fmt(ask(damage, hit(CHIE, WIND, "skill"))) .. " " .. fmt(ask(damage, hit(YOSUKE, FIRE, "skill")))
    .. " " .. fmt(ask(damage, hit(YOSUKE, SLASH, "item"))) .. " " .. fmt(ask(damage, {source_side = "enemy", source_id = YOSUKE,
        target_side = "party", target_id = 1, element = SLASH, origin = "attack", reflected = false, hit_kind = "normal",
        resolved = true, skill = 1, stock = 100})))
-- The prime is for the next two of his own base turns; a One More turn is no base turn.
act(YOSUKE, 2, 2, {hit(YOSUKE, WIND, "skill")}) -- arms phys
act(YOSUKE, 4, 0, {}, true) -- follow-up turns do not age it
act(YOSUKE, 4, 0, {})
f = act(YOSUKE, 1, 0, {hit(YOSUKE, STRIKE, "attack")})
emit("YOSUKE_WINDOW_2 " .. f)
act(YOSUKE, 2, 2, {hit(YOSUKE, WIND, "skill")}) -- arms phys again
idle(YOSUKE, 2)
f = act(YOSUKE, 1, 0, {hit(YOSUKE, STRIKE, "attack")})
emit("YOSUKE_WINDOW_3 " .. f)
-- An estimate (resolved false) never arms or spends anything.
act(YOSUKE, 2, 2, {hit(YOSUKE, WIND, "skill")}) -- arms phys
local estimate = hit(YOSUKE, STRIKE, "attack")
estimate.resolved = false
emit("YOSUKE_ESTIMATE " .. fmt(ask(damage, estimate)) .. " " .. fmt(ask(damage, estimate)))
f = act(YOSUKE, 1, 0, {hit(YOSUKE, STRIKE, "attack")})
emit("YOSUKE_AFTER_ESTIMATE " .. f)

-- YUKIKO: Ember Grace (base tier here: Konohana Sakuya).
f, b = act(YUKIKO, 2, AGI, {hit(YUKIKO, FIRE, "skill")})
emit("YUKIKO_FIRE_UNPRIMED " .. f .. " [" .. b .. "]")
f, b = act(YUKIKO, 2, DIA, {})
emit("YUKIKO_HEAL " .. f .. " [" .. b .. "]")
emit("YUKIKO_COST_BASE " .. fmt(ask(cost, {skill = AGI, side = "party", unit = YUKIKO, resource = "sp", stock = 8})))
f, b = act(YUKIKO, 2, AGI, {hit(YUKIKO, FIRE, "skill"), hit(YUKIKO, FIRE, "skill")})
emit("YUKIKO_FIRE_PRIMED " .. f .. " [" .. b .. "]")
f, b = act(YUKIKO, 2, AGI, {hit(YUKIKO, FIRE, "skill")})
emit("YUKIKO_FIRE_SPENT " .. f .. " [" .. b .. "]")
act(YUKIKO, 2, DIA, {})
f = act(YUKIKO, 2, 2, {hit(YUKIKO, WIND, "skill")}) -- a non-Fire spell keeps the prime
local keep = act(YUKIKO, 2, AGI, {hit(YUKIKO, FIRE, "skill")})
emit("YUKIKO_KEEP " .. f .. " " .. keep)
act(YUKIKO, 2, DIA, {})
idle(YUKIKO, 3)
emit("YUKIKO_EXPIRED " .. (act(YUKIKO, 2, AGI, {hit(YUKIKO, FIRE, "skill")})))
emit("YUKIKO_CONTROLS " .. fmt(ask(damage, hit(CHIE, FIRE, "skill"))) .. " " .. fmt(ask(damage, hit(YUKIKO, FIRE, "item"))))

-- KANJI: Brawler's Grit (base tier: Take-Mikazuchi).
F.memMap[DATA[KANJI] + 8] = 200
f, b = act(KANJI, 1, 0, {hit(KANJI, STRIKE, "attack")})
emit("KANJI_UNPRIMED " .. f .. " [" .. b .. "]")
enemyHit(KANJI, false) -- an estimate does not count
enemyHit(KANJI, true, true) -- a reflected hit does not count
enemyHit(YOSUKE) -- another member does not count
f = act(KANJI, 1, 0, {hit(KANJI, STRIKE, "attack")})
emit("KANJI_NOT_HURT " .. f)
enemyHit(KANJI)
f, b = act(KANJI, 1, 0, {hit(KANJI, STRIKE, "attack"), hit(KANJI, STRIKE, "attack")})
emit("KANJI_PRIMED " .. f .. " [" .. b .. "]")
f = act(KANJI, 1, 0, {hit(KANJI, STRIKE, "attack")})
emit("KANJI_SPENT " .. f)
enemyHit(KANJI)
idle(KANJI, 1)
f = act(KANJI, 2, 9, {hit(KANJI, 3, "skill")})
emit("KANJI_SKILL_2_TURNS " .. f)
enemyHit(KANJI)
idle(KANJI, 2)
f = act(KANJI, 1, 0, {hit(KANJI, STRIKE, "attack")})
emit("KANJI_EXPIRED " .. f)
-- Hurt in his own party member's... only an enemy's hit primes him; low HP matters only once evolved.
F.memMap[DATA[KANJI] + 8] = 60 -- below half of 200
enemyHit(KANJI)
f = act(KANJI, 1, 0, {hit(KANJI, STRIKE, "attack")})
emit("KANJI_BASE_LOW " .. f)

-- NAOTO: Cross-Examination (base tier: Sukuna-Hikona).
f, b = act(NAOTO, 2, 0x20, {hit(NAOTO, LIGHT, "skill")})
emit("NAOTO_LIGHT_ARMS " .. f .. " [" .. b .. "]")
f = act(NAOTO, 2, 0x20, {hit(NAOTO, ALMIGHTY, "skill")})
emit("NAOTO_ALMIGHTY_KEEPS " .. f)
f, b = act(NAOTO, 2, 0x21, {hit(NAOTO, DARK, "skill"), hit(NAOTO, DARK, "skill")})
emit("NAOTO_DARK_PAYS " .. f .. " [" .. b .. "]")
f, b = act(NAOTO, 2, 0x20, {hit(NAOTO, LIGHT, "skill")})
emit("NAOTO_NO_REARM " .. f .. " [" .. b .. "]") -- the Dark that paid did not arm Light, so this Light is plain and arms Dark
f = act(NAOTO, 2, 0x21, {hit(NAOTO, DARK, "skill")})
emit("NAOTO_DARK_AGAIN " .. f)
act(NAOTO, 2, 0x21, {hit(NAOTO, DARK, "skill")}) -- arms Light
f = act(NAOTO, 2, 0x20, {hit(NAOTO, LIGHT, "skill", "weak")})
emit("NAOTO_LIGHT_PAYS " .. f)
act(NAOTO, 2, 0x20, {hit(NAOTO, LIGHT, "skill")}) -- arms Dark
f = act(NAOTO, 2, 0x20, {hit(NAOTO, LIGHT, "skill")}, true)
emit("NAOTO_FOLLOW_UP " .. f .. " (a One More turn: no ageing)")
act(NAOTO, 4, 0, {}, true)
idle(NAOTO, 1)
emit("NAOTO_WINDOW_2 " .. act(NAOTO, 2, 0x21, {hit(NAOTO, DARK, "skill")}))
act(NAOTO, 2, 0x20, {hit(NAOTO, LIGHT, "skill")}) -- arms Dark
idle(NAOTO, 2)
emit("NAOTO_WINDOW_3 " .. act(NAOTO, 2, 0x21, {hit(NAOTO, DARK, "skill")}))
startBattle()
f, b = act(NAOTO, 2, 0x20, {hit(NAOTO, LIGHT, "skill", "other")})
emit("NAOTO_OTHER_NO_ARM " .. f .. " [" .. b .. "] " .. act(NAOTO, 2, 0x21, {hit(NAOTO, DARK, "skill")}))
startBattle()
local reflected = hit(NAOTO, LIGHT, "skill")
reflected.reflected = true
f, b = act(NAOTO, 2, 0x20, {reflected})
emit("NAOTO_REFLECTED_NO_ARM " .. f .. " [" .. b .. "] " .. act(NAOTO, 2, 0x21, {hit(NAOTO, DARK, "skill")}))
emit("NAOTO_CONTROLS " .. fmt(ask(damage, hit(CHIE, LIGHT, "skill"))) .. " " .. fmt(ask(damage, {source_side = "enemy",
    source_id = NAOTO, target_side = "party", target_id = 1, element = LIGHT, origin = "skill", reflected = false,
    hit_kind = "normal", resolved = true, skill = 1, stock = 100})))

-- YU: Wild Resonance (base tier: the compendium holds 50 of the Personas).
local COMPENDIUM = 0x007981CC
local function register(count: number)
    for id = 1, 0xBF do
        F.memMap[COMPENDIUM + id * 0x30] = if id <= count then 1 else 0
    end
end
local function lead(id: number)
    F.stock = {{persona = 57, lead = id == 57, level = 30}, {persona = 60, lead = id == 60, level = 20}}
    F.fire("frame_start", {name = "frame_start"})
end
local function yuCost(resource: string, persona: number?): string
    return fmt(ask(cost, {skill = AGI, side = "party", unit = YU, resource = resource, stock = 10, persona = persona}))
end
register(50)
lead(57)
startBattle()
nextAction += 8
local yuAction = nextAction
F.fireExecution(event("admitted", YU, yuAction, true, 0, 0))
emit("YU_NO_SWITCH " .. yuCost("sp", 57) .. " " .. yuCost("hp", 57))
lead(60)
emit("YU_SWITCHED " .. yuCost("sp", 60) .. " " .. yuCost("hp", 60) .. " row_of_the_other_persona=" .. yuCost("sp", 57)
    .. " no_persona=" .. yuCost("sp", nil) .. " enemy=" .. fmt(ask(cost, {skill = AGI, side = "enemy", unit = YU, resource = "sp", stock = 10, persona = 60}))
    .. " yosuke=" .. fmt(ask(cost, {skill = AGI, side = "party", unit = YOSUKE, resource = "sp", stock = 10, persona = 60})))
emit("YU_DAMAGE_BASE " .. fmt(ask(damage, hit(YU, FIRE, "skill"))))
lead(57)
emit("YU_BACK " .. yuCost("sp", 57))
lead(60)
F.fireExecution(event("committed", YU, yuAction, true, 2, AGI))
F.banners = {}
F.hookFns[END]({args = {yuAction}})
emit("YU_SPENT " .. yuCost("sp", 60) .. " [" .. table.concat(F.banners, "|") .. "]")
-- A new turn starts from the Persona he holds; a switch back and forth does not pay (the lead must differ at the cast).
nextAction += 8
F.fireExecution(event("admitted", YU, nextAction, true, 0, 0))
emit("YU_NEXT_TURN " .. yuCost("sp", 60))
lead(57)
emit("YU_SWITCH_AGAIN " .. yuCost("sp", 57))
F.fireExecution(event("committed", YU, nextAction, true, 1, 0)) -- an attack: the turn ends, nothing is spent but nothing carries over
F.hookFns[END]({args = {nextAction}})
emit("YU_AFTER_ATTACK " .. yuCost("sp", 57))
-- Evolved (the compendium holds 96 or more).
register(96)
startBattle()
lead(57)
nextAction += 8
local evolvedAction = nextAction
F.fireExecution(event("admitted", YU, evolvedAction, true, 0, 0))
lead(60)
emit("YU_EVOLVED " .. yuCost("sp", 60) .. " " .. yuCost("hp", 60) .. " damage=" .. fmt(ask(damage, hit(YU, FIRE, "skill")))
    .. " attack=" .. fmt(ask(damage, hit(YU, SLASH, "attack"))) .. " item=" .. fmt(ask(damage, hit(YU, FIRE, "item")))
    .. " yosuke=" .. fmt(ask(damage, hit(YOSUKE, FIRE, "skill"))))
F.fireExecution(event("committed", YU, evolvedAction, true, 2, AGI))
F.hookFns[END]({args = {evolvedAction}})
emit("YU_EVOLVED_SPENT " .. yuCost("sp", 60) .. " damage=" .. fmt(ask(damage, hit(YU, FIRE, "skill"))))
register(95)
startBattle()
emit("YU_TIER_95 " .. tostring(F.logs[#F.logs]:find("yu=1 compendium=95", 1, true) ~= nil))
register(96)
startBattle()
emit("YU_TIER_96 " .. tostring(F.logs[#F.logs]:find("yu=2 compendium=96", 1, true) ~= nil))

-- CHIE: Follow-Through (base tier: Tomoe). Her HP goes back through the game's own datCalcAddHp (clamped to 0..max HP).
local ADD_HP, SET_AGE = 0x002325A0, 0x00233490
F.seams[ADD_HP], F.seams[SET_AGE] = "ipi", "vpBb"
F.callFns[ADD_HP] = function(unit: number, delta: number): number
    local value = math.max(0, math.min(200, (F.memMap[unit + 8] or 0) + delta))
    F.memMap[unit + 8] = value
    return value
end
setTiers(0xC0, 0xC4, 0xC6, 0xCC)
startBattle()
local function chie(hits: {any}, follow: boolean?, hp: number?, status: number?): (string, string, number)
    F.memMap[DATA[CHIE] + 8] = hp or 100
    F.memMap[DATA[CHIE] + 0xC] = status or 0
    local factors, banner = act(CHIE, 1, 0, hits, follow)
    return factors, banner, F.memMap[DATA[CHIE] + 8]
end
local function crit(kind: string?, status: number?): any
    local one = hit(CHIE, STRIKE, "attack", kind)
    one.target_status = status or 0
    return one
end
F.callFns[MAX_HP] = function(unit: number): number return 200 end
local f, b, hp = chie({crit("critical")})
emit("CHIE_CRIT " .. f .. " [" .. b .. "] hp=" .. hp)
f, b, hp = chie({crit("normal")})
emit("CHIE_PLAIN " .. f .. " [" .. b .. "] hp=" .. hp)
f, b, hp = chie({crit("normal", 0x100000)})
emit("CHIE_DOWN " .. f .. " [" .. b .. "] hp=" .. hp)
f, b, hp = chie({crit("weak", 0x100000), crit("critical")})
emit("CHIE_TWO_HITS " .. f .. " [" .. b .. "] hp=" .. hp)
f, b, hp = chie({crit("critical")}, true)
emit("CHIE_ONCE_PER_TURN " .. f .. " [" .. b .. "] hp=" .. hp) -- the follow-up of the turn that already had its refund
f, b, hp = chie({crit("critical")})
emit("CHIE_NEXT_TURN " .. f .. " [" .. b .. "] hp=" .. hp)
f, b, hp = chie({crit("critical")}, false, 195)
emit("CHIE_CLAMP " .. f .. " [" .. b .. "] hp=" .. hp)
f, b, hp = chie({crit("critical")}, false, 0)
emit("CHIE_DOWNED_SELF " .. f .. " [" .. b .. "] hp=" .. hp)
f, b, hp = chie({crit("critical")}, false, 100, 0x80000)
emit("CHIE_KO_SELF " .. f .. " [" .. b .. "] hp=" .. hp)
f, b, hp = chie({crit("other", 0x100000)})
emit("CHIE_OTHER " .. f .. " [" .. b .. "] hp=" .. hp)
local reflected = crit("critical")
reflected.reflected = true
f, b, hp = chie({reflected})
emit("CHIE_REFLECTED " .. f .. " [" .. b .. "] hp=" .. hp)
local estimate = crit("critical")
estimate.resolved = false
f, b, hp = chie({estimate})
emit("CHIE_ESTIMATE " .. f .. " [" .. b .. "] hp=" .. hp)
F.memMap[DATA[YOSUKE] + 8] = 100
act(YOSUKE, 1, 0, {hit(YOSUKE, STRIKE, "attack", "critical")})
emit("CHIE_ONLY_HER " .. F.memMap[DATA[YOSUKE] + 8])
setTiers(0xC0, 0xC4, 0xC6, 0xCC)
F.partyPersonas.Chie = persona(0xD0) -- Golden's third form
startBattle()
f, b, hp = chie({crit("critical")})
emit("CHIE_EVOLVED " .. f .. " [" .. b .. "] hp=" .. hp)
f, b, hp = chie({crit("normal")}, true)
emit("CHIE_EVOLVED_FOLLOW_UP " .. f .. " [" .. b .. "] hp=" .. hp)
f = act(CHIE, 1, 0, {crit("normal")})
emit("CHIE_EVOLVED_BASE_TURN " .. f)
setTiers(0xCF, 0xD1, 0xD2, 0xCD)
startBattle()

-- TEDDIE: Showstopper. A DatUnit holds its active-buff bits at +0x14 and the buff ages, one nibble each, from +0x24.
local ADVANCE = 0x00235110
local ENEMY = 0x4000
F.battleUnits = {party = {{id = YU, data = DATA[YU]}, {id = TEDDIE, data = DATA[TEDDIE]}, {id = YOSUKE, data = DATA[YOSUKE]}},
    enemies = {{id = 138, data = ENEMY}}}
local function setBuff(data: number, index: number, age: number?)
    local flags = F.memMap[data + 0x14] or 0
    local at = data + 0x24 + index // 2
    local byte = F.memMap[at] or 0
    local nibble = age or 0
    if age == nil then
        flags = bit32.band(flags, bit32.bnot(bit32.lshift(1, index)))
    else
        flags = bit32.bor(flags, bit32.lshift(1, index))
    end
    F.memMap[data + 0x14] = flags
    F.memMap[at] = if index % 2 == 1 then bit32.bor(bit32.band(byte, 0x0F), bit32.lshift(nibble, 4)) else bit32.bor(bit32.band(byte, 0xF0), nibble)
end
local function ageOf(data: number, index: number): number
    local byte = F.memMap[data + 0x24 + index // 2] or 0
    return if index % 2 == 1 then bit32.rshift(byte, 4) else bit32.band(byte, 15)
end
-- The game's own advance: one more on every active buff, then the mod's hook.
local function advance(data: number)
    for index = 0, 15 do
        if bit32.band(F.memMap[data + 0x14] or 0, bit32.lshift(1, index)) ~= 0 then
            setBuff(data, index, math.min(15, ageOf(data, index) + 1))
        end
    end
    F.hookFns[ADVANCE]({args = {data}})
end
F.callFns[SET_AGE] = function(data: number, index: number, age: number): number
    setBuff(data, index, age)
    return 0
end
local function cast(unit: number, skill: number, effect: () -> ()): string
    nextAction += 8
    F.fireExecution(event("admitted", unit, nextAction, true, 0, 0))
    F.fireExecution(event("committed", unit, nextAction, true, 2, skill))
    effect()
    F.banners = {}
    F.hookFns[END]({args = {nextAction}})
    return table.concat(F.banners, "|")
end
F.skills[0xDB] = {element = "none", kind = "support"}
setTiers(0xC0, 0xC4, 0xC6, 0xCC)
startBattle()
setBuff(DATA[YU], 5, 2) -- an older buff of Yu's
local banner = cast(TEDDIE, 0xDB, function() -- Matarukaja on Yu and Yosuke
    setBuff(DATA[YU], 6, 0)
    setBuff(DATA[YOSUKE], 6, 0)
end)
emit("TEDDIE_CAST [" .. banner .. "] " .. F.logs[#F.logs - 1]:match("HARDMODE_TRAIT teddie applied buffs=%d+ skill=%d+"))
advance(DATA[YU])
emit("TEDDIE_FIRST_ADVANCE yu_new=" .. ageOf(DATA[YU], 6) .. " yu_old=" .. ageOf(DATA[YU], 5) .. " yosuke_untouched=" .. ageOf(DATA[YOSUKE], 6))
advance(DATA[YU])
emit("TEDDIE_SECOND_ADVANCE yu_new=" .. ageOf(DATA[YU], 6) .. " yu_old=" .. ageOf(DATA[YU], 5))
advance(DATA[YOSUKE])
emit("TEDDIE_OTHER_UNIT " .. ageOf(DATA[YOSUKE], 6))
for _ = 1, 2 do advance(DATA[YOSUKE]) end
emit("TEDDIE_EXPIRY_AGE " .. ageOf(DATA[YOSUKE], 6) .. " (3 plus 1 turns: the game ends it when the age reaches 3, one advance later than a plain buff)")
-- Controls: another caster's buff, Teddie's non-buff skill and a Dekaja are not extended.
setBuff(DATA[YU], 9, nil)
banner = cast(YOSUKE, 0xDA, function() setBuff(DATA[YU], 9, 0) end)
advance(DATA[YU])
emit("TEDDIE_CONTROL_OTHER_CASTER [" .. banner .. "] age=" .. ageOf(DATA[YU], 9))
banner = cast(TEDDIE, 0xC0, function() setBuff(DATA[YU], 10, 0) end)
advance(DATA[YU])
emit("TEDDIE_CONTROL_NOT_A_BUFF [" .. banner .. "] age=" .. ageOf(DATA[YU], 10))
-- A debuff on an enemy (Rakunda), and a buff cleared before its first advance.
F.skills[0xD7] = {element = "none", kind = "support"}
banner = cast(TEDDIE, 0xD7, function() setBuff(ENEMY, 7, 0) end)
advance(ENEMY)
emit("TEDDIE_DEBUFF [" .. banner .. "] age=" .. ageOf(ENEMY, 7))
banner = cast(TEDDIE, 0xDA, function() setBuff(DATA[YU], 12, 0) end)
setBuff(DATA[YU], 12, nil) -- Dekaja before any advance
advance(DATA[YU])
setBuff(DATA[YU], 12, 0) -- someone else's buff on the same stat later
advance(DATA[YU])
emit("TEDDIE_CLEARED_FLAG_DROPPED [" .. banner .. "] age=" .. ageOf(DATA[YU], 12))
-- An age already above zero before the cast (a recast of an old buff resets it to 0 and is extended; one that was 0 is not).
setBuff(DATA[YU], 13, 2)
banner = cast(TEDDIE, 0xDA, function() setBuff(DATA[YU], 13, 0) end)
advance(DATA[YU])
emit("TEDDIE_RECAST [" .. banner .. "] age=" .. ageOf(DATA[YU], 13))
-- Costs (evolved only).
local function teddieCost(skill: number, resource: string): string
    return fmt(ask(cost, {skill = skill, side = "party", unit = TEDDIE, resource = resource, stock = 10, persona = 0xCA}))
end
emit("TEDDIE_COST_BASE " .. teddieCost(0xDB, "sp"))
F.partyPersonas.Teddie = persona(0xCB)
startBattle()
emit("TEDDIE_COST_EVOLVED " .. teddieCost(0xDB, "sp") .. " " .. teddieCost(0xD7, "sp") .. " dekaja=" .. teddieCost(0xE0, "sp")
    .. " zio=" .. teddieCost(0x28, "sp") .. " hp=" .. teddieCost(0xDB, "hp")
    .. " yosuke=" .. fmt(ask(cost, {skill = 0xDB, side = "party", unit = YOSUKE, resource = "sp", stock = 10, persona = 0xC0})))
setTiers(0xC0, 0xC4, 0xC6, 0xCC)
F.battleUnits = nil

-- The same element again refreshes nothing: the window still ends two base turns after the first hit.
startBattle()
act(NAOTO, 2, 0x20, {hit(NAOTO, LIGHT, "skill")}) -- arms Dark
act(NAOTO, 4, 0, {})
f, b = act(NAOTO, 2, 0x20, {hit(NAOTO, LIGHT, "skill")})
emit("NAOTO_LIGHT_AGAIN " .. f .. " [" .. b .. "] " .. act(NAOTO, 2, 0x21, {hit(NAOTO, DARK, "skill")}))

-- Evolved tiers (Second forms; Golden's third forms keep tier 2): read at the battle's start.
setTiers(0xCF, 0xD1, 0xD2, 0xCD)
startBattle()
act(YOSUKE, 2, 2, {hit(YOSUKE, WIND, "skill")})
emit("EVOLVED_YOSUKE " .. act(YOSUKE, 1, 0, {hit(YOSUKE, STRIKE, "attack")}))
act(YUKIKO, 2, DIA, {})
emit("EVOLVED_YUKIKO_COST " .. fmt(ask(cost, {skill = AGI, side = "party", unit = YUKIKO, resource = "sp", stock = 8})) .. " "
    .. fmt(ask(cost, {skill = AGI, side = "party", unit = YUKIKO, resource = "hp", stock = 8})) .. " "
    .. fmt(ask(cost, {skill = 2, side = "party", unit = YUKIKO, resource = "sp", stock = 8})) .. " "
    .. fmt(ask(cost, {skill = AGI, side = "party", unit = CHIE, resource = "sp", stock = 8})) .. " "
    .. fmt(ask(cost, {skill = AGI, side = "enemy", unit = YUKIKO, resource = "sp", stock = 8})))
emit("EVOLVED_YUKIKO " .. act(YUKIKO, 2, AGI, {hit(YUKIKO, FIRE, "skill")}))
emit("EVOLVED_YUKIKO_COST_SPENT " .. fmt(ask(cost, {skill = AGI, side = "party", unit = YUKIKO, resource = "sp", stock = 8})))
F.memMap[DATA[KANJI] + 8] = 150
enemyHit(KANJI)
emit("EVOLVED_KANJI " .. act(KANJI, 1, 0, {hit(KANJI, STRIKE, "attack")}))
F.memMap[DATA[KANJI] + 8] = 99
enemyHit(KANJI)
emit("EVOLVED_KANJI_LOW " .. act(KANJI, 1, 0, {hit(KANJI, STRIKE, "attack")}))
F.memMap[DATA[KANJI] + 8] = 100
enemyHit(KANJI)
emit("EVOLVED_KANJI_HALF " .. act(KANJI, 1, 0, {hit(KANJI, STRIKE, "attack")}))
act(NAOTO, 2, 0x20, {hit(NAOTO, LIGHT, "skill")})
emit("EVOLVED_NAOTO " .. act(NAOTO, 2, 0x21, {hit(NAOTO, DARK, "skill")}))

-- A new battle forgets every prime; a battle's end too.
act(YOSUKE, 2, 2, {hit(YOSUKE, WIND, "skill")})
startBattle()
emit("RESET_BATTLE " .. act(YOSUKE, 1, 0, {hit(YOSUKE, STRIKE, "attack")}))
act(YOSUKE, 2, 2, {hit(YOSUKE, WIND, "skill")})
F.fire("battle_end", {name = "battle_end"})
emit("RESET_END " .. act(YOSUKE, 1, 0, {hit(YOSUKE, STRIKE, "attack")}))

-- The caps (the .py runs this with damage_cap 1.10, cost_floor 0.90 and arms_master_floor 0.45): one shared stage.
if F.variant == "cap" then
    startBattle()
    act(YOSUKE, 2, 2, {hit(YOSUKE, WIND, "skill")})
    emit("CAP_DAMAGE " .. act(YOSUKE, 1, 0, {hit(YOSUKE, STRIKE, "attack")}))
    act(YUKIKO, 2, DIA, {})
    emit("CAP_COST " .. fmt(ask(cost, {skill = AGI, side = "party", unit = YUKIKO, resource = "sp", stock = 8})))
    F.callFns[HAS_SKILL] = function(unit: number, skill: number): number return if skill == 0x20A then 1 else 0 end
    startBattle()
    act(YUKIKO, 2, DIA, {})
    emit("CAP_SPELL_MASTER " .. fmt(ask(cost, {skill = AGI, side = "party", unit = YUKIKO, resource = "sp", stock = 4})) .. " "
        .. fmt(ask(cost, {skill = AGI, side = "party", unit = YUKIKO, resource = "hp", stock = 4})))
end

-- A build whose memory policy refuses the HP or buff-age store: reported once, the trait stays off, the mod does not fail.
setTiers(0xC0, 0xC4, 0xC6, 0xCC)
startBattle()
local acceptAdd, acceptAge = F.callFns[ADD_HP], F.callFns[SET_AGE]
F.callFns[ADD_HP] = function(): number error("the game refused the call") end
F.callFns[SET_AGE] = function(): number error("the game refused the call") end
local logsBefore = #F.logs
f, b, hp = chie({crit("critical")})
emit("REFUSED_CHIE " .. f .. " [" .. b .. "] hp=" .. hp .. " lines=" .. #F.logs - logsBefore .. " "
    .. tostring(F.logs[#F.logs]:find("HARDMODE_TRAIT chie refund refused: ", 1, true) ~= nil))
logsBefore = #F.logs
f, b, hp = chie({crit("critical")})
emit("REFUSED_CHIE_AGAIN [" .. b .. "] hp=" .. hp .. " lines=" .. #F.logs - logsBefore)
F.battleUnits = {party = {{id = YU, data = DATA[YU]}, {id = TEDDIE, data = DATA[TEDDIE]}}, enemies = {}}
setBuff(DATA[YU], 3, nil)
F.partyPersonas.Teddie = persona(0xCA)
startBattle()
banner = cast(TEDDIE, 0xDB, function() setBuff(DATA[YU], 3, 0) end)
logsBefore = #F.logs
advance(DATA[YU])
emit("REFUSED_TEDDIE age=" .. ageOf(DATA[YU], 3) .. " lines=" .. #F.logs - logsBefore .. " "
    .. tostring(F.logs[#F.logs]:find("teddie buff age call refused: ", 1, true) ~= nil))
F.callFns[ADD_HP], F.callFns[SET_AGE] = acceptAdd, acceptAge
F.battleUnits = nil

-- Gear and traits share the stages: the gear's own factors are unchanged beside them.
if F.settings.character_gear == true then
    F.equipment[11] = 1707 -- Yu's Traveller's Coat
    emit("GEAR_COAT " .. fmt(ask(cost, {skill = AGI, side = "party", unit = 1, resource = "sp", stock = 12})) .. " "
        .. fmt(ask(cost, {skill = AGI, side = "party", unit = 1, resource = "hp", stock = 12})))
    F.equipment[10] = 1709 -- Spirit-Caller: Yu's magic x1.10
    emit("GEAR_SPIRIT " .. fmt(ask(damage, hit(1, FIRE, "skill"))))
    -- One pool: Yu evolved after a switch (x0.75 SP/HP, x1.10 damage) with the Coat (x0.85 SP) and Spirit-Caller (x1.10).
    register(96)
    lead(57)
    startBattle()
    nextAction += 8
    F.fireExecution(event("admitted", YU, nextAction, true, 0, 0))
    lead(60)
    emit("GEAR_YU_EVOLVED " .. yuCost("sp", 60) .. " " .. yuCost("hp", 60) .. " " .. fmt(ask(damage, hit(1, FIRE, "skill"))))
    F.equipment = {}
end

-- The readout.
local detail = F.details.traits
emit("PAGE " .. tostring(detail ~= nil and detail.title == "CHARACTER TRAITS"))
local text: string = detail.detail()
emit("PAGE_TEXT " .. tostring(string.find(text, "Gale Cadence (evolved)", 1, true) ~= nil) .. " "
    .. tostring(string.find(text, "NAOTO - Final Verdict (evolved)", 1, true) ~= nil) .. " "
    .. tostring(string.find(text, "YUKIKO - Phoenix Grace (evolved)", 1, true) ~= nil) .. " "
    .. tostring(string.find(text, "KANJI - Unbreakable Grit (evolved)", 1, true) ~= nil))
F.partyPersonas = {}
text = detail.detail()
emit("PAGE_NOT_JOINED " .. tostring(string.find(text, "YOSUKE - Crosswind Rhythm (not joined)", 1, true) ~= nil))

-- Reset: the run ends, the stages go dark.
save.load(nil, "reset")
emit("END " .. tostring(damage.enabled) .. " " .. tostring(cost.enabled))
f = act(YOSUKE, 1, 0, {hit(YOSUKE, STRIKE, "attack")})
emit("END_INERT " .. f)
