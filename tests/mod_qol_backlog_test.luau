-- Headless driver for tests/mod_qol_backlog_test.py (public issue 37). The Python side composes ONE
-- chunk from this file: the lines above the SLICE marker (a synthetic p4 whose memory enforces the
-- real allowlist's retail window, 0x00100000..0x01FFFFFF, and records hooks, subscriptions and log
-- lines), the real Q2 DIALOGUE BACKLOG capture cut out of mods/p4pc.qol/main.luau in place of the
-- marker (shared read helpers and job scheduler, decode_bytes, speaker_bytes, backlog_hook), then
-- the lines below it: synthetic message windows laid out as the game's itfMes objects are. No
-- game and no retail byte: every name and page below is made up.
local ALLOWED_BEGIN, ALLOWED_END = 0x00100000, 0x02000000
local ERROR_TEXT = "guest range is outside the mod memory allowlist"
local memory: {[number]: number} = {} -- guest byte -> value; unwritten bytes read as 0
local logged: {string} = {}
local frameHandlers: {(any) -> ()} = {}
local function admit(address: number, size: number)
    if address < ALLOWED_BEGIN or address + size > ALLOWED_END then error(ERROR_TEXT, 2) end
end
local function put8(address: number, value: number) memory[address] = value % 256 end
local function put16(address: number, value: number) put8(address, value) put8(address + 1, value // 256) end
local function put32(address: number, value: number) put16(address, value % 65536) put16(address + 2, value // 65536) end
local function putz(address: number, text: string)
    for i = 1, #text do put8(address + i - 1, string.byte(text, i)) end
    put8(address + #text, 0)
end
local function get(address: number, size: number): number
    local value = 0
    for i = size - 1, 0, -1 do value = value * 256 + (memory[address + i] or 0) end
    return value
end
local sizes = {u8 = 1, i8 = 1, u16 = 2, i16 = 2, u32 = 4, i32 = 4}
local function subscription(): any
    local object: any = {}
    function object.enable(_self: any) end
    function object.disable(_self: any) end
    return object
end
p4 = {
    mem = {
        read = function(kind: string, address: number): number
            admit(address, sizes[kind])
            local value = get(address, sizes[kind])
            if kind == "i16" and value >= 0x8000 then value -= 0x10000 end
            if kind == "i32" and value >= 0x80000000 then value -= 0x100000000 end
            return value
        end,
        read_bytes = function(address: number, size: number): buffer
            admit(address, size)
            local out = buffer.create(size)
            for i = 0, size - 1 do buffer.writeu8(out, i, memory[address + i] or 0) end
            return out
        end,
    },
    events = {on = function(_name: string, handler: (any) -> ()): any
        table.insert(frameHandlers, handler)
        return subscription()
    end},
    log = function(text: string) table.insert(logged, text) end,
}
--@@SLICE@@
local WINDOW = 0x00400000 -- the window object of handle 3
local RECORD = 0x00500000 -- the bank record: count +0x18, directory +0x20, then names pointer and count
local NAMES = 0x00510000 -- the bank's table of name pointers
local PAGES = 0x00520000
local HANDLE = 3
local DIALOGS = 0x00600000 -- 0x40 bytes per dialog

local function dialog(index: number, speaker: number, page: number): number
    local at = DIALOGS + index * 0x40
    putz(at, string.format("MSG_%03d", index))
    put16(at + 0x18, 1)
    put16(at + 0x1A, speaker)
    put32(at + 0x1C, page)
    put32(RECORD + 0x20 + index * 8, 0) -- kind 0: a message
    put32(RECORD + 0x24 + index * 8, at)
    return at
end

local function bank(count: number, names: number)
    put32(WINDOW_OBJECTS + HANDLE * 0x20, WINDOW)
    put32(WINDOW + 4, RECORD)
    put32(RECORD + 0x18, count)
    put32(RECORD + 0x20 + count * 8, NAMES)
    put32(RECORD + 0x24 + count * 8, names)
end

local function say(index: number)
    backlog_hook({args = {HANDLE, index, 0, 0}} :: any)
    for _ = 1, 8 do
        local handler = frameHandlers[1]
        if handler then handler({}) end
    end
end

local function check(label: string, speaker: string?, text: string)
    local entry = backlog.entries[#backlog.entries]
    local ok = entry ~= nil and entry.text == text and (speaker == nil or entry.speaker == speaker)
    emit(string.format("CASE %s %s speaker=%s text=%s", label, ok and "ok" or "FAILED",
        entry and entry.speaker or "-", entry and entry.text or "-"))
end

bank(8, 1)
putz(NAMES + 0x100, "Igor")
put32(NAMES, NAMES + 0x100)
putz(PAGES, "The fusion has created a different result.")
putz(PAGES + 0x100, "Omoikane has been born.")

-- 1. a name-table speaker is still named from the table
dialog(0, 0, PAGES)
say(0)
check("table-speaker", "Igor", "The fusion has created a different result.")

-- 2. the Velvet Room's speaker is slot 1 of the window object (0x8001), here the Persona's name;
-- the old code read names + 0x8001 * 4 (garbage, here a pointer outside the allowlist) and failed
putz(0x00540000, "Omoikane")
put32(WINDOW + 0x94 + 1 * 4, 0x00540000)
put32(NAMES + 0x8001 * 4, 0x04012345)
dialog(1, 0x8001, PAGES + 0x100)
say(1)
check("slot-speaker", "Omoikane", "Omoikane has been born.")

-- 3. the same speaker with a slot that holds an unreadable pointer: the message is kept, unnamed
put32(WINDOW + 0x94 + 1 * 4, 0x04000100)
dialog(2, 0x8001, PAGES + 0x100)
say(2)
check("slot-unreadable", "", "Omoikane has been born.")

-- 4. an unset slot, a slot past the window's 32, and no speaker at all
put32(WINDOW + 0x94 + 1 * 4, 0)
dialog(3, 0x8001, PAGES)
say(3)
check("slot-unset", "", "The fusion has created a different result.")
dialog(4, 0x8000 + 32, PAGES)
say(4)
check("slot-past-end", "", "The fusion has created a different result.")
dialog(5, 0xFFFF, PAGES)
say(5)
check("no-speaker", "", "The fusion has created a different result.")

-- 5. an index past the bank's one name: no read past the table
put32(NAMES + 5 * 4, 0x04000200)
dialog(6, 5, PAGES)
say(6)
check("index-past-names", "", "The fusion has created a different result.")

-- 6. a name in the last bytes of retail RAM: the 48-byte copy is refused, the short one is read
putz(0x01FFFFF0, "Margaret")
put32(NAMES + 4, 0x01FFFFF0)
bank(8, 2)
dialog(7, 1, PAGES)
say(7)
check("name-at-ram-end", "Margaret", "The fusion has created a different result.")

-- 7. a page pointer outside the allowlist: this message is skipped and logged, never fatal,
-- and the next one is still captured
dialog(0, 0, 0x04000300)
local before = #backlog.entries
say(0)
emit(string.format("CASE bad-page %s entries=%d", #backlog.entries == before and "ok" or "FAILED", #backlog.entries))
dialog(0, 0, PAGES)
say(0)
check("after-bad-page", "Igor", "The fusion has created a different result.")
local skipped = 0
for _, line in logged do if string.find(line, "QOL_BACKLOG_SKIPPED", 1, true) then skipped += 1 end end
emit(string.format("SKIPPED %d", skipped))
