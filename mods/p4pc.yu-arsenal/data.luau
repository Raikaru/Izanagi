--!strict
-- Wild Card Arsenal: Yu uses every weapon class. P4 gives each party member one weapon class and one animation set; Persona 3 FES
-- lets the hero use them all. Yu may equip the fans, shields, revolvers and claws of the whole party besides his swords. Not boots
-- (a Chie boots item is a whole Chie body model, which Yu would hold upside down) and not kunai (Yosuke's kunai only exist as
-- left/right pairs; Yu's hand has no model for them and the screen goes black). With his own animations he would swing every
-- class like a sword, so each class he may take comes with a borrowed animation kit ([resource-animation] sections in mod.ini: he
-- moves and hits like the class owner while he holds one of its weapons; docs/modding/animations.md). The fans, shields and
-- revolvers come from the player's disc; Teddie's claws need Golden's human Teddie (the player's own Golden install,
-- golden.install): a class whose kit cannot be cooked (no Golden install for the claws) is not given to Yu.
-- The weapon's physical type is the item's (Physical Split binds every weapon item, and the engine resolves it from the equipped
-- item of whoever attacks), so nothing here types the attack: with Physical Split on a revolver is Pierce, a shield Strike, a fan
-- Pierce and claws Slash in Yu's hands as in their owners'; without it every weapon is Physical, as in retail.
--
-- Only the retail rows below are edited, and a derived row copies its anchor's equip mask AFTER the data edits (at seal), so a mod
-- that derives weapons from these rows passes the permission on unless the row states its own category-mask: hard mode's CHARACTER
-- GEAR names its owner on every piece (tools/mods/hardmode_gear_gen.py), so Yu cannot equip Kanji's gear shield although its
-- anchor is a plain shield he can. Fusion Arts' forged weapons state none: the forged fan of a plain fan Yu can hold is Yu's too
-- (its id is outside the kit lists below, so he swings it with his own animations). The ids stay below the item floor (1536) on
-- purpose; the loop refuses to widen past it.

-- Item ids of the weapon classes Yu may take (the rows a player can ever hold have attack above 1). Each range has its
-- animation kit in mod.ini (the same ids) and is given to Yu only when p4.data.kit says the kit can be cooked.
local YU_CLASSES: { { first: number, last: number, kit: string } } = {
    { first = 77, last = 111, kit = "p4pc.yu-arsenal:yu-fans" },       -- Yukiko's fans
    { first = 150, last = 182, kit = "p4pc.yu-arsenal:yu-shields" },   -- Kanji's shields
    { first = 183, last = 216, kit = "p4pc.yu-arsenal:yu-revolvers" }, -- Naoto's revolvers
    { first = 217, last = 255, kit = "p4pc.yu-arsenal:yu-claws" },     -- Teddie's claws (kit from Golden's human Teddie)
}
local RETAIL_ITEMS = 1536 -- derived and mod-added items start here

p4.data.edit(function(d: P4DataEdit)
    for _, class in YU_CLASSES do
        assert(class.last < RETAIL_ITEMS, "the arsenal only edits retail item rows")
        -- Only a class whose animation kit can be cooked from this player's own files (the claws need their Golden
        -- install): with his own animations Yu would swing it like a sword.
        if not p4.data.kit(class.kit) then
            p4.log("yu-arsenal: " .. class.kit .. " is not available; Yu cannot equip items " .. class.first .. "-" .. class.last)
            continue
        end
        for id = class.first, class.last do
            local current = p4.data.item(id)
            if current.kind == "weapon" and (current.attack :: number) > 1 then
                d.item(id).users.protagonist = true
            end
        end
    end
end)
