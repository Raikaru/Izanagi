--!strict
-- Authored mod-test input for the p4pc.qol RESERVE EXP witness with every skill slot taken
-- (tests/mod_qol_game_test.py, case reserve_full). In the first ready field after the card loads it fills the eight
-- skill slots of each joined member outside the protagonist with skills the learnsets do not teach, and moves each
-- one's EXP to just under the level six above, so the next won battle makes the reserve members gain several levels and
-- every skill those levels teach has no free slot. Not shipped; not a retail asset.
local read = p4.mem.read
local MEMBER_LIST, PERSONA_RECORD = 0x00353CE0, 0x0010A900
local ADD_SKILL, ADD_EXP, EXP_FOR_LEVEL = 0x0010CC20, 0x0010C980, 0x0010C750
local FILLERS = {400, 401, 402, 403, 404, 405, 406, 407}
local loaded, done = false, false
local scratch = p4.mem.alloc(0x40)
local function log(text: string) p4.log("RESERVE_FULL " .. text) end
p4.save.register({
    schema = 1, max_bytes = 16,
    snapshot = function(): P4SaveValue return nil end,
    load = function(value: P4SaveValue, origin: "load" | "reset") if origin == "load" then loaded = true end end,
})
p4.events.on("frame_start", function(_e: P4FrameEvent)
    if done or not loaded or not p4.scene.state().ready then return end
    done = true
    local count = p4.call(MEMBER_LIST, "hp", scratch.address) :: number
    for i = 0, math.min(count, 8) - 1 do
        local id = read("i16", scratch.address + i * 2)
        if id > 1 and id ~= 5 then
            local persona = p4.call(PERSONA_RECORD, "pH", id) :: number
            if persona ~= 0 then
                local filled = 0
                for _, skill in FILLERS do
                    if read("u16", persona + 0x0C + 14) ~= 0 then break end
                    p4.call(ADD_SKILL, "ipH", persona, skill)
                    filled += 1
                end
                local level = read("u8", persona + 4)
                local target = p4.call(EXP_FOR_LEVEL, "IpH", persona, math.min(level + 6, 99)) :: number
                local exp = read("i32", persona + 0x08)
                if target - 1 > exp then p4.call(ADD_EXP, "vpi", persona, target - 1 - exp) end
                log(string.format("member=%d level=%d filled=%d exp=%d->%d", id, level, filled, exp, read("i32", persona + 0x08)))
            end
        end
    end
    log("READY")
end)
