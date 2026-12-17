-- Headless check of mods/p4pc.hardmode's severe-spell damage dial ([severe] damage in TUNING.TXT): the second chunk run by
-- luau_script_runner after tests/mod_hardmode_fixture.luau and main.luau. Emits one line per fact for
-- tests/mod_hardmode_severe_test.py. Synthetic p4: not a gameplay witness.
local F = FIXTURE
local save = F.save
local stage = F.damageHandlers[65]
emit("REGISTERED " .. tostring(stage ~= nil))
if stage ~= nil then
    emit("BOOT " .. tostring(stage.enabled))
    save.load(nil, "reset")
    save.load(nil, "load")
    emit("RUN " .. tostring(stage.enabled))
    local function ask(hit: any): string
        F.snapshot = true
        local value = stage.fn(hit)
        F.snapshot = false
        return if value == nil then "nil" else string.format("%.2f", value)
    end
    local function hit(skill: number, side: string?, origin: string?, reflected: boolean?): any
        return {source_side = side or "party", source_id = 4, element = 1, origin = origin or "skill", reflected = reflected or false,
            hit_kind = "normal", resolved = true, skill = skill, stock = 100}
    end
    -- every severe id once, then neighbours that are not severe (Agidyne 3, Maragidyne 6, Immortal Flame 9, Megidolaon 53)
    local severe = {0x07, 0x08, 0x14, 0x15, 0x20, 0x21, 0x2D, 0x2E, 706, 707, 714, 715, 718, 719}
    local out = {}
    for _, skill in severe do table.insert(out, ask(hit(skill))) end
    emit("SEVERE " .. table.concat(out, " "))
    emit("OTHERS " .. ask(hit(3)) .. " " .. ask(hit(6)) .. " " .. ask(hit(9)) .. " " .. ask(hit(53)) .. " " .. ask(hit(700)))
    emit("SIDES " .. ask(hit(0x08, "enemy")) .. " " .. ask(hit(0x08, "party", "item")) .. " " .. ask(hit(0x08, "party", "skill", true)))
    save.load(nil, "reset")
    emit("RESET " .. tostring(stage.enabled))
end
