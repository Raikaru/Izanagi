--!capability data.item_property@1
--!covers p4.data.item p4.data.edit
-- A weapon's or armor's equipment property word, read through p4.data.item(...).property and set in data.luau (`d.item(...).property = 41`) or data/edits.xml (`<item property=/>`): which effect the retail game applies for the equipped item (stat bonuses, on-hit ailments, critical rate, counter chance, resists, Boosts). A row holds one word; boost = "fire" sets the Boost words among them (docs/modding/systems/data-and-edits.md).
--!example
p4.data.edit(function(d)
    d.item("Poison Claw").property = 0x2A
end)
local word: number? = p4.data.item("Poison Claw").property
--!refuse
p4.data.edit(function(d) d.item("Poison Claw").property = "poison" end)
