-- Headless check of mods/p4pc.hardmode's ENEMY LIGHT AND DARK Luau (the third chunk run by luau_script_runner, after
-- tests/mod_hardmode_fixture.luau with the "enemyld" argument and main.luau). One line per fact for
-- tests/mod_hardmode_enemyld_test.py. Synthetic p4: not a gameplay witness (tests/mod_hardmode_game_test.py `enemyld` plays it).
local F = FIXTURE
local save = F.save
local HOOK = 0x001de640
local ENCOUNTERS = 0x764504

local calls: {string} = {}
local substituteOk = true
(p4 :: any).battle.substitute = function(action: number, skill: number): (boolean, string?)
    table.insert(calls, string.format("%x>%d", action, skill))
    if substituteOk then return true end
    return false, "refused"
end

-- the hook this mod registers first on 0x001de640 (before the boss turn hook, which the other tests take as the last one)
local sub = F.hooksAt[HOOK][1]
emit("REGISTERED " .. tostring(#F.hooksAt[HOOK] == 2 and sub ~= nil) .. " " .. tostring(sub.enabled))
save.load(nil, "reset")
save.load(nil, "load")
emit("RUN " .. tostring(sub.enabled))

-- One enemy action: BtlAction at A (+0x30 its actor, +0x28 the One More counter), actor +0xA2 = 1 (enemy), +0xA64 its DatUnit
-- (+2 the enemy ID).
local function setup(action: number, unit: number, enemy: number)
    F.memMap[action + 0x30] = action + 0x100
    F.memMap[action + 0x100 + 0xA2] = 1
    F.memMap[action + 0x100 + 0xA64] = unit
    F.memMap[unit + 2] = enemy
end
local function pick(action: number, native: number, extra: boolean?): string
    F.memMap[action + 0x28] = if extra then 1 else 0
    table.clear(calls)
    sub.fn({args = {action, 0, native}})
    return if #calls == 0 then "-" else calls[1]
end
local function seq(action: number, native: number, count: number): string
    local out = {}
    for _ = 1, count do table.insert(out, pick(action, native)) end
    return table.concat(out, " ")
end

-- A fresh ordinary fight (encounter 99: no boss bit).
F.memMap[ENCOUNTERS] = 0x3000
F.memMap[0x3000 + 99 * 0x18] = 0
F.memMap[0x3000 + 811 * 0x18] = 0x02
F.hookFns[0x00231630]({args = {99}})
setup(0x5000, 0x6000, 46) -- Venus Eagle
setup(0x5200, 0x6200, 180) -- Phantom Lord
setup(0x5400, 0x6400, 182) -- Phantom Hero
-- The first pick of a unit stays the instant kill; the second, fourth ... become the all-target damage of the same element.
emit("HAMA " .. seq(0x5000, 0x3D, 4))
-- Counters are per unit: another unit starts at its own first pick.
emit("MUDOON " .. seq(0x5200, 0x49, 4))
emit("PHANTOM_HERO " .. seq(0x5400, 0x40, 2) .. " " .. seq(0x5400, 0x4B, 2) .. " " .. seq(0x5400, 0x3E, 2))
-- A pick on a One More is neither counted nor changed.
setup(0x5600, 0x6600, 223)
emit("EXTRA " .. pick(0x5600, 0x3E, true) .. " " .. pick(0x5600, 0x3E) .. " " .. pick(0x5600, 0x3E, true) .. " " .. pick(0x5600, 0x3E))
-- Other skills never change; neither does a refused substitution (the pick is still counted).
emit("OTHER " .. pick(0x5000, 0x02) .. " " .. pick(0x5000, 0x05))
substituteOk = false
emit("REFUSED " .. seq(0x5000, 0x3D, 2))
substituteOk = true
-- The table's tiers.
local tiers = {}
for _, native in {0x3D, 0x3E, 0x3F, 0x40, 0x48, 0x49, 0x4A, 0x4B} do
    local unit = 0x7000 + native * 0x10
    setup(0x8000 + native * 0x10, unit, 66)
    pick(0x8000 + native * 0x10, native)
    table.insert(tiers, string.format("%x=%s", native, (pick(0x8000 + native * 0x10, native):gsub("^%x+>", ""))))
end
emit("TIERS " .. table.concat(tiers, ","))
-- A boss fight (encounter 811): nothing changes, even for an enemy that would count.
F.hookFns[0x00231630]({args = {811}})
emit("BOSS " .. seq(0x5000, 0x3D, 3))
-- Back to an ordinary fight: counters restart.
F.hookFns[0x00231630]({args = {99}})
emit("RESTART " .. seq(0x5000, 0x3D, 2))
-- A non-enemy actor (party member) is never touched.
F.memMap[0x5000 + 0x100 + 0xA2] = 0
emit("PARTY " .. seq(0x5000, 0x3D, 2))
F.memMap[0x5000 + 0x100 + 0xA2] = 1
-- The run ends: the hook goes dark.
save.load(nil, "reset")
emit("RESET " .. tostring(sub.enabled))
