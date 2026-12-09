--!capability data.weapon_element@1
--!covers p4.data.item p4.data.edit
-- A weapon's attack element and element Boost, read through p4.data.item and changed on any weapon, retail or added, in data.luau (`d.item(...).element`, `.boost`) or data/edits.xml (`<item element= boost=/>`): a weapon-using skill such as Attack takes the weapon's element, and the Boost multiplies that element's damage by 1.25 like the Boost skills (docs/modding/systems/data-and-edits.md).
--!example
p4.data.edit(function(d)
    local sword = d.item("Masakado's Katana")
    sword.element = "fire"
    sword.boost = "fire"
end)
local weapon: P4Item = p4.data.item("Masakado's Katana")
local element: string? = weapon.element
--!refuse
p4.data.edit(function(d) d.item("Masakado's Katana").boost = 5 end)
