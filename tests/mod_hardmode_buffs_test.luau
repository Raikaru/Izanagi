-- Headless check of mods/p4pc.hardmode's BUFFS AND CHARGE (skill rebalance family 6): the third chunk run by
-- luau_script_runner, after tests/mod_hardmode_fixture.luau and main.luau. The fixture's synthetic guest memory holds
-- the retail rank table (party 60/100/140, and a different enemy row so the side is exercised); stock values are what
-- datCalcBuffMultiplier computes (rank percentage, x2.5 Charge, Lead boost). Emits one line per fact for
-- tests/mod_hardmode_buffs_test.py. Synthetic p4: the real-game witnesses are in the BuffCharge report.
local F = FIXTURE
local save = F.save
local MODE = F.variant
local handler = F.buffHandler
emit("REGISTERED " .. tostring(handler ~= nil))
local published = F.contracts["buff-factors"]
emit("CONTRACT " .. (if published == nil then "none" else string.format("v%d %.2f %.2f %.2f %.2f %.2f", published.version,
    published.value.attackUp, published.value.attackDown, published.value.defenseUp, published.value.defenseDown,
    published.value.charge)))
emit("BOOT " .. tostring(handler.enabled))

save.load(nil, "reset")
save.load(nil, "load") -- adopts a hard-mode run from START FROM THE NEXT LOADED SAVE
emit("RUN " .. tostring(handler.enabled))
if MODE == "nokit" then
    -- PARTY KIT off: the run is armed but the family-6 stage stays dark.
    emit("NOKIT " .. tostring(handler.enabled))
    save.load(nil, "reset")
    emit("NOKIT_RESET " .. tostring(handler.enabled))
    return
end

local TABLE = 0x007644f8 -- gp(0xb408)
local RATES = 0x01000000
local function setRates(party: {number}?, enemy: {number}?)
    F.memMap[TABLE] = if party then RATES else 0
    for i = 1, 3 do
        F.memMap[RATES + i - 1] = if party then party[i] else 0
        F.memMap[RATES + 2 + i] = if enemy then enemy[i] else 0
    end
end
setRates({60, 100, 140}, {50, 100, 150})
F.fire("frame_start", {}) -- the table is copied each frame while armed

local function product(side: string, stat: string, rank: number, charged: boolean, stock: number): string
    F.snapshot = true -- the stage runs like a save snapshot: no guest reads
    local factor = handler.fn({side = side, unit = 1, stat = stat, rank = rank, charged = charged, stock = stock})
    F.snapshot = false
    if factor == nil then return "nil" end
    return string.format("%.4f", stock * factor)
end
local function rank(side: string, stat: string, r: number): number
    local lows = side == "enemy" and {0.5, 1.0, 1.5} or {0.6, 1.0, 1.4}
    local value = lows[r + 2]
    return if stat == "defense" then lows[-r + 2] else value
end

-- A buff rank: x1.2 attack/magic or x0.8 damage taken; a debuff x0.8 / x1.2; rank 0 is untouched.
emit("ATTACK_UP " .. product("party", "attack", 1, false, rank("party", "attack", 1)))
emit("ATTACK_DOWN " .. product("party", "attack", -1, false, rank("party", "attack", -1)))
emit("MAGIC_UP " .. product("party", "magic", 1, false, rank("party", "magic", 1)))
emit("DEFENSE_UP " .. product("party", "defense", 1, false, rank("party", "defense", 1)))
emit("DEFENSE_DOWN " .. product("party", "defense", -1, false, rank("party", "defense", -1)))
emit("RANK_ZERO " .. product("party", "attack", 0, false, 1.0) .. " " .. product("party", "defense", 0, false, 1.0))
-- Both sides: the enemy row's own percentages are what is replaced.
emit("ENEMY " .. product("enemy", "attack", 1, false, 1.5) .. " " .. product("enemy", "attack", -1, false, 0.5) .. " "
    .. product("enemy", "defense", 1, false, 0.5) .. " " .. product("enemy", "defense", -1, false, 1.5))
-- Charge: x1.8 instead of x2.5, with and without a rank, party and enemy.
emit("CHARGE " .. product("party", "attack", 0, true, 2.5) .. " " .. product("party", "magic", 0, true, 2.5) .. " "
    .. product("enemy", "attack", 0, true, 2.5) .. " " .. product("enemy", "magic", 0, true, 2.5))
emit("CHARGE_RANK " .. product("party", "attack", 1, true, 1.4 * 2.5) .. " " .. product("party", "attack", -1, true, 0.6 * 2.5))
-- The Lead boost and any other factor in the stock value stay.
emit("LEAD " .. product("party", "attack", 1, false, 1.4 * 1.25) .. " " .. product("party", "attack", 0, true, 2.5 * 1.25))
-- boss_charge_comp (x1.389 = 2.5 / 1.8): only a CHARGED attack of the listed bosses outside the v1 cells (Gigas 311,
-- Dominating Machine 314, World Balance 315, Adachi 265, the Reaper 288/289), marked when the unit is created; v1
-- bosses (Knight 310, Yukiko 258, Kanji 259) and ordinary enemies stay at plain x1.8, uncharged hits are not touched.
local function product_unit(unit: number, charged: boolean, stock: number): string
    F.snapshot = true
    local factor = handler.fn({side = "enemy", unit = unit, stat = "attack", rank = 0, charged = charged, stock = stock})
    F.snapshot = false
    if factor == nil then return "nil" end
    return string.format("%.4f", stock * factor)
end
local init = F.hookPhases[0x00231af0].after
local UNITS = {[311] = 0x1000, [314] = 0x1100, [315] = 0x1200, [265] = 0x1300, [288] = 0x1400, [289] = 0x1500,
    [310] = 0x1600, [258] = 0x1700, [259] = 0x1800, [100] = 0x1900}
local ORDER = {311, 314, 315, 265, 288, 289, 310, 258, 259, 100}
local marked = {}
local plain = {}
for _, enemy in ORDER do
    init({args = {UNITS[enemy], 1, enemy}})
    table.insert(marked, product_unit(UNITS[enemy], true, 2.5))
    table.insert(plain, product_unit(UNITS[enemy], false, 1.0))
end
emit("BOSS_CHARGE " .. table.concat(marked, " "))
emit("BOSS_PLAIN " .. table.concat(plain, " "))
-- Party units never take it (a party unit's address is not marked), and the mark does not touch ranks.
emit("BOSS_PARTY " .. product("party", "attack", 0, true, 2.5) .. " " .. product_unit(UNITS[311], false, 1.4))

-- Accuracy and evasion keep the retail rank values.
emit("HIT_EVADE " .. product("party", "accuracy", 1, false, 1.4) .. " " .. product("party", "evasion", 1, false, 0.6))
-- A table that is not loaded: ranks keep the retail value (never a guess), Charge needs no table.
setRates(nil, nil)
F.fire("frame_start", {})
emit("NO_TABLE " .. product("party", "attack", 1, false, 1.4) .. " " .. product("party", "attack", 0, true, 2.5))
setRates({60, 100, 140}, {50, 100, 150})
F.fire("frame_start", {})
emit("RELOADED " .. product("party", "attack", 1, false, 1.4))

-- The run ends: the stage goes dark and the rank values are retail again.
save.load(nil, "reset")
emit("RESET " .. tostring(handler.enabled))
