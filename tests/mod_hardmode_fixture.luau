-- Synthetic p4 provider for the headless hard-mode checks
-- (tests/mod_hardmode_lifecycle_test.py, tests/mod_hardmode_weakness_test.py,
-- tests/mod_hardmode_retry_test.py). It is the first chunk run by
-- luau_script_runner: it defines the global p4 that mods/p4pc.hardmode/main.luau
-- runs against, plus FIXTURE for the test chunk. No game and no retail bytes:
-- memory reads come from FIXTURE.memMap (zero elsewhere), native calls answer
-- from FIXTURE.calls, p4.data reads and session edits use the enemy rows a test
-- puts in FIXTURE.rows, events run through FIXTURE.fire, and the tuning file is
-- the shipped one (extended with one synthetic per-enemy override). The mod's own save, reset and load callbacks, hooks and
-- defeat handler are the ones it registers; this file only stands in for the
-- game around them.
local args = {...}
local MAIN, TUNING, GOLDEN, GEAR, GAME = args[1], args[2], args[3], args[4], args[5]
local VARIANT = args[6] -- a test-specific option (mod_hardmode_traits_test: "cap")
assert(MAIN and TUNING, "usage: mod_hardmode_fixture.luau -- <main.luau> <TUNING.TXT>")

local F = {
    settings = {mode = "Hard", enemy_rules = true, boss_play = true, party_kit = true,
                freeze_shock = true, adopt_on_load = true} :: {[string]: any},
    -- p4.status.enable's per-mod gate (lua_status.c); changes counts every switch.
    statusGate = false,
    statusChanges = 0,
    logs = {} :: {string},
    hooks = 0,
    events = {} :: {[string]: number},
    -- Event handlers by name, with their subscriptions: fire() runs the enabled ones.
    handlers = {} :: {[string]: {any}},
    -- The loaded enemy rows p4.data reads and p4.data.session.edit writes:
    -- enemy ID -> {affinities = {element -> kind}}. A test sets them.
    rows = {} :: {[number]: any},
    sessionEdits = 0,
    -- The units p4.status.protect was asked to protect, in order.
    protections = {} :: {number},
    statusLocks = {} :: {[number]: boolean},
    -- Boss-window regression (mod_hardmode_lifecycle_test.luau): every hook's
    -- subscription by address, the status chance stage's one modifier and the
    -- damage modifiers by priority.
    hookHandlers = {} :: {[number]: any},
    -- Every subscription made on an address, in registration order (hookHandlers keeps only the last one).
    hooksAt = {} :: {[number]: {any}},
    chance = nil :: any,
    damageHandlers = {} :: {[number]: any},
    policy = nil :: any,
    save = nil :: any,
    -- The registered Camp overlay's specification, nil when none is.
    camp = nil :: any,
    -- ui_overlay_native.c: P4_UI_SPRITES (32) synthetic sprite records shared by
    -- every mod, released only when the mod's VM closes (p4_ui_overlay_release_owner);
    -- removing an overlay frees its items, not the sprites they show.
    spritePool = 32,
    sprites = 0,
    -- p4.call results by address; datCalcGetLevelById (protagonist level).
    calls = {[0x00104c70] = 12} :: {[number]: number},
    -- The step-down/retry checks (mod_hardmode_retry_test.luau) drive the
    -- hooks, memory and input the lifecycle check never fires.
    hookFns = {} :: {[number]: any},
    hookPhases = {} :: {[number]: {[string]: any}},
    executionHandlers = {} :: {any},
    executionUnits = {} :: {[number]: any},
    chanceSpec = nil :: any,
    chances = nil :: any,
    partyRecords = nil :: any,
    snapshot = false,
    memMap = {} :: {[number]: number},
    callLog = {} :: {any},
    battleUnits = nil :: any,
    -- p4.battle.defeat (battle.defeat@1): the handler and its subscription.
    defeat = nil :: any,
    defeatSub = nil :: any,
    -- p4.input.action: the actions pressed in this poll.
    input = {} :: {[string]: boolean},
    -- The registered screen overlay's specification, nil when none is.
    screen = nil :: any,
    -- The hook catalog the mod checks its seams against, as main.luau declares them.
    seams = {} :: {[number]: string},
    reward = {} :: {[string]: any},
    -- CHARACTER GEAR (mod_hardmode_gear_test.luau): the items equipped by character * 10 + slot, the passive grants the
    -- mod holds ("item:skill" keys, in grant order in grantLog) and the cost modifiers by priority.
    equipment = {} :: {[number]: number},
    grants = {} :: {[string]: boolean},
    grantLog = {} :: {string},
    costHandlers = {} :: {[number]: any},
    buffHandler = nil :: any,
    contracts = {} :: {[string]: any}, -- what main.luau published (name -> {version, value})
}
F.personas = {} :: {[string]: any}
F.variant = VARIANT or GEAR -- the sixth argument (traits: "cap"), else the fourth: gear, gear-apt, nokit (the test chunks do not see the arguments)
if GEAR == "nokit" then
    F.settings.party_kit = false
end
-- CHARACTER TRAITS (mod_hardmode_traits_test.luau): p4.party.persona rows by character name, the skill catalog rows
-- (element, kind) p4.data.skill answers, native calls with arguments (datCalcHasSkill, datCalcMaxHp), the banner texts
-- the stance panel was given and the MODS detail pages the mod registered.
F.partyPersonas = {} :: {[string]: any}
F.skills = {[10] = {element = "fire"}, [61] = {element = "light"}, [72] = {element = "dark"}} :: {[number]: any}
F.callFns = {} :: {[number]: any}
F.banners = {} :: {string}
F.stock = {} :: {any} -- p4.persona.stock(): Yu's carried Personas ({persona, lead, ...})
F.details = {} :: {[string]: any}
if GEAR == "gear" or GEAR == "gear-apt" or GEAR == "traits-gear" then
    F.settings.character_gear = true
end
if GEAR == "enemyld" then
    F.settings.enemy_light_dark = true
end
if GEAR == "traits" or GEAR == "traits-gear" then
    F.settings.character_traits = true
end
if GEAR == "gear-apt" then
    -- The effective tables already teach Chie's Persona Apt Pupil (Golden's learnset).
    F.personas["Tomoe"] = {learnset = {{level = 6, skill = {id = 0x08, kind = "skill"}}, {level = 33, skill = {id = 0x207, kind = "skill"}}}}
end
FIXTURE = F

-- Runs the enabled handlers of one event, in registration order, as the game does.
function F.fire(name: string, event: any)
    for _, entry in F.handlers[name] or {} do
        if entry.subscription.enabled then
            entry.fn(event)
        end
    end
end
function F.fireExecution(event: any)
    for _, entry in F.executionHandlers do
        if entry.subscription.enabled then entry.fn(event) end
    end
end

do
    local text = buffer.tostring(assert(read_file(MAIN), "cannot read " .. MAIN))
    for address, signature in string.gmatch(text, 'seam%("[%w_]+", (0x%x+), "(%w+)"%)') do
        F.seams[tonumber(address) :: number] = signature
    end
end

local function subscription(): any
    local s = {enabled = true}
    function s.enable(self: any) self.enabled = true end
    function s.disable(self: any) self.enabled = false end
    function s.remove(self: any) self.enabled = false end
    return s
end

p4 = {
    log = function(text: string)
        assert(not F.snapshot, "p4.log is refused in snapshot callbacks")
        table.insert(F.logs, text)
    end,
    describe = function(address: number): any
        local signature = F.seams[address]
        return if signature then {address = address, signature = signature} else nil
    end,
    hook = function(address: number, signature: string, phase: string, fn: any): any
        assert(F.seams[address] == signature, string.format("hook 0x%08x %s outside the catalog", address, signature))
        F.hooks += 1
        F.hookFns[address] = fn
        local s: any = subscription()
        s.fn, s.phase = fn, phase
        F.hookHandlers[address] = s
        F.hooksAt[address] = F.hooksAt[address] or {}
        table.insert(F.hooksAt[address], s)
        F.hookPhases[address] = F.hookPhases[address] or {}
        F.hookPhases[address][phase] = fn
        return s
    end,
    call = function(address: number, signature: string, ...: any): number
        assert(not F.snapshot, "native calls are refused in snapshot callbacks")
        local args = table.pack(...)
        table.insert(F.callLog, {address = address, signature = signature, args = args})
        local fn = F.callFns[address]
        if fn ~= nil then
            return fn(...)
        end
        return F.calls[address] or 0
    end,
    mem = {
        read = function(kind: string, address: number): number
            assert(not F.snapshot, "guest reads are refused in snapshot callbacks")
            return F.memMap[address] or 0
        end,
        write = function(kind: string, address: number, value: number)
            assert(not F.snapshot, "guest writes are refused in snapshot callbacks")
            if F.refuseWrites then
                error("guest range is outside the mod memory allowlist")
            end
            F.memMap[address] = value
        end,
        alloc = function(size: number): any return {address = 0x01f00000, size = size} end,
        write_string = function(pin: any, capacity: number, text: string)
            table.insert(F.banners, text)
        end,
    },
    files = {
        read = function(path: string, limit: number): buffer
            assert(path == "DATA/HARDMODE/TUNING.TXT", "fixture has no file " .. path)
            local text = buffer.tostring(assert(read_file(TUNING), "cannot read " .. TUNING))
            -- The retail-fit keys never apply to a Golden row, so both baselines get the override.
            return buffer.fromstring(text .. "\n[enemy 42]\nharder.exp = 1.50\nharder.yen = 2.00\n"
                .. "golden.harder.exp = 1.50\ngolden.harder.yen = 2.00\n")
        end,
    },
    events = {
        on = function(name: string, fn: any): any
            F.events[name] = (F.events[name] or 0) + 1
            local s = subscription()
            F.handlers[name] = F.handlers[name] or {}
            table.insert(F.handlers[name], {fn = fn, subscription = s})
            return s
        end,
    },
    data = {
        skill = function(query: number): any
            local row = (F.skills :: any)[query]
            assert(row ~= nil, "fixture has no skill " .. tostring(query))
            return row
        end,
        persona = function(query: string): any
            local row = F.personas[query]
            assert(row ~= nil, "fixture has no persona " .. query)
            return row
        end,
        skill = function(id: number): any
            local row = F.skills[id]
            assert(row ~= nil, "fixture has no skill " .. tostring(id))
            return row
        end,
        enemy = function(query: any): any
            local row = F.rows[query]
            assert(row ~= nil, "fixture has no enemy row " .. tostring(query))
            local affinities = {}
            for element, kind in row.affinities do
                affinities[element] = kind
            end
            return {id = query, affinities = affinities, rates = row.rates or {}}
        end,
        session = {
            edit = function(fn: any, options: any?)
                F.sessionEdits += 1
                fn({enemy = function(query: any): any
                    local row = F.rows[query]
                    assert(row ~= nil, "fixture has no enemy row " .. tostring(query))
                    return row
                end})
            end,
        },
    },
    damage = {
        on = function(spec: any): any
            local s: any = subscription()
            s.fn = spec.fn
            F.damageHandlers[spec.priority] = s
            return s
        end,
        offense_policy = function(spec: any): any
            assert(F.policy == nil and spec.boost == 1.20 and spec.amp == 1.30 and spec.cap == 1.55)
            local s = subscription()
            s.enabled = false
            F.policy = s
            return s
        end,
    },
    cost = {on = function(spec: any): any
        local s: any = subscription()
        s.fn = spec.fn
        F.costHandlers[spec.priority] = s
        return s
    end},
    -- BUFFS AND CHARGE (mod_hardmode_buffs_test.luau): the buff stage's one modifier (p4.buff, buff@1).
    buff = {on = function(spec: any): any
        assert(spec.kind == "multiply")
        local s: any = subscription()
        s.fn = spec.fn
        F.buffHandler = s
        return s
    end},
    persona = {stock = function(): {any} return F.stock end},
    party = {persona = function(who: any): (any, string?)
        if type(who) == "number" then
            return F.partyRecords and F.partyRecords[who] or nil -- the KO rates' lookup by character ID
        end
        local row = F.partyPersonas[who] -- CHARACTER TRAITS' lookup by name
        if row == nil then return nil, "not joined" end
        return row, nil
    end},
    equipment = {get = function(character: number, slot: number): number
        return F.equipment[character * 10 + slot] or 0
    end},
    passive = {
        grant = function(target: any, skill: number): boolean
            assert(not F.snapshot, "grants are refused in snapshot callbacks")
            assert(type(target.item) == "number", "fixture grants only to items")
            local key = string.format("%d:%d", target.item, skill)
            table.insert(F.grantLog, "+" .. key)
            local fresh = not F.grants[key]
            F.grants[key] = true
            return fresh
        end,
        revoke = function(target: any, skill: number): boolean
            local key = string.format("%d:%d", target.item, skill)
            table.insert(F.grantLog, "-" .. key)
            local held = F.grants[key] == true
            F.grants[key] = nil
            return held
        end,
    },
    chance = {on = function(spec: any): any
        local s: any = subscription()
        s.fn = spec.fn
        -- Every chance stage by priority (hard mode registers the boss window guard first, then the KO rates); F.chance and
        -- F.chanceSpec stay the first registered, the window guard the Gigas witness drives.
        F.chances = F.chances or {}
        F.chances[spec.priority] = s
        local first = F.chance == nil
        if first then
            F.chance = s
        end
        -- The Gigas witness (mod_hardmode_gigas_test.luau) drives the stage the way the
        -- game does: in snapshot mode, where logging, calls and live reads are refused.
        local wrapped = table.clone(spec)
        wrapped.fn = function(hit: any): any
            F.snapshot = true
            local result = spec.fn(hit)
            F.snapshot = false
            return result
        end
        if first then
            F.chanceSpec = wrapped
        end
        return s
    end},
    game = if GAME == "golden-mode" then {mode = function(): string return "golden" end} else nil,
    enemy_reward = {on = function(kind: string, fn: any): any
        local s = subscription()
        F.reward[kind] = {subscription = s, fn = fn}
        return s
    end},
    status = {
        enable = function(on: boolean): (boolean, string?)
            if on ~= F.statusGate then F.statusChanges += 1 end
            F.statusGate = on
            return true, nil
        end,
        protected = function(unit: number): boolean return false end,
        protect = function(unit: number, on: boolean): (boolean, string?)
            F.statusLocks[unit] = on
            table.insert(F.protections, unit)
            return true, nil
        end,
        key = function(leaf: number): string? return nil end,
    },
    clock = {
        retail = function(): number return 1 end,
        updates = function(): number return 0 end,
    },
    battle = {
        execution = {
            on = function(fn: any): any
                local s = subscription()
                table.insert(F.executionHandlers, {fn = fn, subscription = s})
                return s
            end,
            unit = function(data: number): any
                assert(not F.snapshot, "live identities are refused in snapshot callbacks")
                return F.executionUnits[data]
            end,
        },
        menu = function(): any return nil end,
        units = function(): any return F.battleUnits end,
        substitute = function(action: number, skill: number): (boolean, string?) return false, "no battle" end,
        defeat = function(fn: any): any
            assert(F.defeat == nil, "one defeat handler at a time")
            F.defeat = fn
            F.defeatSub = subscription()
            return F.defeatSub
        end,
    },
    input = {
        action = function(name: string): (boolean, boolean, boolean)
            local down = F.input[name] == true
            return down, down, false
        end,
    },
    contract = {
        publish = function(name: string, version: number, value: any)
            assert(F.contracts[name] == nil, "a contract is published once")
            F.contracts[name] = {version = version, value = value}
        end,
        read = function(owner: string, name: string): any
            if owner == "p4pc.golden" and name == "groups" and GOLDEN == "golden" then
                return {enemies = true}
            end
            return nil
        end,
    },
    mods = {
        required = function(id: string): any
            assert(id == "p4pc.physsplit", "fixture requires no " .. id)
            return {id = id, version = "1.0.0"}
        end,
    },
    settings = {
        get = function(key: string): any return F.settings[key] end,
        set = function(key: string, value: any): (boolean, string?)
            F.settings[key] = value
            return true, nil
        end,
    },
    save = {
        register = function(spec: any)
            assert(F.save == nil, "one save block per mod")
            F.save = spec
        end,
    },
    ui = {
        detail = function(spec: any): any
            F.details[spec.key] = spec
            return {key = spec.key}
        end,
        sprite = function(image: string, rect: any): (any, string?)
            assert(image == "badge" and rect.x == 0 and rect.y == 0 and rect.w == 58 and rect.h == 21,
                "fixture has no sprite " .. image)
            if F.sprites >= F.spritePool then
                return nil, "no free overlay capacity"
            end
            F.sprites += 1
            return {width = rect.w, height = rect.h}, nil
        end,
        overlay = function(spec: any): (any, string?)
            local slot = if spec.context == "screen" then "screen" else "camp"
            if slot == "screen" then
                assert(F.screen == nil, "one screen overlay at a time")
                assert(spec.fade == nil and #spec.items >= 1 and #spec.items <= 4, "a screen overlay never fades")
            else
                assert(F.camp == nil, "one Camp overlay at a time")
                assert(spec.context == "camp" and spec.items[1].key == "badge" and spec.items[1].sprite ~= nil,
                    "the Camp badge overlay shows the badge sprite")
            end
            for _, entry in spec.items do
                assert(entry.text == nil or #entry.text <= 47, "overlay text over 47 glyphs")
            end
            F[slot] = spec
            local overlay = {}
            function overlay.set(self: any, item: string, text: string): boolean
                assert(F[slot] == spec, "overlay was already removed")
                for _, entry in spec.items do
                    if entry.key == item then entry.text = text end
                end
                return true
            end
            function overlay.show(self: any, item: string, visible: boolean)
                assert(F[slot] == spec, "overlay was already removed")
                for _, entry in spec.items do
                    if entry.key == item then entry.visible = visible end
                end
            end
            function overlay.remove(self: any)
                assert(F[slot] == spec, "overlay was already removed")
                F[slot] = nil
            end
            return overlay, nil
        end,
    },
}
