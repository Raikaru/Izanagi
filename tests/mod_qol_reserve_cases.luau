-- Cases chunk for tests/mod_qol_reserve_test.py (public issue 55), run after the real mods/p4pc.qol/main.luau has loaded against
-- mod_qol_budget_setup.luau's p4 with RESERVE EXP on. The game's guest functions the feature calls are made-up stand-ins; the result
-- task's two routes are played through the hooks the mod registered, in the order the game calls the hooked functions.
local failures = 0
local function check(ok: boolean, what: string)
    if not ok then
        failures += 1
        emit("FAILED " .. what)
    end
end
local PREPARE_AWARDS, ADD_PARTY_EXP, SUMMARY_START = 0x0021E110, 0x0021EC40, 0x00224040
local MEMBER_LIST, PERSONA_RECORD, PERSONA_LEVEL = 0x00353CE0, 0x0010A900, 0x00109390
local COMPUTE_AWARD, EQUIPPED, ITEM_VALUE = 0x0021DE90, 0x00106CD0, 0x001069D0
local PREVIEW_LEVEL, ADD_EXP, CAN_LEVEL, APPLY_LEVEL = 0x0010BE60, 0x0010C980, 0x0010C6F0, 0x0010C5A0

-- Members 1 (the protagonist), 2 and 5 (Rise) are not reserves; the battle's party is the protagonist and member 2; 3, 4 and 6 sat it out.
local MEMBERS = {1, 2, 3, 4, 6}
local RESERVES = {3, 4, 6}
local AWARD = 100
local function record(id: number): number return 0x00C00000 + id * 0x100 end
for _, id in MEMBERS do
    put8(record(id) + 4, 40)
    put32(record(id) + 8, 1000 * id)
end
natives[MEMBER_LIST] = function(out: number): number
    for i, id in MEMBERS do put16(out + (i - 1) * 2, id) end
    return #MEMBERS
end
natives[PERSONA_RECORD] = function(id: number): number return record(id) end
natives[PERSONA_LEVEL] = function(persona: number): number return get(persona + 4, 1) end
natives[COMPUTE_AWARD] = function(_level: number, _reward: number): number return AWARD end
natives[EQUIPPED] = function(_id: number, _slot: number): number return 0 end
natives[ITEM_VALUE] = function(_item: number): number return 0 end
natives[PREVIEW_LEVEL] = function(_persona: number, _out: number, _award: number) end
natives[ADD_EXP] = function(persona: number, award: number) put32(persona + 8, get(persona + 8, 4) + award) end
natives[CAN_LEVEL] = function(_persona: number): number return 0 end
natives[APPLY_LEVEL] = function(_persona: number, _delta: number) end

local REWARD, AWARDS = 0x00B00000, 0x00B10000
put32(REWARD + 0x1C, 2) -- partyCount
put16(REWARD + 0x12, 1) -- partyIds
put16(REWARD + 0x14, 2)

-- The mod's hooks at one address and phase (other features hook btlXpPrepareAwards too): whether any is registered, whether any is enabled.
local function registered(address: number, phase: string): boolean
    for _, entry in hooks do
        if entry.address == address and entry.phase == phase then return true end
    end
    return false
end
local function enabled(address: number, phase: string): boolean
    for _, entry in hooks do
        if entry.address == address and entry.phase == phase and entry.on then return true end
    end
    return false
end
-- What the game does at one hooked function: every enabled hook of the mod there runs, in registration order.
local function fire(address: number, phase: string, ...: any)
    for _, entry in hooks do
        if entry.address == address and entry.phase == phase and entry.on then entry.fn({args = {...}}) end
    end
end
local function exps(): {number}
    local out = {}
    for _, id in MEMBERS do table.insert(out, get(record(id) + 8, 4)) end
    return out
end
local function reserveLines(): number
    local n = 0
    for _, line in logged do if string.sub(line, 1, 12) == "QOL_RESERVE " then n += 1 end end
    return n
end
local function expect(before: {number}, paid: boolean, what: string)
    local after = exps()
    for i, id in MEMBERS do
        local reserve = table.find(RESERVES, id) ~= nil
        local want = before[i] + ((reserve and paid) and AWARD or 0)
        check(after[i] == want, string.format("%s: member %d EXP %d, expected %d", what, id, after[i], want))
    end
end

check(registered(SUMMARY_START, "after"), "the mod registered no hook on btlResultSummaryStart (the party-level-up route)")
check(registered(ADD_PARTY_EXP, "after"), "the mod registered no hook on btlXpAddPartyExp")
check(registered(PREPARE_AWARDS, "before"), "the mod registered no hook on btlXpPrepareAwards")

-- RESERVE EXP is on from the first menu_close (the settings are applied then).
for _, entry in handlers.menu_close or {} do if entry.on then entry.fn({}) end end
check(enabled(SUMMARY_START, "after") and enabled(ADD_PARTY_EXP, "after") and enabled(PREPARE_AWARDS, "before"),
    "the reserve hooks are not enabled with RESERVE EXP on")

-- Route A: nobody in the party levels up: the result task calls btlXpAddPartyExp.
local before = exps()
local lines = reserveLines()
fire(PREPARE_AWARDS, "before", AWARDS, REWARD)
fire(ADD_PARTY_EXP, "after", AWARDS)
expect(before, true, "plain result")
check(reserveLines() == lines + #RESERVES, "plain result: " .. (reserveLines() - lines) .. " QOL_RESERVE lines")

-- Route B: a party member levels up: no btlXpAddPartyExp; the summary task ends with btlResultSummaryStart (issue 55: nothing was paid here).
before = exps()
lines = reserveLines()
fire(PREPARE_AWARDS, "before", AWARDS, REWARD)
fire(SUMMARY_START, "after", 0x00D00000)
expect(before, true, "party level-up result")
check(reserveLines() == lines + #RESERVES, "party level-up result: " .. (reserveLines() - lines) .. " QOL_RESERVE lines")

-- One battle pays once, even if the game reached both hooked functions.
before = exps()
fire(PREPARE_AWARDS, "before", AWARDS, REWARD)
fire(ADD_PARTY_EXP, "after", AWARDS)
fire(SUMMARY_START, "after", 0x00D00000)
expect(before, true, "both hooks in one battle")

-- Starting the summary with no battle prepared (nothing to pay) pays nothing.
before = exps()
fire(SUMMARY_START, "after", 0x00D00000)
fire(ADD_PARTY_EXP, "after", AWARDS)
expect(before, false, "no prepared awards")

-- RESERVE EXP off: every hook is disabled and nothing is paid.
settingValues.reserve_exp = false
for _, entry in handlers.menu_close or {} do if entry.on then entry.fn({}) end end
check(not enabled(SUMMARY_START, "after") and not enabled(ADD_PARTY_EXP, "after") and not enabled(PREPARE_AWARDS, "before"),
    "the reserve hooks stay enabled with RESERVE EXP off")
before = exps()
fire(PREPARE_AWARDS, "before", AWARDS, REWARD)
fire(ADD_PARTY_EXP, "after", AWARDS)
fire(SUMMARY_START, "after", 0x00D00000)
expect(before, false, "RESERVE EXP off")

emit(failures == 0 and "QOL_RESERVE_TEST ok" or ("QOL_RESERVE_TEST FAILED " .. failures))
