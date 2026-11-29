-- Synthetic provider for the actual Golden script; no game or retail data.
FIXTURE = {
    scene = {ready = true, context = "field", field = 8, room = 2},
    x = -594, z = -813, day = 145, slot = 3, pressed = false, passes = 0,
    status = nil, pages = {}, events = {}, opened = 0, active = nil, save = nil,
    request = "idle", detail = "", teaches = 0, slotSkill = 0, replaceResult = 1,
    addResult = 1, persona = 1, level = 20, bankLoaded = true, bankShort = false, passAllowed = true, hold = nil,
    -- Rise's songs: the end of battle (battle state, party list, units), the navigator flag, the navigator
    -- Personas' skills and the game calls the script makes (every heal is recorded).
    hooks = {}, battle = 0x1000, result = 1, flag = 1, nodes = {0x2000, 0x3000, 0x4000}, units = {0x5000, 0x6000, 0x7000},
    dead = {[0x6000] = true}, maxHp = {[0x5000] = 200, [0x7000] = 155}, maxSp = {[0x5000] = 87, [0x7000] = 40},
    rise = {}, teddie = {}, heals = {},
    -- Rank skills (a late save): every member's Persona present, the rank every Social Link has reached, and
    -- the interpreter units one callback and one frame used (the game allows 4096 and 8192 of them).
    others = false, rankValue = 1, refreshes = 0, resumeAt = 0, frameStart = 0, maxCallback = 0, maxFrame = 0,
    -- What the game charges for a page refresh beyond the script's own safepoints (about ten units, measured on
    -- a late save: a waiting grant cost 178 units with eight refreshes, 92 without), and the units so spent.
    refreshCost = 10, spent = 0, spentAtResume = 0, spentAtFrame = 0,
}
local f = FIXTURE
local source = buffer.create(4 + 36 + 16 + 7 * 20)
buffer.writeu32(source, 0, 1)
buffer.writestring(source, 4, "cmpPsSkillAddTable.ctd")
buffer.writeu32(source, 36, 16 + 7 * 20)
buffer.writeu32(source, 40, 7 * 20)
buffer.writeu32(source, 44, 7)
buffer.writeu16(source, 56, 1)
local party = buffer.create(0x26E)
buffer.writeu8(party, 4, 5)
buffer.writei8(party, 5, 1)
buffer.writeu16(party, 6, 9)
local shortParty = buffer.create(8)
-- event/cmm.bin with its rank skill table: after an 8-byte header, a u16 member, a u16 rank and a u32 skill per row
-- (members 2..8 at ranks 2, 4, 6, 8 and 10), ended by a zero row.
local ranks = buffer.create(4 + 36 + 8 + 35 * 8 + 8)
buffer.writeu32(ranks, 0, 1)
buffer.writestring(ranks, 4, "cmmRankUpSkillTable.dat")
buffer.writeu32(ranks, 36, 8 + 35 * 8 + 8)
for member = 2, 8 do
    for step = 1, 5 do
        local at = 40 + 8 + ((member - 2) * 5 + step - 1) * 8
        buffer.writeu16(ranks, at, member)
        buffer.writeu16(ranks, at + 2, step * 2)
        buffer.writeu32(ranks, at + 4, 100 + member * 10 + step)
    end
end
p4 = {
    settings = {get = function(key) return key == "bike_rides" or key == "songs" or key == "rank_skills" end},
    budget = function()
        return math.min(4096 - (safepoints() - f.resumeAt + f.spent - f.spentAtResume),
            8192 - (safepoints() - f.frameStart + f.spent - f.spentAtFrame))
    end,
    hook = function(address, _signature, phase, callback)
        local sub = {address = address, phase = phase, callback = callback, enabled = true}
        function sub:disable() self.enabled = false end
        function sub:enable() self.enabled = true end
        table.insert(f.hooks, sub)
        return sub
    end,
    describe = function(_) return {signature = "i"} end,
    log = function(_) end,
    contract = {publish = function(...) end},
    call = function(address, ...)
        if address == 0x0010CC20 then f.teaches += 1; return f.addResult end
        if address == 0x0010CD70 then return f.replaceResult end
        if address == 0x00106330 then return f.flag end
        if address == 0x00107AC0 then return f.rankValue end
        if address == 0x002428F0 then return if f.dead[select(2, ...)] then 1 else 0 end
        if address == 0x00231F80 then return f.maxHp[select(2, ...)] or 0 end
        if address == 0x00232290 then return f.maxSp[select(2, ...)] or 0 end
        if address == 0x002325A0 then table.insert(f.heals, {"hp", select(2, ...), select(3, ...)}); return 1 end
        if address == 0x00232610 then table.insert(f.heals, {"sp", select(2, ...), select(3, ...)}); return 1 end
        return 1
    end,
    u64 = function(...) return 1 end,
    calendar = {
        pass = function()
            f.passes += 1
            if f.hold then return false, f.hold end
            if not f.passAllowed then return false, "busy" end
            f.request = "requested"
            return true
        end,
        hold = function() return f.hold end,
    },
    tables = {
        source = function(_, name) return if name == "event/cmm.bin" then ranks else source end,
        bank = function() return {bytes = if f.bankLoaded then 0x26E else nil} end,
        stock = function() return if f.bankShort then shortParty else party end,
    },
    save = {register = function(spec) f.save = spec end},
    events = {on = function(_, callback)
        local sub = {callback = callback, enabled = true}
        function sub:disable() self.enabled = false end
        function sub:enable() self.enabled = true end
        table.insert(f.events, sub)
        return sub
    end},
    ui = {
        page = function(spec)
            -- The game only advances the page's revision; the cost is charged to the callback.
            function spec:refresh()
                f.refreshes += 1
                f.spent += f.refreshCost
            end
            function spec:open() f.opened += 1; f.active = self.key end
            f.pages[spec.key] = spec
            return spec
        end,
        active = function() return f.active end,
        status = function(rows, _) f.status = if rows then rows[1] else nil end,
        close = function() f.active = nil end,
        back = function() end,
    },
    scene = {
        state = function()
            local state = table.clone(f.scene)
            if f.active then state.ready = false end
            return state
        end,
        player_position = function()
            if not f.scene.ready or f.active then return nil, nil end
            return f.x, f.z
        end,
        status = function() return f.request, f.detail end,
    },
    input = {action = function(_) local p = f.pressed; f.pressed = false; return false, p end},
    mem = {read = function(_, address)
        if address == 0x00797B7A then return f.day end
        if address == 0x00797B7C then return f.slot end
        if address == 0x00764538 then return 1 end
        if address == 0x00796D94 + 2 * 0x88 + 2 then return f.persona end
        for member = 3, 8 do
            if address == 0x00796D94 + member * 0x88 + 2 then return if f.others then f.persona else 0 end
        end
        if address == 0x00796D94 + 2 * 0x88 + 4 then return f.level end
        if address == 0x00796D94 + 2 * 0x88 + 0x0C then return f.slotSkill end
        for slot = 1, 8 do
            if address == 0x00796D94 + 5 * 0x88 + 0x0C + (slot - 1) * 2 then return f.rise[slot] or 0 end
            if address == 0x00796D94 + 8 * 0x88 + 0x0C + (slot - 1) * 2 then return f.teddie[slot] or 0 end
        end
        if address == 0x0076449C then return f.battle end
        if f.battle ~= 0 and address == f.battle + 0x1C then return f.result end
        if f.battle ~= 0 and address == f.battle + 0x178 then return f.nodes[1] or 0 end
        for index, node in f.nodes do
            if address == node + 0xA64 then return f.units[index] or 0 end
            if address == node + 0xA6C then return f.nodes[index + 1] or 0 end
        end
        return 0
    end, read_string = function() return "SKILL" end},
    clock = {wall = function() return 0 end},
}
function FIXTURE.tick()
    f.frameStart, f.spentAtFrame = safepoints(), f.spent
    for _, sub in f.events do
        if sub.enabled then
            f.resumeAt, f.spentAtResume = safepoints(), f.spent
            sub.callback({})
            f.maxCallback = math.max(f.maxCallback, safepoints() - f.resumeAt + f.spent - f.spentAtResume)
        end
    end
    f.maxFrame = math.max(f.maxFrame, safepoints() - f.frameStart + f.spent - f.spentAtFrame)
    f.pressed = false
end
