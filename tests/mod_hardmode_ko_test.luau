-- Headless check of mods/p4pc.hardmode's KO RATES stage (the Hama/Mudo lines at skill-rebalance family 4's rates): the second chunk run by
-- luau_script_runner after tests/mod_hardmode_fixture.luau and main.luau. Emits one line per fact for tests/mod_hardmode_ko_test.py.
-- Synthetic p4: not a gameplay witness. The stage returns the factor that turns the native chance (the disc's success byte times the
-- target's affinity percent) into the design's rate for the target's kind.
local F = FIXTURE
local save = F.save
local stage = F.chances ~= nil and F.chances[60] or nil
emit("REGISTERED " .. tostring(stage ~= nil))
if stage ~= nil then
    emit("BOOT " .. tostring(stage.enabled))
    save.load(nil, "reset")
    save.load(nil, "load")
    emit("RUN " .. tostring(stage.enabled))
    -- enemies: 7 neutral Light/Dark, 8 weak to Light (125) and resist Dark (50), 9 weak to Dark with an explicit 150% rate,
    -- 10 resists Light; party Persona 'KO weak' for Yosuke (2): weak to Light
    F.rows[7] = {affinities = {light = "normal", dark = "normal"}, rates = {light = 100, dark = 100}}
    F.rows[8] = {affinities = {light = "weak", dark = "resist"}, rates = {light = 125, dark = 50}}
    F.rows[9] = {affinities = {light = "normal", dark = "weak"}, rates = {light = 100, dark = 150}}
    F.rows[10] = {affinities = {light = "resist", dark = "normal"}, rates = {light = 50, dark = 100}}
    F.personas["KO weak"] = {affinities = {light = "weak", dark = "normal"}, rates = {light = 125, dark = 100}}
    F.partyRecords = {[2] = {id = "KO weak"}, [1] = {id = "KO weak"}}
    local function ask(skill: number, side: string, id: number, stock: number?, component: string?, item: boolean?): string
        F.snapshot = true
        local value = stage.fn({skill = skill, source_side = "enemy", source_id = 1, target_side = side, target_id = id,
            component = component or "instant_ko", statuses = 0x80000, item = item or false, stock = stock or 40, afflictions = 0})
        F.snapshot = false
        return if value == nil then "nil" else string.format("%.4f", value)
    end
    -- Hamaon (0x3E, success byte 60): vulnerable 60 / (60 x 1.25), normal 20 / 60, resist 0.
    emit("HAMAON " .. ask(0x3E, "enemy", 8) .. " " .. ask(0x3E, "enemy", 7) .. " " .. ask(0x3E, "enemy", 10))
    -- Mahamaon (0x40, byte 40 on the disc, 60 in Golden): 45 / 40 x 1.25, 15 / 40
    emit("MAHAMAON " .. ask(0x40, "enemy", 8) .. " " .. ask(0x40, "enemy", 7))
    -- Hama (0x3D, 40), Mahama (0x3F, 30), and the Dark family on the Dark words
    emit("HAMA " .. ask(0x3D, "enemy", 8) .. " " .. ask(0x3D, "enemy", 7))
    emit("MAHAMA " .. ask(0x3F, "enemy", 8) .. " " .. ask(0x3F, "enemy", 7))
    emit("MUDO " .. ask(0x48, "enemy", 9) .. " " .. ask(0x48, "enemy", 7) .. " " .. ask(0x48, "enemy", 8))
    emit("MUDOON " .. ask(0x49, "enemy", 9) .. " " .. ask(0x49, "enemy", 7))
    emit("MAMUDO " .. ask(0x4A, "enemy", 9) .. " " .. ask(0x4A, "enemy", 7))
    emit("MAMUDOON " .. ask(0x4B, "enemy", 9) .. " " .. ask(0x4B, "enemy", 7))
    -- the party's side: Yosuke and the protagonist through their current Persona's Light word (weak), a member the game cannot read as normal
    emit("PARTY " .. ask(0x3E, "party", 2) .. " " .. ask(0x3E, "party", 1) .. " " .. ask(0x3E, "party", 3) .. " " .. ask(0x3E, "party", 9))
    -- not these: another skill, an ailment, an item action, a nil stock
    emit("OTHERS " .. ask(0x34, "enemy", 7) .. " " .. ask(0x3E, "enemy", 7, 40, "ailment") .. " " .. ask(0x3E, "enemy", 7, 40, nil, true)
        .. " " .. ask(0x3E, "enemy", 7, 0))
    -- the product with the native chance: a stock of 75 (60 x 1.25) on a weak target becomes 60, 60 on a normal target becomes 20
    local weakFactor: number = tonumber(ask(0x3E, "enemy", 8)) or 0
    local normalFactor: number = tonumber(ask(0x3E, "enemy", 7)) or 0
    emit(string.format("PRODUCT %.1f %.1f", weakFactor * 75, normalFactor * 60))
    save.load(nil, "reset")
    emit("RESET " .. tostring(stage.enabled))
end
