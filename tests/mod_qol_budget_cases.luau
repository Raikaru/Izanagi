-- Cases chunk for tests/mod_qol_budget_test.py (public issue 52), run after the real mods/p4pc.qol/main.luau has
-- loaded against mod_qol_budget_setup.luau's p4. Everything the mod does after its top level is a callback: an
-- event handler or a page function. The game gives one callback 4096 interpreter safepoints, one presentation frame
-- 8192 across all of the mod's callbacks, and the top level 65536 (src/platform/mods/lua_runtime.c); a mod that
-- passes any of them is stopped and the game must restart. The VM here counts the same interrupts.
local STARTUP_FUEL, CALLBACK_FUEL, FRAME_FUEL = 65536, 4096, 8192
-- A callback may use at most three quarters of what the game allows: the rest is the margin for the other callbacks of the
-- same frame and for a slower path than this test's made-up data takes.
local CALLBACK_LIMIT, FRAME_LIMIT = CALLBACK_FUEL * 3 // 4, FRAME_FUEL * 3 // 4
local failures = 0
local function check(ok: boolean, what: string)
    if not ok then
        failures += 1
        emit("FAILED " .. what)
    end
end
local worstCallback, worstFlip = {used = 0, what = ""}, {used = 0, what = ""}

-- One flip: every enabled handler of the event runs once; returns the flip's total.
local function flip(event: string, argument: any, what: string): number
    local total = 0
    for _, entry in handlers[event] or {} do
        if entry.on then
            local used = runCallback(entry.fn, argument)
            total += used
            if used > worstCallback.used then worstCallback = {used = used, what = what} end
            check(used < CALLBACK_LIMIT, string.format("%s: one %s callback used %d safepoints (limit %d)", what, event, used,
                CALLBACK_LIMIT))
        end
    end
    if total > worstFlip.used then worstFlip = {used = total, what = what} end
    check(total < FRAME_LIMIT, string.format("%s: one flip of %s used %d safepoints (limit %d)", what, event, total, FRAME_LIMIT))
    return total
end
-- A page function called by the menu is a callback too.
local function call(fn: any, what: string, ...: any): any
    local before, spent = safepoints(), overhead
    local result = fn(...)
    local used = safepoints() - before - (overhead - spent)
    if used > worstCallback.used then worstCallback = {used = used, what = what} end
    check(used < CALLBACK_LIMIT, string.format("%s used %d safepoints (limit %d)", what, used, CALLBACK_LIMIT))
    return result
end
-- The mod's job pump is its first frame_start subscription (made at the top of main.luau); it disables itself when
-- the job queue is empty. The mod's other frame_start handlers stay on and run in every flip.
local function frameJobsPending(): boolean
    return handlers.frame_start[1].on
end
-- Frames until the mod's frame jobs finish (the job subscription disables itself when its queue is empty).
local function drain(what: string, limit: number): number
    local frames = 0
    while frameJobsPending() and frames < limit do
        flip("frame_start", {}, what)
        frames += 1
    end
    check(not frameJobsPending(), what .. ": the frame jobs did not finish in " .. limit .. " frames")
    return frames
end
local function page(key: string): any
    for _, candidate in pages do if candidate.definition.key == key then return candidate.definition end end
    error("no page " .. key)
end
local function latest(prefix: string): string?
    for i = #logged, 1, -1 do if string.sub(logged[i], 1, #prefix) == prefix then return logged[i] end end
    return nil
end

-- 1. The top level ran to its end inside the startup budget.
check(latest("QOL_READY") ~= nil, "the mod did not reach QOL_READY")
local startup = setupEndToMain
check(startup < STARTUP_FUEL // 2, string.format("the top level used %d safepoints (the game allows %d)", startup, STARTUP_FUEL))

if scenario ~= "all-on" then
    emit("QOL_BUDGET ok")
    return
end

-- 2. FUSION RESULTS at every roster size up to the game's 12 slots, with fusion results and the planner on.
local HERO_LEVEL = 0x007973CA
put8(HERO_LEVEL, 40)
for id = 1, 200 do register(id) end
flip("menu_close", {}, "menu_close")
local counts = {}
for size = 1, 12 do
    for slot = 0, 11 do put16(ROSTER + slot * 0x30, 0) end
    local ids = {}
    for slot = 0, size - 1 do
        local id = 3 + slot * 7 + size
        ids[slot + 1] = id
        putPersona(slot, id, 5 + slot * 6)
    end
    local what = "fusion results, roster " .. size
    flip("menu_close", {}, what)
    local frames = drain(what, 400)
    local combos = size * (size - 1) // 2 + size * ((size - 1) * (size - 2) // 2)
    local line = latest("QOL_FUSIONS")
    check(line == string.format("QOL_FUSIONS roster=%d combinations=%d results=%d", size, combos, size >= 2 and combos or 0)
        or size < 2, what .. ": log " .. tostring(line))
    if size >= 2 then
        local fusion = page("fusion")
        check(call(fusion.count, what .. " count") == 1 + combos, what .. ": row count")
        -- The reference order: what the menu promises (fusable first, then higher level, lower result, shorter
        -- recipe), ties in the order the combinations are found. Rebuilt here from the same made-up fusions.
        local expected = {}
        local function add(recipe: {number}, result: number, level: number, special: boolean)
            table.insert(expected, {recipe = recipe, result = result, level = level, special = special, found = #expected + 1})
        end
        local scratch = 0x00A00000
        for a = 1, size do
            for b = a + 1, size do
                local kind = natives[0x003124A0](scratch, ids[a], ids[b])
                add({ids[a], ids[b]}, get(scratch + 2, 2), get(scratch + 4, 1), kind == 2)
            end
        end
        for first = 1, size do
            for b = 1, size do
                for c = b + 1, size do
                    if b ~= first and c ~= first then
                        for k, who in {first, b, c} do put16(0x00A10000 + k * 0x30 + 2, ids[who]) end
                        local kind = natives[0x003127E0](scratch, 0x00A10000 + 0x30, 0x00A10000 + 0x60, 0x00A10000 + 0x90)
                        add({ids[first], ids[b], ids[c]}, get(scratch + 2, 2), get(scratch + 4, 1), kind == 2)
                    end
                end
            end
        end
        local carried = {}
        for _, id in ids do carried[id] = true end
        for _, f in expected do f.blocked = f.level > 40 or carried[f.result] == true end
        table.sort(expected, function(x: any, y: any): boolean
            if x.blocked ~= y.blocked then return not x.blocked end
            if x.level ~= y.level then return x.level > y.level end
            if x.result ~= y.result then return x.result < y.result end
            if #x.recipe ~= #y.recipe then return #x.recipe < #y.recipe end
            return x.found < y.found
        end)
        local same = true
        for i, f in expected do
            local row = fusion.row(i + 1)
            local names = {}
            for _, id in f.recipe do table.insert(names, string.format("P%03d", id)) end
            if row.label ~= string.format("Lv%d P%03d", f.level, f.result) or (row.value == "LOCKED") ~= f.blocked
                or not string.find(row.help, table.concat(names, " + "), 1, true) then
                same = false
                emit(string.format("row %d: %s %s %s expected Lv%d P%03d %s", i, row.label, tostring(row.value), row.help,
                    f.level, f.result, table.concat(names, " + ")))
                break
            end
        end
        check(same, what .. ": the results are not in the promised order")
        counts[size] = frames
    end
end
emit(string.format("FUSION frames for rosters 2..12: %d %d %d %d %d %d %d %d %d %d %d", counts[2], counts[3], counts[4], counts[5],
    counts[6], counts[7], counts[8], counts[9], counts[10], counts[11], counts[12]))

-- 3. FUSION PLANNER with the whole compendium registered (200 Personas): the biggest candidate list, the most recipes.
local planner = page("planner")
local summary = {}
for _, target in {5, 60, 120, 190} do
    local what = "fusion planner, target " .. target
    call(planner.adjust, what .. " adjust", "t" .. target, 0)
    drain(what, 1200)
    local line = latest("QOL_PLAN target=" .. target)
    check(line ~= nil, what .. ": no QOL_PLAN line")
    local detail = details["planner.plan"].definition.detail
    local text = call(detail, what .. " detail")
    -- Recipes with both Personas carried come first, then one to summon, then two (the old comparator's order).
    local last = 0
    for line in string.gmatch(text, "[^\n]+") do
        local rank = string.find(line, "(both carried)", 1, true) and 0 or string.find(line, "(summon 1)", 1, true) and 1
            or string.find(line, "(summon 2)", 1, true) and 2 or nil
        if rank then
            check(rank >= last, what .. ": recipes out of order: " .. line)
            last = rank
        end
    end
    table.insert(summary, string.sub(line or "?", 1, 40))
end
emit("PLANNER " .. table.concat(summary, " | "))

emit(string.format("WORST callback=%d (%s) flip=%d (%s) startup=%d", worstCallback.used, worstCallback.what, worstFlip.used,
    worstFlip.what, startup))
emit(failures == 0 and "QOL_BUDGET ok" or ("QOL_BUDGET FAILED " .. failures))
