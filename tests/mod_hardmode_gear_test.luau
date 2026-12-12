-- Headless check of mods/p4pc.hardmode's CHARACTER GEAR Luau (the third chunk run by luau_script_runner, after
-- tests/mod_hardmode_fixture.luau with the "gear" argument and main.luau). Emits one line per fact for
-- tests/mod_hardmode_gear_test.py. Synthetic p4: not a gameplay witness (tests/mod_hardmode_gear_game_test.py plays it).
local F = FIXTURE
local save = F.save
local function sorted(set: {[string]: boolean}): string
    local keys = {}
    for key in set do table.insert(keys, key) end
    table.sort(keys)
    return table.concat(keys, ",")
end

local cost = F.costHandlers[60]
local damage = F.damageHandlers[60]
emit("REGISTERED " .. tostring(cost ~= nil and damage ~= nil))
emit("BOOT " .. tostring(cost.enabled) .. " " .. tostring(damage.enabled) .. " [" .. sorted(F.grants) .. "]")

-- A run is adopted from START FROM THE NEXT LOADED SAVE (the fixture's setting).
save.load(nil, "reset")
save.load(nil, "load")
emit("RUN " .. tostring(cost.enabled) .. " " .. tostring(damage.enabled))
emit("GRANTS " .. sorted(F.grants))
local granted = #F.grantLog
-- Another load: the reset takes every grant back, the run is armed again and grants them again.
F.settings.adopt_on_load = true
save.load(nil, "reset")
save.load(nil, "load")
emit("REGRANT " .. #F.grantLog - granted .. " " .. tostring(cost.enabled))

local function ask(handler: any, hit: any): string
    F.snapshot = true
    local value = handler.fn(hit)
    F.snapshot = false
    return if value == nil then "nil" else string.format("%.2f", value)
end
local function costOf(unit: number, resource: string): any
    return {skill = 10, side = "party", unit = unit, resource = resource, stock = 12}
end
local function hit(source: number, element: number?, origin: string, side: string?, kind: string?): any
    return {source_side = side or "party", source_id = source, element = element, origin = origin, reflected = false,
        hit_kind = kind or "normal", resolved = true, skill = 1, stock = 100}
end

-- Yu's Traveller's Coat (armour slot 1).
F.equipment = {}
emit("COAT_OFF " .. ask(cost, costOf(1, "sp")))
F.equipment[11] = 1707
emit("COAT_ON " .. ask(cost, costOf(1, "sp")) .. " " .. ask(cost, costOf(1, "hp")) .. " " .. ask(cost, costOf(2, "sp"))
    .. " " .. ask(cost, {skill = 10, side = "enemy", unit = 1, resource = "sp", stock = 12}))
-- Naoto's Judge's Vestment (armour slot 1): her Light and Dark skills (Hama 61 light, Mudo 72 dark; skill 10 is fire).
local function naotoCost(skill: number, resource: string): any
    return {skill = skill, side = "party", unit = 7, resource = resource, stock = 12}
end
emit("VESTMENT_OFF " .. ask(cost, naotoCost(61, "sp")))
F.equipment[71] = 1730
emit("VESTMENT_ON " .. ask(cost, naotoCost(61, "sp")) .. " " .. ask(cost, naotoCost(72, "sp")) .. " " .. ask(cost, naotoCost(10, "sp"))
    .. " " .. ask(cost, naotoCost(61, "hp")) .. " " .. ask(cost, costOf(1, "sp")))
-- Arbiter Revolver (Naoto's weapon slot 0): her Light and Dark hits on a weakness.
emit("ARBITER_OFF " .. ask(damage, hit(7, 6, "skill", nil, "weak")))
F.equipment[70] = 1732
emit("ARBITER_ON " .. ask(damage, hit(7, 6, "skill", nil, "weak")) .. " " .. ask(damage, hit(7, 7, "skill", nil, "weak")) .. " "
    .. ask(damage, hit(7, 6, "skill", nil, "normal")) .. " " .. ask(damage, hit(7, 1, "skill", nil, "weak")) .. " "
    .. ask(damage, hit(7, 6, "item", nil, "weak")) .. " " .. ask(damage, hit(1, 6, "skill", nil, "weak")))
F.equipment[70] = 0
F.equipment[71] = 0
-- Spirit-Caller (Yu's weapon slot 0): his magic.
emit("SPIRIT_OFF " .. ask(damage, hit(1, 2, "skill")))
F.equipment[10] = 1709
emit("SPIRIT_ON " .. ask(damage, hit(1, 2, "skill")) .. " " .. ask(damage, hit(1, 5, "skill")) .. " "
    .. ask(damage, hit(1, 6, "skill")) .. " " .. ask(damage, hit(1, 19, "skill")) .. " " .. ask(damage, hit(1, 2, "item"))
    .. " " .. ask(damage, hit(1, 2, "attack")) .. " " .. ask(damage, hit(2, 2, "skill")))
-- Chie's Frostbite Boots: Strike Amp only while FREEZE, SHOCK AND BURN is off (this run took it from the settings).
F.equipment[30] = 1717
local function frostbite(): string
    return (if F.statusGate then "FREEZE_ON " else "FREEZE_OFF ") .. ask(damage, hit(3, 20, "attack")) .. " "
        .. ask(damage, hit(3, 20, "skill")) .. " " .. ask(damage, hit(3, 21, "attack")) .. " "
        .. ask(damage, hit(3, 20, "item")) .. " " .. ask(damage, hit(4, 20, "attack"))
end
emit("FROSTBITE " .. frostbite())
F.settings.freeze_shock = false
F.settings.adopt_on_load = true
save.load(nil, "reset")
save.load(nil, "load")
emit("FROSTBITE " .. frostbite())
-- Dragontail Boots: Apt Pupil (a grant), or, when Chie already has it, her critical hits' damage.
F.equipment[30] = 1716
emit("DRAGONTAIL " .. ask(damage, hit(3, 20, "attack", nil, "critical")) .. " " .. ask(damage, hit(3, 20, "attack"))
    .. " " .. ask(damage, hit(2, 19, "attack", nil, "critical")))
F.equipment[30] = 0
emit("FROSTBITE_UNEQUIPPED " .. ask(damage, hit(3, 20, "attack")))

-- Reset: the run ends, the modifiers go dark and every grant is taken back.
save.load(nil, "reset")
emit("RESET " .. tostring(cost.enabled) .. " " .. tostring(damage.enabled) .. " [" .. sorted(F.grants) .. "]")
