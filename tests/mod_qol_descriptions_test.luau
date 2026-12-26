-- Headless driver for tests/mod_qol_descriptions_test.py. The Python side composes ONE chunk
-- from this file: the lines above the SLICE marker (a synthetic p4 memory over a skill table),
-- the real description generator cut out of mods/p4pc.qol/main.luau (shared read helpers,
-- the N40 constants and element/ailment/target helpers, every *_lines builder and skill_lines,
-- and valid_lines) in place of the marker, then the lines below it. No game and no retail bytes:
-- the skill table comes from the file named by the first argument.
--
-- File layout: u32 count, u32 rate byte count, count * 2 element bytes, count * 0x28 record bytes,
-- then the buff multiplier bytes (AICALC's 12-byte block: banks of -1/0/+1 percent).
local args = {...}
local image = read_file(args[1])
assert(image, "no skill table file")
local count, rateBytes = buffer.readu32(image, 0), buffer.readu32(image, 4)
local ELEMENTS_AT, RECORDS_AT, RATES_AT = 0x00100000, 0x00200000, 0x00300000
local regions: {{base: number, data: buffer}} = {}
local function region(base: number, offset: number, size: number)
    local data = buffer.create(size)
    buffer.copy(data, 0, image, offset, size)
    table.insert(regions, {base = base, data = data})
end
region(ELEMENTS_AT, 8, count * 2)
region(RECORDS_AT, 8 + count * 2, count * 0x28)
region(RATES_AT, 8 + count * 0x2A, rateBytes)
local words = buffer.create(0x60) -- the game's live table pointers 0x007644A4..
buffer.writeu32(words, 0x00, ELEMENTS_AT)
buffer.writeu32(words, 0x04, RECORDS_AT)
buffer.writeu32(words, 0x54, RATES_AT)
table.insert(regions, {base = 0x007644A4, data = words})
local function locate(address: number, size: number): (buffer?, number)
    for _, r in regions do
        if address >= r.base and address + size <= r.base + buffer.len(r.data) then return r.data, address - r.base end
    end
    return nil, 0
end
local sizes = {u8 = 1, i8 = 1, u16 = 2, i16 = 2, u32 = 4, i32 = 4}
local reader = {u8 = buffer.readu8, i8 = buffer.readi8, u16 = buffer.readu16, i16 = buffer.readi16,
    u32 = buffer.readu32, i32 = buffer.readi32}
p4 = {
    call = function() return 0x00400000 end,
    mem = {
        read = function(kind: string, address: number): number
            local data, at = locate(address, sizes[kind])
            return data and reader[kind](data, at) or 0
        end,
        read_bytes = function(address: number, size: number): buffer
            local out = buffer.create(size)
            local data, at = locate(address, size)
            if data then buffer.copy(out, 0, data, at, size) end
            return out
        end,
    },
}
if args[3] == "hard" then
    -- p4pc.hardmode as a companion: its family 6 factors, contract buff-factors version 1
    (p4 :: any).contract = {read = function(owner: string, name: string): (any, number?)
        assert(owner == "p4pc.hardmode" and name == "buff-factors")
        return {attackUp = 1.2, attackDown = 0.8, defenseUp = 0.8, defenseDown = 1.2, charge = 1.8}, 1
    end}
end
--@@SLICE@@
local style = args[2] or "Simple"
local reference = description_reference()
-- Power Tasuki's +0x24 overlaps an active spell ID. Use the fixture's Fire spell
-- to ensure this also fails when the synthetic table has no entry for spell 3.
local accessory = buffer.create(0x44)
table.insert(regions, {base = 0x00400000, data = accessory})
buffer.writeu8(accessory, 0, 2)
for _, value in {3, 2} do
    buffer.writeu16(accessory, 0x24, value)
    assert(accessory_lines(0x27C, style, reference) == nil, "stat accessory replaced retail text")
end
buffer.writeu16(accessory, 0x24, 0x1E7)
local passive = accessory_lines(1, style, reference)
assert(passive and passive[1] == "Fire dmg x1.25.", "missing accessory passive")

local function show(id: number)
    local lines = skill_lines(id, style, reference)
    if lines ~= nil and not valid_lines(lines) then lines = nil end
    emit(string.format("SKILL %d %s", id, lines and table.concat(lines, "|") or "-"))
end
for id = 0, count - 1 do show(id) end
for id = ACTIVE_SKILLS, 0x230 do show(id) end
