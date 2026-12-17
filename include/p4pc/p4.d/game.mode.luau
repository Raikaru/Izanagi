--!capability game.mode@1
-- p4.game.mode: which game the process runs, "ps2" (the disc's tables and scripts) or "golden" (the player's Golden install); fixed for the whole run. Ids a mod declares are the same in both modes; use this to pick per-mode data such as tuning numbers.
--!in p4.game
mode: () -> string,
--!example
local mode: string = p4.game.mode()
if p4.has("game.mode") and p4.game.mode() == "golden" then
    p4.log("running on Golden rows")
end
--!refuse
local mode: number = p4.game.mode()
p4.game.mode("golden")
