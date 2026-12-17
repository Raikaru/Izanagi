-- Setup chunk for tests/mod_qol_budget_test.py (public issue 52). It defines the synthetic p4 the REAL
-- mods/p4pc.qol/main.luau is then loaded against, in the same VM, by the next chunk: a sparse guest memory,
-- native-call stubs, recorded event handlers, hooks, pages and logs, and the settings the Python side
-- generated from mod.ini (the next-but-one chunk). No game and no retail byte: every record is made up.
-- The VM counts interrupts as the game's interpreter budget does (safepoints()).
-- The game's p4 functions are native: they cost the mod's interpreter no safepoints, while these Lua stand-ins do (their
-- own entry, the helpers they call). Every stub is wrapped to add what it spent to `overhead`, which the cases subtract,
-- so what is measured is the mod's own code.
overhead = 0
local inside = 0 -- stubs calling stubs: only the outermost one adds its span
local function metered(fn: any): any
    return function(...: any): (any, any)
        local before = safepoints()
        inside += 1
        local first, second = fn(...)
        inside -= 1
        if inside == 0 then overhead += safepoints() - before + 1 end
        return first, second
    end
end
local function meter(group: any)
    for name, member in group do
        if type(member) == "function" then group[name] = metered(member) end
    end
end
local sizes = {u8 = 1, i8 = 1, u16 = 2, i16 = 2, u32 = 4, i32 = 4}
memory = {} :: {[number]: number} -- guest byte -> value; unwritten bytes read as 0
logged = {} :: {string}
handlers = {} :: {[string]: {{fn: (any) -> (), on: boolean}}}
hooks = {} :: {any}
pages = {} :: {any}
details = {} :: {[string]: any}
natives = {} :: {[number]: (...any) -> any} -- guest function address -> stub
settingValues = {} :: {[string]: any}
allocated = 0x00800000

function put8(address: number, value: number) memory[address] = value % 256 end
function put16(address: number, value: number) put8(address, value) put8(address + 1, value // 256) end
function put32(address: number, value: number) put16(address, value % 65536) put16(address + 2, value // 65536) end
function get(address: number, size: number): number
    local value = 0
    for i = size - 1, 0, -1 do value = value * 256 + (memory[address + i] or 0) end
    return value
end
local function subscription(entry: any): any
    local object: any = {}
    object.enable = metered(function(_self: any) entry.on = true end)
    object.disable = metered(function(_self: any) entry.on = false end)
    return object
end
p4 = {
    version = function(): number return 1 end,
    has = function(_name: string): boolean return true end,
    log = function(text: string) table.insert(logged, text) end,
    mem = {
        read = function(kind: string, address: number): number
            local size = sizes[kind]
            local value = get(address, size)
            if kind == "i16" and value >= 0x8000 then value -= 0x10000 end
            if kind == "i32" and value >= 0x80000000 then value -= 0x100000000 end
            return value
        end,
        read_bytes = function(address: number, size: number): buffer
            local out = buffer.create(size)
            for i = 0, size - 1 do buffer.writeu8(out, i, memory[address + i] or 0) end
            return out
        end,
        read_string = function(address: number, size: number): string
            local out = {}
            for i = 0, size - 1 do
                local byte = memory[address + i] or 0
                if byte == 0 then break end
                table.insert(out, string.char(byte))
            end
            return table.concat(out)
        end,
        write = function(kind: string, address: number, value: number)
            local size = sizes[kind]
            for i = 0, size - 1 do put8(address + i, (value // 2 ^ (8 * i)) % 256) end
        end,
        write_bytes = function(address: number, bytes: buffer)
            for i = 0, buffer.len(bytes) - 1 do put8(address + i, buffer.readu8(bytes, i)) end
        end,
        alloc = function(size: number): any
            local at = allocated
            allocated += (size + 15) // 16 * 16
            return {address = at, size = size, free = metered(function(_self: any) end)}
        end,
    },
    call = function(address: number, _signature: string, ...: any): any
        local native = natives[address]
        if native then return native(...) end
        return 0
    end,
    settings = {
        get = function(key: string): any return settingValues[key] end,
        set = function(key: string, value: any) settingValues[key] = value end,
    },
    events = {on = function(name: string, fn: (any) -> ()): any
        local entry = {fn = fn, on = true}
        handlers[name] = handlers[name] or {}
        table.insert(handlers[name], entry)
        return subscription(entry)
    end},
    hook = function(address: number, signature: string, phase: string, fn: (any) -> ()): any
        local entry = {address = address, signature = signature, phase = phase, fn = fn, on = true}
        table.insert(hooks, entry)
        return subscription(entry)
    end,
    ui = {
        page = function(definition: any): any
            local page: any = {definition = definition}
            page.refresh = metered(function(_self: any) end)
            page.open = metered(function(_self: any) end)
            table.insert(pages, page)
            return page
        end,
        detail = function(definition: any): any
            local page: any = {definition = definition}
            page.refresh = metered(function(_self: any) end)
            page.open = metered(function(_self: any) end)
            details[definition.key] = page
            return page
        end,
        active = function(): any return nil end,
        status = function(): any return 0 end,
    },
    input = {action = function(_name: string): (boolean, boolean) return false, false end},
    save = {register = function(_definition: any) end},
}
-- A frame: every enabled frame_start handler is one callback, charged on its own and against the flip.
function runCallback(fn: (any) -> (), argument: any): number
    local before, spent = safepoints(), overhead
    fn(argument)
    return safepoints() - before - (overhead - spent)
end

-- A made-up Persona table the mod reads at startup (names, arcana, base levels) and a compendium of
-- registered records, so the pages that list them have rows. Ids 1..200, names "P001".."P200".
PERSONA_NAMES, PERSONA_TABLE, COMPENDIUM = 0x00764530, 0x007644C4, 0x007981CC
ROSTER = 0x00797F8C
do
    local names, table_ = 0x00900000, 0x00910000
    put32(PERSONA_NAMES, names)
    put32(PERSONA_TABLE, table_)
    put32(0x007644A8, 0x00920000) -- SKILL.TBL (all-zero records): the heal-skill scan waits for it
    for id = 1, 200 do
        local name = string.format("P%03d", id)
        for i = 1, #name do put8(names + id * 17 + i - 1, string.byte(name, i)) end
        put8(table_ + id * 0x0E + 2, 1 + id % 21)
        put8(table_ + id * 0x0E + 3, 1 + (id * 7) % 90)
    end
end
function putPersona(slot: number, id: number, level: number)
    local at = ROSTER + slot * 0x30
    put16(at, 1)
    put16(at + 2, id)
    put8(at + 4, level)
end
function register(id: number)
    put16(COMPENDIUM + id * 0x30, 1)
end
-- The game's fusion calculators as the mod calls them: fclFusePair (003124a0) and fclFuseTriple (003127e0) fill
-- the scratch record (result id +2, level +4) and return the kind (0 none, 1 plain, 2 special). Made-up arithmetic;
-- every combination fuses, the worst case for the mod's own bookkeeping.
natives[0x003124A0] = function(out: number, a: number, b: number): number
    put16(out + 2, 1 + (a * 31 + b * 17) % 190)
    put8(out + 4, 1 + (a + b) % 90)
    return (a + b) % 11 == 0 and 2 or 1
end
natives[0x003127E0] = function(out: number, p1: number, p2: number, p3: number): number
    local a, b, c = get(p1 + 2, 2), get(p2 + 2, 2), get(p3 + 2, 2)
    put16(out + 2, 1 + (a * 13 + b * 29 + c * 7) % 190)
    put8(out + 4, 1 + (a + b + c) % 90)
    return (a + b + c) % 13 == 0 and 2 or 1
end
-- The compendium's price quote pieces (buffed stat, discount).
natives[0x001099F0] = function(record: number, stat: number): number return 20 + stat + record % 7 end
natives[0x003026C0] = function(_id: number, price: number): number return price end

meter(p4)
meter(p4.mem)
meter(p4.settings)
meter(p4.ui)
meter(p4.input)
meter(p4.save)
meter(p4.events)
for address, native in natives do natives[address] = metered(native) end

-- The startup budget is measured from here to the end of the mod's top level.
setupEnd = safepoints()
