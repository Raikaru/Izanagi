/* Golden camp screens drawn natively (golden_camp_ui.c). The PS2 camp logic (input, selection, transitions, the work block) stays; in Golden mode its draw calls
 * are replaced by these functions (config/mirror_fixes.txt hooks), which read the same work block and draw Golden's own sprites at Golden's own positions
 * (golden_camp_layout.h). */
#ifndef P4PC_GOLDEN_CAMP_UI_H
#define P4PC_GOLDEN_CAMP_UI_H
#include <stdint.h>
/* The main menu (titleSlotUpdateAndDraw's draw half): `menu` is the host pointer of the PS2 title selector (cmpMain work + 0x18). Returns 1 when drawn natively
 * (Golden mode and the camp sheet loaded), 0 for the PS2 draw to run. */
int p4_golden_camp_title_draw(const uint8_t *menu);

/* The Quest row. The PS2 selector has seven options, Golden's menu eight (Quest before System). The PS2 list logic is fed Golden's longer list and its answer mapped back:
 * Quest is a focus flag kept here, the PS2 selection stays on the row above while it is set (the work block is never given an eighth option). All are identity / zero
 * outside Golden mode (or when the native camp sheet did not load: then the PS2 draw runs and has no Quest). cmpMain.c calls them from state 2 (the idle menu). */
int p4_golden_camp_quest_rows(void);                                         /* 1 when the menu has the Quest row, else 0 */
int p4_golden_camp_quest_cursor(int ps2_selection, int ps2_count);            /* the list cursor for the PS2 selection and the Quest focus */
void p4_golden_camp_quest_select(uint8_t *menu, int cursor);                  /* the list moved to `cursor`: update the Quest focus / the PS2 selection (titleSelectSlot) */
int p4_golden_camp_quest_confirm(void);                                       /* 1 when OK was pressed on Quest and this handled it (the PS2 confirm must not run) */
void p4_golden_camp_quest_reset(void);                                        /* the menu opens: Quest is not focused */
/* The Quest screen: when it exists it registers itself here. `open` returns 1 when it took over (the camp then leaves the menu), 0 to refuse (the refusal buzzer plays and the
 * menu stays). Without a registered handler OK on Quest only buzzes. */
void p4_golden_camp_set_quest_handler(int (*open)(void));

/* The Item screen (radarDrawPanel's draw half; `state` is the host pointer of the PS2 RadarMenu work block, cmpMain work + 0x2BC). Returns 1 when the list was drawn natively
 * (Golden mode, the sheet loaded and the list is up): the PS2 blocks of the list, the label, the scroll bar and the footer are then skipped; the party rows, the heading and the info
 * card stay PS2 draws until measured. p4_golden_camp_item_rows() is the number of list rows the PS2 list logic shows: 7 in Golden mode (Golden shows seven), else 6. */
int p4_golden_camp_item_draw(const uint8_t *state);
int p4_golden_camp_item_rows(void);
/* The Skill screen (cmpSkillMenuDraw's draw half; `work` is the host pointer of the PS2 CmpSkillWork, cmpMain work + 0x1EA4). 1 when choosing the member or the skill was drawn natively (Golden mode, sheet loaded):
 * the PS2 blocks of the heading, plates, list, scroll bar and footer are then skipped; the header, recipient and info-card phases return 0 and stay PS2 draws. */
int p4_golden_camp_skill_draw(const uint8_t *work);
/* The Equip screen (cmpEquipMenuDraw's draw half; `work` is the host pointer of the PS2 CmpEquipWork, cmpMain work + 0x31DC). 1 when choosing the member or the slot was drawn natively (Golden mode, sheet loaded):
 * cmpEquipMenuDraw then returns after the background; the item list, compare header and item card phases return 0 and stay PS2 draws. */
int p4_golden_camp_equip_draw(const uint8_t *work);
int p4_golden_camp_equip_rows(void);       /* the number of rows of the equipment list: 6 in Golden mode (when the sheet loaded), else the PS2's 5 */
/* The Status screen (radarDrawFrame's draw half after its background; `work` is the host pointer of the PS2 CampMenu, cmpMain work + 0x7750). 1 when page 1 (the party list and the member's bust) was drawn natively:
 * the PS2 blocks of the list, the corner decorations and the footer are then skipped; the pages of one member return 0 and stay PS2 draws. */
int p4_golden_camp_status_draw(const uint8_t *work);
int p4_golden_camp_status_persona_page(void);   /* Golden mode: every party member's Persona page opens (config/mirror_fixes.txt, radar input) */
/* The Persona list (cmpPersonaMenuDraw's draw half; `work` is the host pointer of the PS2 CmpPersonaWork, cmpMain work + the persona menu's block). 1 when the stock list (modes 3, 4, 5, 11, 12) was drawn natively: the PS2
 * blocks of the party rows, the heading and captions, the roster rows, the Persona display and the footer are then skipped; 2 in the modes without a list (0, 1, 2: opening, closing, the member phase Golden never shows): the
 * party rows, heading, captions and footer are skipped, the rest stays; 0 = the PS2 draw runs entirely. Golden's Persona menu opens straight on the hero's stock (the PS2 camp asks for a member first):
 * p4_golden_camp_persona_pad() answers the member phase's input with an automatic OK on the way in and an automatic Back on the way out; p4_golden_camp_persona_entered() records that the stock was entered. */
int p4_golden_camp_persona_draw(const uint8_t *work);
unsigned p4_golden_camp_persona_pad(unsigned pad);
void p4_golden_camp_persona_entered(int entered);
/* While the native list draws the Persona's art, the PS2 Persona display (shdPersonaDrawPanels) must not draw it too: 1 while that is so; cmpPersonaMenuRelease calls p4_golden_camp_persona_released(). */
int p4_golden_camp_persona_art_native(void);
void p4_golden_camp_persona_released(void);
/* The S.Link list (datCommunityListDraw's draw half; `work` is the host pointer of the PS2 CommunityMenu, cmpMain work + 0x4774). 1 when the list page was drawn natively (Golden mode, sheet loaded, flag 1 without the detail page 2):
 * the PS2 blocks of the rows, bust, scroll bar, emblems, heading marker, hints and footer are then skipped; the detail page stays a PS2 draw. */
int p4_golden_camp_slink_draw(const uint8_t *work);
/* itfMesWindowQueueEntry's hook: 1 when the camp's help text was drawn natively (the PS2 window must not queue it). */
int p4_golden_camp_help_capture(const uint8_t *record, int32_t index);
#endif
