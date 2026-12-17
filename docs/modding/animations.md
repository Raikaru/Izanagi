# Borrowed animation sets

Persona 4 gives each party member one animation set, and one weapon class goes with each set: Yu's sword, Yukiko's fan, Kanji's
shield (chair), Naoto's revolver, Teddie's claws. A mod that lets Yu equip another class (the Persona 3 FES way) would have him swing a
fan like a sword. A **kit** fixes that: while a party member holds a weapon of a class, they move with the class owner's animations,
hold the weapon the way the owner does, and hit when the owner's attack lands.

```ini
[resource-animation example.mod:yu-fans]
schema=1
revision=1
unit=1
host=disc:DATA/MODEL/PACK/BC001.PAC#bc001.RMD
donor=disc:DATA/MODEL/PACK/BC004.PAC#bc004.RMD
donor.row=4
items=77-111
```

Declare `requires = manifest.resource-animation@1` in `[mod]`. Nothing a kit holds is shipped: every byte is derived at boot from
the player's own disc (and, for Golden donors, their own Golden install) and cached in the user data directory.

| field | meaning |
|---|---|
| `schema` | `1` |
| `revision` | nonzero, as the other resource sections |
| `unit` | the party member id that takes the set (1 is Yu) |
| `host` | `disc:<pack>#<member>`: the member's model, whose skeleton the donor's clips are re-expressed on |
| `donor` | `disc:<pack>#<member>` (a PS2 model: `BC004` Yukiko, `BC006` Kanji, `BC007` Naoto) or `golden:<cpk file>#<member>` (a Golden model in the install's `data.cpk`) |
| `donor.row` | the donor's row of `BTL/BATTLE/MODEL.TBL` (the disc's table for a `disc:` donor, Golden's `battle/MODEL.TBL` for a `golden:` one): its hit intervals and motion records come with the clips, because hit timing is table-driven |
| `donor.reference` | a `golden:` donor only: the Golden model of the host character (`golden:model/pack/bc001.pac#bc001.AMD`), which names the donor's bones by the host's HAnim ids |
| `grip` | a `golden:` donor only: `disc:` model whose weapon attach entry (id 500) places the weapon in the hand (`BC008`, Teddie's PS2 model) |
| `items` | the item ids that select the kit: `77-111`, `150`, or a comma list; the later selected declaration wins an overlap |
| `when` | a restart toggle, as the other sections |

## What a kit does

* **Animations.** Every animation slot the host has and the donor has is replaced; the donor's key times are all kept, so the clip
  plays at the donor's speed. A slot the donor lacks keeps the host's clip. A slot the host has no clip for (retail points it at the shared placeholder) takes the donor's: Yu's slots 5, 24 and 26 are placeholders, and slot 24 (motion 0x18) is the guard stance `btlUnitUpdateStatusMotion` selects for every guarding unit, so a Yu holding a shield guards with Kanji's stance.
* **Retargeting** (`src/platform/models/p4model_retarget.c`). For every biped node (HAnim ids 1000..1099) both skeletons have, the
  host's world rotation is the donor's, so limb directions and hand poses are the donor's; each node keeps the host's bone length,
  except that a moving donor node (pelvis, foot targets) moves the host's the same distance scaled by the ratio of pelvis heights.
  The donor's local axes may differ (Golden's are mirrored and turned): the retarget then copies the donor's world rotation change
  from its bind pose onto the host's. Keys the interpolation of their neighbours reproduces to 0.04 degrees and 0.015 units are
  dropped, so a kit's animations are as large as retail ones.
* **Weapon grip.** Every PS2 donor holds its weapon in a dummy node that moves under the hand per animation, so a static attach
  matrix cannot place it. The host's free node 5023 (an unweighted nub under the hand 1075) is driven so that a weapon attached to
  it (attach entry 500, identity) sits relative to the hand exactly as on the donor, at every key time. A Golden donor's weapon grip
  is the PS2 model's attach entry collapsed onto the hand node (a static matrix).
* **Hit timing.** The donor's row replaces the host's hit intervals and motion records (+0x1A..+0x149) in the battle party table, so the damage frame,
  the follow motions and the blend lengths are the donor's. The row goes back when the weapon is not of a kit class.
* **Hit visual, camera and approach (the kind byte).** The Attack skill of every character is skill 0; what differs is the party table's
  *kind* byte (`MODEL.TBL` party row +0x14A: Yu 0, Yosuke 1, Chie 2, Yukiko 3, Kanji 4, Naoto 5, Teddie 6). A kit carries the donor's kind
  with its row (restored with the row when the weapon is not of a kit class), because the kind decides how a weapon attack is
  *presented*: the two `BTLEFF.BIN` slots of the hit burst (kinds 0, 1 and 6 slash, 2, 3 and 4 blunt, 5 gunshot), the camera framing, and
  whether the attacker walks up to the target (ranged kinds 3 and 5) - and a stationary borrowed clip played after a run-up would be
  wrong. Yu holding a shield hits with Kanji's blunt burst, a fan with Yukiko's, a revolver with Naoto's gunshot and range. Teddie's
  kind (6) is Yu's slash class, so the Golden claws kit leaves it alone (a `golden:` donor takes the hit intervals and motion records of
  Golden's row, whose layout past +0x14A differs). Voices are the character's own (`btlSoundGetPrimaryVoiceSlots` reads the persona) and
  stay Yu's; the hit-confirm sounds are fixed cues of the battle code, not table data.

  **Audit of every reader of the byte** (a scan of the whole text segment of the PS2 executable for byte/half loads at `+0x14A` and
  `addiu ..., 0x14A`, plus the decomp): two functions read it. `datCalcGetCharacterTableKind` (`FUN_0023E1F0`) has these callers:
  `btlActionGetEffectIndices` (`FUN_001A0290`, the hit effect slots: carried), `btlActionUsesCloseCamera` (command presentation camera,
  two call sites in `FUN_001A1450`: carried), the ranged predicate of `btlActionCommandInit` (`FUN_001A1450`, whether the actor repositions:
  carried), `btlUnitIsUnavailable` (`FUN_0019FE60`; its only callers are the battle camera, `unplaced_inferred_00223ed0`: carried),
  `btlTarget` `FUN_001F1030` (result discarded: no effect) and a duplicate of the camera helper in `promoted/code1_001a.c`. The second
  reader is `datCalcRollSupportSkillHit` (`FUN_00241F00`, a direct load; kinds 3 and 5 never roll the support-skill chance of a weapon
  hit): that one is **gameplay** (it sets result flag 4 of a hit), so it is excluded: a mirror row hands it the unit's own kind
  (`p4_anim_kit_gameplay_kind`), and Yu keeps rolling it with a fan or a revolver as with a sword. Not readers: the AI and tactics code
  (`tactic` in the roll is a local name), follow-up and All-Out Attack (`btlActionCanFollowUpAfterEnemiesDown` reads statuses only), voice
  and cut-in selection (persona and character id), the results screen (the three other `+0x14A` loads of the executable belong to a result
  work area with a float at +0x144, not to the party table) and damage, accuracy and critical formulas (item row and skill row). Golden
  mode reads its own 382-byte rows (kind at +0x17C, `config/mirror_fixes.txt`) and never has kits.

  What else a kit changes for the borrowing character is therefore only: the animations, the grip, the row's hit intervals and motion
  records (+0x1A..+0x149: when the damage frame lands, motion rates, follow motions, blend lengths) and the kind's presentation readers.
  Damage, hit rate, element, skill costs, support-skill rolls and every other number are Yu's own.
* **Field and battle, camp and costumes.** The setup callback of the model runs for the field party model, the battle party model and
  after the camp equip menu; each applies the kit of the weapon in hand. Every costume of a party member has the same skeleton, so
  one kit serves them all (a model whose hierarchy differs is refused and keeps its retail set).

## Missing donors

A donor the player does not have is not an error: the declaration is skipped, the start log says why
(`resource-animation example.mod:yu-claws: unavailable (no Golden install is configured (golden.install)); the character keeps their
own animations`) and the character swings the weapon with their own set. A `golden:` donor is read only from an install the player
configured (the `golden.install` setting, or `P4PC_GOLDEN`); the port never searches for one.

## Giving a character a weapon class only when its kit exists

`data.luau` runs while the game builds its tables, before the kits are cooked, so it cannot see a declaration's outcome. It can ask
whether the declaration *can* be cooked from this player's files: `p4.data.kit("owner:key")` is true when the selected mod's
`[resource-animation owner:key]` has its host, donor (and, for a `golden:` donor, the reference, grip and row) readable, false for
a missing disc donor, an unconfigured Golden install, a gated-off or unknown declaration. The bundled Wild Card Arsenal mod (`p4pc.yu-arsenal`) lets Yu equip a
weapon class only when the class's kit answers true, so without a Golden install Yu cannot equip claws and swing them like a sword:

```luau
p4.data.edit(function(d)
    if p4.data.kit("example.mod:yu-fans") then d.item("Silk Fan").users.protagonist = true end
end)
```

## The bundled arsenal

`mods/p4pc.yu-arsenal` (Wild Card Arsenal) is the shipped use of kits and the reference for the pattern above: four
`[resource-animation]` sections (`p4pc.yu-arsenal:yu-fans` items 77-111 from Yukiko's BC004, `yu-shields` 150-182 from Kanji's
BC006, `yu-revolvers` 183-216 from Naoto's BC007, and `yu-claws` 217-255 from Golden's human Teddie) and a `data.luau` that
gives Yu each class only while `p4.data.kit` answers true. It has no setting: enabling the mod is the choice. It needs nothing
from Physical Split (without it every weapon hits as Physical) and, beside it, each class hits with the type Physical Split
binds to the item. Only the retail item rows are edited; a derived row copies its anchor's equip mask after the edits, so a mod that derives
weapons from them keeps them with their owners by stating its own `category-mask` (hard mode's character gear does).

## Run time

The provider (`src/platform/mods/mod_anim_boot.c`) cooks every declaration in the early CPU phase (cache key: the cooker id and
every input byte; `<settings directory>/model-cache/<sha256>.p4ak`, or `P4PC_MODEL_CACHE`) and freezes a table in the runtime
phase. Three mirror rows (`config/mirror_fixes.txt`) call the run-time half (`src/platform/models/p4model_kit_rt.c`), each behind
one word that is zero when no kit is declared:

* `mdlAttachWeaponModelSlots` (`FUN_00230D30`) runs `p4_anim_kit_apply`: it puts the kit's animations into the model's layer-0
  animation table, parks the retail ones (never destroyed while the table lives; an interpolator may still point at one), and moves
  attach entry 500 to the grip node. A weapon of another class (or none) puts the retail pointers back. The entries that alias a
  replaced slot (slot 27 aliases slot 0) follow it.
* `btlUnitInitFromRecord` (`FUN_0019EA60`) runs `p4_anim_kit_row`: the party row's bytes +0x1A..+0x149 take the donor's row, or the
  retail bytes saved the first time.
* `mdlDispatchAnimTableRelease` (`FUN_00471010`) runs `p4_anim_kit_table_release` before the last reference drops: the retail pointers
  go back and the kit destroys its own animations, so the retail release never frees a borrowed set and nothing leaks.

Golden mode (the whole game from Golden data) has no PS2 donors and reads no kits.

## Tests

`tests/p4model_kit_test.c` cooks kits from synthetic skeletons and checks the retarget, the grip and the kit cache.
`tests/p4model_kit_cli.c` is the developer driver: it cooks a kit from real packs and dumps a slot's decoded keys.
