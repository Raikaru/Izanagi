--!strict
-- mod_hardmode_game_test.py's severe-ai witness: a MOD_WITNESS-only package beside hard mode. From a late save it launches
-- ENCOUNTER with the lineup LINEUP, at the first frame with the units puts each member's severe skills in his first Persona
-- skill slots (the game's own datPersonaReplaceSkill, as the dive probe does), makes the protagonist Guard on his own turns, and logs every party turn, every
-- landed damage row (source, skill, amount, the target's HP after). The party AI's commands themselves are the native battle trace's
-- (P4PC_BATTLE_TRACE=1). Placeholders are filled by the test.
local LINEUP: {number} = {%LINEUP%}
local ENCOUNTER: number = %ENCOUNTER%
local KITS: {[number]: {number}} = {%KITS%}
local ACTIONS: number = %ACTIONS%
local TACTICS: {[number]: number} = {%TACTICS%}
local SKILLS_BY_PC, REPLACE = 0x001094e0, 0x0010cd70
local UNIT_CLASS, SET_UNIT_CLASS = 0x00243E90, 0x00243EC0 -- datCalcUnitClass(unit) / datCalcSetUnitClass(unit, tactic): the unit's aiTactic byte
local function signature(address: number, name: string): string
    local info = p4.describe(address)
    assert(info ~= nil, name .. " is not in the hook catalog")
    return (info :: any).signature :: string
end
local bySkills, byReplace = signature(SKILLS_BY_PC, "datPersonaGetSkillsByPcId"), signature(REPLACE, "datPersonaReplaceSkill")
local classSig, setClassSig = signature(UNIT_CLASS, "datCalcUnitClass"), signature(SET_UNIT_CLASS, "datCalcSetUnitClass")
p4.battle.formation(function(context): {number}?
    return LINEUP -- a snapshot callback: no logging here
end)
local frames, launched, warped, waitUntil, equipped, actions, lastAct, finished = 0, false, false, 0, false, 0, -100, false
p4.events.on("turn_start", function(e: P4TurnStartEvent)
    if e.unit.side == "party" then
        actions += 1
        p4.log(string.format("SEVEREAI_TURN who=%d follow_up=%s", e.unit.id, tostring(e.follow_up)))
    end
end)
p4.events.on("damage", function(e: P4DamageEvent)
    p4.log(string.format("SEVEREAI_DMG src=%s:%d tgt=%s:%d skill=%d amount=%d hp=%d result=%s", e.source.side, e.source.id,
        e.target.side, e.target.id, if e.skill then e.skill.id else -1, e.amount, e.hp, e.result))
end)
p4.events.on("battle_end", function()
    p4.log("SEVEREAI_BATTLE_END")
    if not finished then
        finished = true
        p4.log("SEVEREAI done")
    end
end)
p4.events.on("frame_start", function()
    frames += 1
    local menu = p4.battle.menu()
    if menu ~= nil and menu.panel == "commands" and frames - lastAct > 40 then
        lastAct = frames
        local ok, why = p4.battle.choose("guard")
        p4.log("SEVEREAI choose guard ok=" .. tostring(ok) .. " why=" .. tostring(why))
    end
    if actions >= ACTIONS and not finished then
        finished = true
        p4.log("SEVEREAI done")
    end
    local units = p4.battle.units()
    if units == nil then
        if not launched and p4.scene.state().ready then
            if not warped then
                local ok, why = p4.scene.warp({ field = 7, room = 1, entry = 0 })
                p4.log("SEVEREAI warp ok=" .. tostring(ok) .. " why=" .. tostring(why))
                warped = ok
                waitUntil = frames + 120
            elseif frames >= waitUntil then
                local ok, why = p4.encounter.launch(ENCOUNTER)
                p4.log("SEVEREAI launch ok=" .. tostring(ok) .. " why=" .. tostring(why))
                launched = ok
            end
        end
        return
    end
    if equipped or #units.party < #LINEUP then return end
    equipped = true
    for who, kit in KITS do
        local skills = p4.call(SKILLS_BY_PC, bySkills, who) :: number
        local slots: {string} = {}
        for index, skill in kit do
            local old = p4.mem.read("u16", skills + 2 * (index - 1))
            p4.call(REPLACE, byReplace, skills - 0xC, old, skill)
        end
        for index = 0, 7 do
            table.insert(slots, tostring(p4.mem.read("u16", skills + 2 * index)))
        end
        local persona = p4.party.persona(who)
        p4.log(string.format("SEVEREAI kit who=%d level=%s slots %s", who, tostring(persona and persona.level), table.concat(slots, ",")))
    end
    for _, unit in units.party do
        local before = p4.call(UNIT_CLASS, classSig, unit.data) :: number
        local wanted = TACTICS[unit.id]
        if wanted ~= nil then
            p4.call(SET_UNIT_CLASS, setClassSig, unit.data, wanted)
        end
        p4.log(string.format("SEVEREAI tactic who=%d was=%d now=%d", unit.id, before, p4.call(UNIT_CLASS, classSig, unit.data) :: number))
    end
    for _, unit in units.enemies do
        p4.log(string.format("SEVEREAI enemy id=%d", unit.id))
    end
    p4.log("SEVEREAI ready")
end)
