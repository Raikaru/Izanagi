--!strict
-- Authored mod-test input for tests/mod_fishing_game_test.py (public issue 50: the game crashed at the first
-- bite of the riverbank fishing minigame on Android). Once the card has loaded and the field is ready it warps
-- to the Samegawa riverbank (field 10, room 2) through the game's own field request; the walk script takes it
-- from there. Not shipped; not a retail asset.
local frame = 0
local loaded = false
local phase = "ready"
local waitUntil = 0
local function log(text: string) p4.log("FISHING f=" .. tostring(frame) .. " " .. text) end
p4.save.register({
    schema = 1, max_bytes = 16,
    snapshot = function(): P4SaveValue return nil end,
    load = function(value: P4SaveValue, origin: "load" | "reset") if origin == "load" then loaded = true end end,
})
p4.events.on("field_enter", function(e: P4FieldEnterEvent) log("EVENT field_enter " .. e.field .. ":" .. e.room) end)
local steps: { [string]: () -> () } = {}
steps.ready = function()
    if loaded and p4.scene.state().ready then
        local ok, why = p4.scene.warp({ field = 10, room = 2, entry = 0 })
        log("WARP ok=" .. tostring(ok) .. " why=" .. tostring(why))
        phase = "arrived"
        waitUntil = frame + 60
    end
end
steps.arrived = function()
    local s = p4.scene.state()
    if s.field == 10 and s.room == 2 and s.ready then
        log("ARRIVED field=10 room=2")
        phase = "done"
    end
    waitUntil = frame + 30
end
steps.done = function() end
p4.events.on("frame_start", function(e: P4FrameEvent)
    frame = e.frame
    if frame >= waitUntil then steps[phase]() end
end)
