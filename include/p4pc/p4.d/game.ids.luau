--!capability game.ids@1
-- p4.game.item_id: the id the running game uses for an item id this mod declares (docs/golden_mode/README.md, "Mods in Golden mode"). The same number in PS2 mode; in Golden mode an item declared at 1536 or above sits 1024 higher, above Golden's own items. Scripts that name a mod item by a literal number pass it through here; rows from p4.data and events already carry the game's ids.
--!in p4.game
item_id: (declared: number) -> number,
--!example
local ward: number = p4.game.item_id(1700)
--!refuse
local bad: string = p4.game.item_id(1700)
p4.game.item_id("1700")
