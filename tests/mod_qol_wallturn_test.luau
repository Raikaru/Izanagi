-- Headless driver for tests/mod_qol_wallturn_test.py (public issue 41). The Python side composes ONE
-- chunk from this file: the lines above the SLICE marker (a synthetic p4 with guest memory that
-- records every store, hook registration with enable/disable state, and log lines), the real
-- CAMERA WALL TURN block cut out of mods/p4pc.qol/main.luau in place of the marker (shared read
-- helpers and `touched`, then apply_wall_turn with its FldEvent_StepMoveToward and FldCameraSetDistance
-- hooks), then the lines below it. No game and no retail byte: the camera task and its data are made
-- up at the real offsets.
local STEP_MOVE = 0x00174E10   -- FldEvent_StepMoveToward(task), as in main.luau
local CAMERA_TURN = 0x0016E8E0 -- FldCameraSetDistance(cameraTask, degrees), as in main.luau
local memory: {[number]: number} = {} -- guest byte -> value; unwritten bytes read as 0
local stores: {string} = {}
local logged: {string} = {}
local hooks: {any} = {}
local refuseHooks = false -- @@REFUSE@@
local function put32(address: number, value: number)
    for i = 0, 3 do memory[address + i] = (value // (256 ^ i)) % 256 end
end
local function get32(address: number): number
    local value = 0
    for i = 3, 0, -1 do value = value * 256 + (memory[address + i] or 0) end
    return value
end
local function putf(address: number, value: number)
    local b = buffer.create(4)
    buffer.writef32(b, 0, value)
    put32(address, buffer.readu32(b, 0))
end
local function getf(address: number): number
    local b = buffer.create(4)
    buffer.writeu32(b, 0, get32(address))
    return buffer.readf32(b, 0)
end
p4 = {
    mem = {
        read = function(kind: string, address: number): number
            if kind == "u32" then return get32(address) end
            if kind == "f32" then return getf(address) end
            error("unexpected read kind " .. kind)
        end,
        write = function(kind: string, address: number, value: number)
            table.insert(stores, string.format("%s@%x", kind, address))
            if kind == "f32" then putf(address, value) else error("unexpected write kind " .. kind) end
        end,
    },
    hook = function(address: number, signature: string, when: string, callback: (any) -> ()): any
        if refuseHooks then error("hook refused for the test") end
        local sub: any = {address = address, signature = signature, when = when, callback = callback, enabled = true,
            enables = 0, disables = 0}
        function sub.enable(self: any) self.enabled = true self.enables += 1 end
        function sub.disable(self: any) self.enabled = false self.disables += 1 end
        table.insert(hooks, sub)
        return sub
    end,
    events = {on = function(_name: string, _handler: (any) -> ()): any
        local object: any = {}
        function object.enable(_self: any) end
        function object.disable(_self: any) end
        return object
    end},
    log = function(text: string) table.insert(logged, text) end,
}
--@@SLICE@@
if refuseHooks then
    -- a catalog that refuses the hooks (the second run): the setting stays inert and says so, never an error
    apply_wall_turn("Push in only")
    local said = false
    for _, line in logged do if string.find(line, "QOL_CAMERA_WALL unavailable", 1, true) then said = true end end
    emit(string.format("CASE refused-inert %s", (#hooks == 0 and said) and "ok" or "FAILED"))
    return
end

local TASK = 0x00400000 -- the camera task: data pointer at +0x38
local DATA = 0x00500000 -- its FldCameraData: remainingYaw at +0x2AC
local OWED = DATA + 0x2AC

-- the game's dispatch: every enabled "before" hook of the address runs ahead of the original
local function fire(address: number, args: {number}): {number}
    local context = {args = args}
    for _, sub in hooks do
        if sub.address == address and sub.enabled and sub.when == "before" then sub.callback(context) end
    end
    return context.args
end
local function setup(owed: number)
    memory = {}
    stores = {}
    put32(TASK + 0x38, DATA)
    putf(OWED, owed)
    putf(DATA + 0x294, 90) -- currentDistance, must stay untouched
end
-- what FldCameraTaskUpdate does around the setter: the turn the game applies, then remainingYaw -= correction
local function wall_step(correction: number): (number, number)
    local args = fire(CAMERA_TURN, {TASK, correction})
    local applied = args[2]
    putf(OWED, getf(OWED) - correction)
    return applied, getf(OWED)
end
local function allEnabled(on: boolean): boolean
    for _, sub in hooks do if sub.enabled ~= on then return false end end
    return true
end

local okRegistered = #hooks == 3 and hooks[1].address == STEP_MOVE and hooks[1].when == "before" and hooks[1].signature == "ip"
    and hooks[2].address == STEP_MOVE and hooks[2].when == "after" and hooks[2].signature == "ip"
    and hooks[3].address == CAMERA_TURN and hooks[3].when == "before" and hooks[3].signature == "vpf"
emit(string.format("CASE registered %s", okRegistered and "ok" or "FAILED"))
emit(string.format("CASE starts-disabled %s", allEnabled(false) and "ok" or "FAILED"))

-- 1. Retail (the default): the game's own turn and owed yaw, nothing hooked
apply_wall_turn("Retail")
setup(57.5)
local applied, owed = wall_step(3)
emit(string.format("CASE retail-untouched %s applied=%g owed=%g stores=%d", (allEnabled(false) and applied == 3 and owed == 54.5
    and #stores == 0) and "ok" or "FAILED", applied, owed, #stores))

-- 2. Push in only: the wall turn is nothing and the subtraction leaves nothing owed, with one store
apply_wall_turn("Push in only")
setup(57.5)
applied, owed = wall_step(3)
emit(string.format("CASE push-only-no-turn %s applied=%g owed=%g stores=%s", (allEnabled(true) and applied == 0 and owed == 0
    and #stores == 1 and stores[1] == string.format("f32@%x", OWED)) and "ok" or "FAILED", applied, owed, table.concat(stores, ",")))
emit(string.format("CASE distance-untouched %s", getf(DATA + 0x294) == 90 and "ok" or "FAILED"))
emit(string.format("CASE witness-line %s", (string.find(logged[#logged], "QOL_CAMERA_WALL push_only held_back=1 degrees=3", 1, true)
    ~= nil) and "ok" or "FAILED"))

-- 3. the opposite wall side, and a last step smaller than 3 degrees
setup(-57.5)
applied, owed = wall_step(-3)
local negative = applied == 0 and owed == 0
setup(1.25)
applied, owed = wall_step(1.25)
emit(string.format("CASE signs-and-last-step %s", (negative and applied == 0 and owed == 0) and "ok" or "FAILED"))

-- 4. player control (the held L1/R1 or stick turn inside FldEvent_StepMoveToward) is never touched,
-- even while yaw is owed; the next wall turn is held back again
setup(57.5)
fire(STEP_MOVE, {TASK})
local held = fire(CAMERA_TURN, {TASK, 1.25})
local heldStores = #stores
for _, sub in hooks do if sub.address == STEP_MOVE and sub.when == "after" then sub.callback({args = {TASK}}) end end
applied, owed = wall_step(3)
emit(string.format("CASE player-turn-untouched %s", (held[2] == 1.25 and heldStores == 0 and applied == 0 and owed == 0)
    and "ok" or "FAILED"))

-- 5. a zero angle (the camera's own reset), nothing owed, a null task and a null data pointer do nothing
setup(57.5)
local reset = fire(CAMERA_TURN, {TASK, 0})
setup(0)
local free = fire(CAMERA_TURN, {TASK, 3})
put32(TASK + 0x38, 0)
local nulled = fire(CAMERA_TURN, {TASK, 3})
local nothing = fire(CAMERA_TURN, {0, 3})
emit(string.format("CASE nothing-to-hold-back %s", (reset[2] == 0 and free[2] == 3 and nulled[2] == 3 and nothing[2] == 3
    and #stores == 0) and "ok" or "FAILED"))

-- 6. the same choice again does not re-enable; back to Retail disables every hook
local enables = hooks[3].enables
apply_wall_turn("Push in only")
local again = hooks[3].enables == enables
apply_wall_turn("Retail")
setup(57.5)
applied, owed = wall_step(3)
emit(string.format("CASE idempotent-and-back-to-retail %s", (again and allEnabled(false) and applied == 3 and owed == 54.5
    and #stores == 0) and "ok" or "FAILED"))

-- 7. an unknown stored choice reads as Retail
apply_wall_turn("Push in only")
apply_wall_turn("nonsense")
emit(string.format("CASE unknown-choice %s", allEnabled(false) and "ok" or "FAILED"))
