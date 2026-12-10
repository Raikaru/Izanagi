--!strict
-- FES-style weapons for Persona 4. In Persona 3 FES the hero can equip every weapon class, and four unique weapons
-- are "elemental": the weapon's own element is the element of its wielder's Attack, and a fixed "Strengthens <element>
-- attacks" effect multiplies that element's damage by 1.25 like a Boost skill, at the price of a lower hit rate. P4 keeps
-- the same two fields on its weapon rows (capability data.weapon_element) and who can equip a row in its category mask
-- (capability data.item_users). Setting (restart): weapon-effects (see mod.ini).
--   YU_ALL_ENABLED (below, no setting, on): Yu equips the fans, shields and revolvers of the whole party besides his
--           swords. Not boots (a Chie boots item is a whole Chie body model, which Yu would hold upside down), not
--           kunai (Yosuke's kunai only exist as left/right pairs; Yu's hand has no model for them and the screen goes
--           black) and not claws yet. With his own animations he would swing every class like a sword, so each class
--           he may take comes with a borrowed animation kit ([resource-animation] sections in mod.ini: he moves and
--           hits like the class owner while he holds one of its weapons; docs/modding/animations.md). The claws
--           stay Teddie's until the claws kit (Golden's animations) is declared.
--   FES elemental weapons, always on with the mod: the strongest weapon of its class without a property of its own
--   (so the Boost replaces nothing) below the final tier, by FES's class pairing:
--     Fire     El Caliente   sword     (Laevateinn, the FES flame)
--     Ice      The Ripper    claws     (Sabazios' gloves)
--     Electric Christ Mirror shield    (Mjolnir's blunt slot)
--     Wind     Pieta         fan       (Gae Bolg's reach)
-- Attack power, price and names stay as in the retail game; the hit rate falls to FES's 85%.
local FES_HIT = 85
local YU_ALL_ENABLED = true

local ELEMENTAL: { { id: number, expected: number, element: string } } = {
    { id = 28, expected = 302, element = "fire" },       -- El Caliente
    { id = 237, expected = 365, element = "ice" },       -- The Ripper
    { id = 172, expected = 382, element = "electric" },  -- Christ Mirror
    { id = 101, expected = 300, element = "wind" },      -- Pieta
}

-- Item ids of the weapon classes Yu may take (the rows a player can ever hold have attack above 1). Each range has its
-- animation kit in mod.ini (the same ids).
local YU_CLASSES: { { first: number, last: number } } = {
    { first = 77, last = 111 },   -- Yukiko's fans
    { first = 150, last = 182 },  -- Kanji's shields
    { first = 183, last = 216 },  -- Naoto's revolvers
}

p4.data.edit(function(d: P4DataEdit)
    if YU_ALL_ENABLED then
        for _, class in YU_CLASSES do
            for id = class.first, class.last do
                local current = p4.data.item(id)
                if current.kind == "weapon" and (current.attack :: number) > 1 then
                    d.item(id).users.protagonist = true
                end
            end
        end
    end
    for _, weapon in ELEMENTAL do
        local current = p4.data.item(weapon.id)
        -- Another mod (or a different disc) changed this row: leave it alone rather than guess.
        if current.kind ~= "weapon" or current.attack ~= weapon.expected or current.boost ~= nil then
            p4.log("fes-weapons: item " .. weapon.id .. " is not the expected retail weapon; skipped")
            continue
        end
        local item = d.item(weapon.id)
        item.element = weapon.element
        item.boost = weapon.element
        if (current.hit :: number) > FES_HIT then
            item.hit = FES_HIT
        end
    end
end)
