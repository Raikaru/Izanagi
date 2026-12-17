# The shops in Golden mode: where they are, what the PS2 shop UI loads, and the four message banks rebuilt from Golden's

Status: **read in Golden's field scripts (`field/script/f008.bf`, `f020.bf`, `f031.bf`), in the PS2 executable's file table, in the owner's PS2 disc files and in Golden's `facility/item.arc` / `facility/weapon.arc`; implemented (`src/platform/golden/golden_ps2_packs.c` `p4_golden_shop_msg_to_ps2`, the four routes in `golden_cpk_vfs.c`, `tests/golden_ps2_packs_test.c` `test_shop`) and witnessed hidden on the owner PC** (section 5). Before the change **no shop opened in Golden mode**: the PS2 shop task asked the VFS for `FACILITY/MES/ISHOP_MESSAGE.BMD`, which Golden has under another name, was refused, and the task retried the load every frame (more than 2,000 refusals in one run) while the player stood frozen in the shop scene.

## 1. Where Golden sells things (and where it does not)

The shop commands of Golden's BF scripts are **73** (Daidara, the equipment shop) and **74** (Shiroku Store, the item shop); no other script in the 936 installed field and event scripts calls them except the TV-world shop:

| script | procedure | what |
|---|---|---|
| `f008.bf` | `equip_shop` (index 42) | **Daidara Metalworks**, Shopping District South (8, 2), area 3403 (x -783..-425, z -3241..-2895, face target x -783 z -3068: the player must face west) |
| `f008.bf` | `item_shop` (index 43) | **Shiroku Store**, same field, area 3404 (x -766..-408, z -5314..-5060) |
| `f020.bf`, `f031.bf` | `return_to_shop` | Teddie's shop in the TV world (73 then 74) |
| `f008.bf` | `bookstore` (command 128) | the book store (a separate facility) |

**Junes has no item shop in Golden's scripts**: `f009.bf` (Junes) holds `call_lmap`, `go_foodcourt`, the elevator and the dated `eve_*` events only; the NPC at Junes (9, 4) position (383, -281) is a housewife (GoldenStageA-19), not a counter. The consumables of the first month are bought at **Shiroku Store** (Shopping District South (8, 2), the door area around z -5200); weapons, armour and accessories at **Daidara** (z about -3070). Both procedures start with a day / time check (`COMM 64`) and a message when it fails; the 4/19 after-school slot of the witnesses is open.

Golden's handlers of 73 and 74 (`P4G.exe` `0x5FF720`, `0x5FF780`) start the facility 14 / 15 (`0x795D50(id, 5, 0)`) and wait for its task; the port's PS2 handlers start the PS2 shop UI (`fclShopCreate`, task `Y_FclShopMainProc`) instead, which draws the same menus from the PS2 files below.

## 2. What the PS2 shop UI loads

| PS2 file (`FACILITY/`) | role | Golden source | state |
|---|---|---|---|
| `MES/ISHOP_MESSAGE.BMD` (711 B, 5 records) | Shiroku's greeting, buy and new-stock lines | `item.arc::msg_item.bmd` | **rebuilt** (this change) |
| `MES/ISHOPTALKMSG.BMD` (27 records `ISHOP_TALK001..027`) | her talks | `msg_item.bmd` (`ISHOP_TALK001..034`) | **rebuilt** |
| `MES/WSHOPTALKMSG.BMD` (32 records) | Daidara's talks, community talks, crafting lines | `weapon.arc::msg_weapon.bmd` | **rebuilt** |
| `MES/FCL_DIALOG_MSG.BMD` (14 records) | the generic shop lines (`Y_FCLSHOP_*`), Daidara's greetings; also loaded by the 04/17 event | `msg_weapon.bmd` | **rebuilt** (was the unrelated market bank `msg_market.bmd`) |
| `MES/FACILITYTALK.BMD` (15 records, lowercase `ishop_mes001`..) | short shop lines | none found | not requested in the witnessed paths |
| `46SHOP_SPR01.SPR` (20 textures, 90 sprites) | the item shop's logo, sign, plates, prompts, digits, ornaments | `item.arc::46shopx2.spr` (2.9 MB, 6 textures, 49 sprites) + the camp sheet + Golden's font | **filled** (section 7) |
| `METAL_001.SPR` (14 textures, 144 sprites) | Daidara's logo, plates, stat labels, gems, kanji, captions, prompts | `weapon.arc::shop_daidarax2.spr` (7 textures, 106 sprites) + the camp and shop sheets + Golden's font | **filled** (section 7) |

The labels of the PS2 banks are the same strings as Golden's (`ISHOP_MSG_EITHER`, `ISHOP_ADDNEW`, `SPECIAL_SELL`, `ISHOP_HELLO`, `Y_FCLSHOP_*`, `WSHOP_*`); the one exception is `ISHOP_BUY_MSG`, which Golden calls `ISHOP_BUY_MSG2`. The PS2 code reads records by index, so each bank is rebuilt in the **PS2 record order** with the PS2 speaker table (`Old Lady Shiroku`; `Old Man Daidara`; Daidara plus a blank plate for `FCL_DIALOG_MSG.BMD`) and the PS2 speaker index of every record (65535 for the buy and sell lines), exactly as the Velvet Room banks are (`velvet-room-golden-vs-ps2.md`, `build_ps2_bank`). The record bytes are Golden's: its text, its control codes, its page pointers rebased. `ISHOP_MESSAGE.BMD` comes out at the PS2's 711 bytes, `FCL_DIALOG_MSG.BMD` at 1,975 (PS2 1,979: the relocation stream is regenerated one word per step).

## 3. The stock

The stock is not a script: both Golden facility scripts (`item.bf`, `weapon.bf`) are empty stubs (`item_init`, `item_buy`, ... of three words). The PS2 UI builds the list from the item table (`datItemAvailableMonth` / `Day`, the moon gates, the price at `+0x34`), and Golden's `itemtbl.bin` rows have the same layout. On 4/19 the Shiroku list is, in the order the port shows it (the order of `p4_golden_item_sort`): **Revival Bead 1,950, Stimulant 450, Goho-M 950, Vanish Ball 950, Firecracker 450, Ice Cube 450, Pinwheel 450, Ball Lightning 450, Medicine 850 (item `0x302`), Value Medicine 1,900**, which are exactly the consumables whose availability date is 4/1 or 4/18 (the table has `Peach Seed 50` and `Soul Drop 50` from 3/31: those are drops, not stock). Ointment, the 5/18 items and the 6/5 items follow their dates.

## 4. Implementation

`p4_golden_shop_msg_to_ps2(which, golden, size, ...)` in `golden_ps2_packs.c` (four pick tables generated from the disc files by label, the PS2 speaker values and names; `build_ps2_bank` of the Velvet Room; a label Golden lacks refuses by name); `golden_cpk_vfs.c` routes `FACILITY/MES/ISHOP_MESSAGE.BMD` and `ISHOPTALKMSG.BMD` to `facility/item.arc/msg_item.bmd` and `WSHOPTALKMSG.BMD` and `FCL_DIALOG_MSG.BMD` to `facility/weapon.arc/msg_weapon.bmd`; the converted banks pass the BMD message gate like the Velvet banks.

## 5. Witnesses (hidden, owner PC, G18D1 save, 4/19 after school)

Walker: the town map (Square, Shopping District), `skipfield:8:2`, `plan:on`, walk to the door and Cross.

* **Shiroku** (runs `G27s1b`, `G27s3a`, `G27s4a`, `G27s5a`): `procedure start <item_shop>`, the shop interior (field 8 room 6) loads, `Old Lady Shiroku: We received some new merchandise.` / `Please buy a lot.` (Golden's lines), the buy list opens and wraps (ten rows, section 3), `The price for 1 will be 850. Do you want to purchase it?` with Yes / No, Yes: **`ITEMS 301:5 30b:6 30f:3 316:3` -> `301:5 302:1 30b:6 30f:3 316:3`** (Medicine bought, frame 4934), Circle leaves the shop and the player stands at the Shopping District again (field 8 room 2, control back, exit status 0).
* **Daidara** (run `G27s6d`): `procedure start <equip_shop>`, the Help window (`Y_FCLSHOP_HELP`, Golden's text), `Old Man Daidara: Have you come to look at my art? ...Please, look around. Take your time.`, the equipment list per character with the item icons (Golf Club, T-Shirt, Wristwatch / Monkey Wrench, Long T-Shirt, Plain Ring / Leather Shoes, Chain Mail, Aluminum Badge).

## 7. The sprite files, filled from Golden's shop sheets

Both facility sprite files were blank stage-A shells (the item shop drew its list text over the red rays, with no frames, prices or prompts). They are now rebuilt the way the Velvet Room's are (`velvet-room-golden-vs-ps2.md`, `build_ps2_spr`): the PS2 tables (texture sizes, sprite rectangles, mode words, vertex colours: structure facts of the owner's disc files, read from the PS2 file's texture and sprite records) are kept, and each rectangle that holds art on the PS2 is filled from the Golden sprite of the same picture or role, or drawn.

**Search** (exhaustive over the install's SPR0 files: 86 sheets found under `facility/`, `camp/`, `system/`, `font/`, `title/`, `commu/`, `card/`, `memcard/` and the `init_free.bin` members, all 2,558 sprites; a shape-correlation pass of every PS2 sprite against all of them (`GoldenBoot24-match.py`) and a look at each candidate): the shop art is in `item.arc::46shopx2.spr` and `weapon.arc::shop_daidarax2.spr`; the italic digits and the A / B / X / LB / RB button glyphs are in the camp sheet `c_main01x2.spr` (the same sprites the Velvet Room uses: A = 111, B = 112, X = 114, LB = 115, RB = 116, digits 2..11); nothing else in the install holds a shop picture (the correlation gave 6 hits above 0.9, all the same shop / memcard shapes).

**Shiroku (`46SHOP_SPR01.SPR`, 20 textures, 90 sprites; 88 fill rows (17 of them drawn geometry) + 14 captions = 102 operations)**

| PS2 sprites | filled with |
|---|---|
| 0 logo, 1 `Shiroku Store`, 3..6 and 7..10 the four sign characters, 89 green frog, 86 umbrella, 87 sun, 88 `Sale!!`, 80 `Own :`, 50 `Help`, 83 / 84 triangles, 51 / 52, 47..49 bars, 66..69 half discs | Golden `46shopx2` sprites 1, 46, 42..45, 32, 34, 34 (the sun is the unlisted rectangle (638, 4)-(966, 316) of the same texture), 38 (tinted blue), 9 (tinted), 30, 39 / 40, 13, 6, 16 / 17 / 19 / 20 (tinted) |
| 25..34, 53..62, 70..79 the italic digits | camp sheet sprites 2..11 |
| 21..24, 20 the `OK` / `Back` / `Show info` / `Hide info` / `Back OK` prompts | the A / B / X glyphs + the words in Golden's font |
| 2 `Buy which item?`, 11 `Shop Menu`, 12..14 `Buy item` / `Talk` / `Leave`, 15..17 their dark copies | Golden's font (`font0.fnt`), tinted |
| 41, 46 clouds | Golden's spiral cloud (`46shopx2` 3) |
| 43, 82, 85 discs; 18, 19 dark bars; 81 the green plate of `New items!` (+ Golden's `New items!`, sprite 21); 37..40 the quarter rainbows; 64, 65 the large yellow arcs | **drawn geometry** (`FILL_DISC`, `FILL_RECT`, `FILL_RINGS`, `FILL_CUT`), measured on the PS2 file: the rainbow's radial bands (pale yellow to 133, orange to 153, white to 165, lime to 169, pale yellow to 197, orange to 220, white to 227), the arcs' circles (centre -301, 313, radius 436; -417, 119, 439) |
| **left clear (no Golden counterpart)** | 36 bottle icon, 42 / 44 / 45 the three wide cloud banks, 35 / 63 dots |

**Daidara (`METAL_001.SPR`, 14 textures, 144 sprites; 103 fills + 25 captions = 128 operations)**: the brush logo (0, 12, 13) from `shop_daidarax2` 1; `At` / `Hit` / `Df` / `Ev` (25..28), the octagon (29), `Before` / `After` (30, 31), the gems (32, 33), the `New Item` stamp (73), the two kanji (78, 79), the rivet bars and stubs (21..24, 39..46, 97..102, 131, 132, 141, 142), the panels (5, 6, 8, 9) from the matching Golden sprites; `Own:` (36) and the triangles (37, 38) from the Shiroku sheet; the digits (47..56, 112..121) and the LB / RB / A / B / X glyphs (34, 104..110, 128) from the camp sheet; the captions (`Shop Menu`, `Buy weapon`, `Buy armor`, `Buy accessory`, `Sell item`, `Talk`, `Leave`, `Buy whose equipment?`, the three questions, the prompts' words, `Metal works`, `Materials`, `Sell all materials`, `There is nothing to sell.`, `Equipped`) in Golden's font; the four plates (3, 4, 125, 126), the thin lines (10, 11, 17..19, 134, 135) and the Equipped plaque (138) are drawn. **Left clear**: the brush stroke (1), the partial logo strips (14..16, 136, 137), the chain circle and arcs (85..87, 91, 92, 67..72), the hammer (77), the pin blocks (74, 75) and the dots (122, 123) (Golden's chain art is another composition: two long arcs, 914 x 470).

**Differences from the PS2 pictures, by design**: Golden's art is used where it has it, so the sign has no cream outline, the logo caption is dark red, the cloud is Golden's single orange spiral; the captions are Golden's font (thinner than the PS2's bold lettering; tinted, with a 1.5 alpha gain); the buttons are Golden's Xbox glyphs; the textures of the colour sprites are quantised to the PS2 texture's palette (16 colours), so the kanji and the gems are a little duller.

**Evidence** (kept by the author with the run logs, not in the repository): contact sheets of Golden's two sheets and of the PS2 files with the sprite indices, the PS2 | filled picture of every sprite, the glyph and digit sources, the correlation pass, and the in-game runs `G27a1a` (Shiroku: the greeting, the list with prices and `Own:`, the quantity box, the confirmation) and `G27a3a` (Daidara).

## 8. Follow-up: the list's cursor bar, the player's money, the description frame

Reported against the first art entry (a scrolled Shiroku list): the selected row drawn dark on the red, no yen readout, no readable description. Three causes, measured:

1. **The sprite border (`+0x34..+0x40` of the PS2 record, `sdkSpr.c`: top, bottom, left, right).** `sdkSpriteDraw` draws a sprite and then smears the edge texel line of its rectangle outward by each non-zero border: the list's cursor bar is sprite 68 (10 x 30, right border 368) plus the end cap 69 at x = 418; the maroon list plate is sprite 47 (right border 650); the menu pill is 66 + 67 (169); Daidara's panels carry borders of 1000, 368 and 225. The first fills left those edge lines empty (Golden's art is placed with a margin, and the two caps of the list bar were mirrored the wrong way: the PS2 68 is solid on its right edge, 69 on its left), so the body of every bar vanished and the dark text of the selected row (tint 0x26) sat on the red. The caps now follow the PS2 edges (68 mirrored, 69 not) and `extend_borders` in `golden_ps2_packs.c` fills an empty edge line (while a border asks for it) from the first inner line that holds ink. Measured against the PS2 files by comparing the ink share of the bordered edge line sprite by sprite (46SHOP: every bordered sprite within 0.1 of the PS2 except sprite 51; METAL: the same except the pin blocks 74/75, left clear): the Shiroku bar, the plate and the pill, and Daidara's panels 5, 6, 8 now extend as on the PS2.
2. **The money readout.** The shop draws the yen (`fclCombineDrawMoney`, then `shdDrawNumberText`): sprite 25 of `init/c_top_01.spr` (yen sign) and sprites 14..23 (digits, advance 19 px) and 24 (the `.` separator) of the same file. That file is a member of `INIT/CAMP.BIN`, a blank shell until now (section 2 of `camp-bins-golden-vs-ps2.md`). `p4_golden_init_camp_to_ps2` (route `ROUTE_INIT_CAMP`, source Golden's camp sheet `c_main01x2.spr`: yen sign 1, digits 2..11, separator 12; the digits are stretched over a 20 x 22 box inside the 24-wide cell, the PS2 advance being 19 px; the separator is Golden's comma: sprite 12 is the only grouping mark of Golden's camp sheet, so Golden groups with ',' and the grouping '.' of the PS2 code (`shdFormatGroupedNumber`) shows as that comma glyph, placed on the baseline) fills the 12 rectangles of the 76-sprite, 4-texture PS2 table; the other five members and the rest of `c_top_01` stay blank shells.
3. **The description box.** The PS2 frame is not a solid plate: sprites 51 / 52 are the yellow ends (a top band of about 30 rows that carries the item name and price in the dark tint 0x26, a left or right strip and a bottom band) around a maroon inner bracket and a transparent interior; the description text (white, `fclMesWindowDraw`) is drawn on the dark list plate through that interior. The first fill used a solid yellow bar and the white text sat on yellow. They are now drawn geometry (`FILL_BOX`, 12 rows), the shape measured on the PS2 file.

Witness (hidden, owner PC): `G27b4a` / `G27b5a`, a scrolled list (Medicine and Value Medicine reached by wrapping), the cursor row a pale yellow bar with dark text from the first to the last row, the item price in the top right corner of the panel, the description box on `Show info`, and the yen readout.

## 6. Not done / not verified

* **Pieces without a Golden picture** (section 7): the bottle icon, three cloud banks, two dots (Shiroku); the brush stroke, the partial logo strips, the chain art, the hammer, the pin blocks (Daidara).
* Selling, equipping from the shop, the exchange / crafting menus of Daidara, the **Talk** command (the `ISHOPTALKMSG` / `WSHOPTALKMSG` records are rebuilt by label; Golden's choice of which talk to show differs from the PS2's), `FACILITYTALK.BMD`.
* Money: the purchase prompt shows the price; the witness proves the item count only (the walker does not print the yen word).
* Teddie's shop in the TV world (`return_to_shop`) and the book store.
