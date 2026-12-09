--!capability data.item_users@1
--!covers p4.data.edit
-- Who can equip a weapon, armor or accessory, changed in data.luau (`d.item(...).users.protagonist = true`) or data/edits.xml (`<item name= protagonist="true"/>`): the character bits of the item's category mask, which the Camp equipment list, the weapon store and the party's gear checks read. p4.data.item(...).users reads them (docs/modding/systems/data-and-edits.md).
--!example
p4.data.edit(function(d)
    local fan = d.item("Pieta")
    fan.users.protagonist = true
    fan.users.yukiko = false
end)
--!refuse
p4.data.edit(function(d) d.item("Pieta").users.protagonist = 1 end)
