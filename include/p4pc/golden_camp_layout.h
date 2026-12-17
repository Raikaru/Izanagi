/* Golden's camp screens, native layout (pure: no guest memory, no drawing). Coordinates are Golden's own 960 x 540 reference space (the exe's quads are half
 * the size of its 1920 x 1080 sprites); sprite numbers are the indices of init_free.bin::init/camp.arc/c_main01x2.spr. Measured on retail Steam frames
 * (E:/p4pc-out/GoldenBoot-33/retail/frames_RC5): see docs/golden_mode/camp-native.md. */
#ifndef P4PC_GOLDEN_CAMP_LAYOUT_H
#define P4PC_GOLDEN_CAMP_LAYOUT_H
#include <stddef.h>
#include <stdint.h>
enum {
    P4_CAMP_RECT = -1,                 /* a filled rectangle (w, h, rgb) instead of a sprite */
    P4_CAMP_TEXT = -2,                 /* the quad's text in the key-name glyphs, centred on (x, y), w = font scale */
    P4_CAMP_EFFECT = -5,               /* the effect line of item `text` (decimal id, message table 3), drawn by the PS2 message window at (x, y) like P4_CAMP_HELP */
    P4_CAMP_HELP = -4,                 /* the help text of item `text` (decimal id), drawn by the PS2 message window at (x, y) */
    P4_CAMP_NAME = -3,                 /* the quad's text in the game font, left edge x, top y, w = font scale, r g b the colour */
    P4_CAMP_SPR_SWITCH = 1002,         /* "Switch Category" (sprite 143), turned like the others */
    P4_CAMP_SPR_USE = 1005,            /* "Use" (sprite 144), turned like the others */
    P4_CAMP_SPR_SWITCHCHAR = 1006,     /* "Switch Char" (sprite 136), turned like the others */
    P4_CAMP_SPR_EQUIP = 1007,          /* "Equip" (137) */
    P4_CAMP_SPR_SHOW = 1003,           /* "Show Info" (132) */
    P4_CAMP_SPR_HIDE = 1004,           /* "Hide Info" (131) */
    P4_CAMP_SPR_DISMISS = 1111,        /* "Dismiss" (130), turned like the others (ids 1010..1104 are the font glyph sprites of the UI: golden_camp_ui.c FONT_SPR0) */
    P4_CAMP_SPR_PSTATUS = 1112,        /* "Persona Status" (141), turned */
    P4_CAMP_SPR_ASSIGN = 1113,         /* "Assign" (140), turned */
    P4_CAMP_SPR_DETAILS = 1114,        /* "Details" (148), turned */
    P4_CAMP_SPR_PLV = 1008,            /* the "PLV" label (sprite 304) turned 14.5 degrees counter-clockwise, as the status plate shows it */
    P4_CAMP_SPR_OK = 1000,             /* the "OK" caption, turned 30 degrees (built from sprite 127 when the sheet loads) */
    P4_CAMP_SPR_BACK = 1001,           /* the "Back" caption (sprite 128) */
    P4_CAMP_SPR_GLYPH0 = 800,          /* 800 + n: the key-name glyph n (p4_golden_camp_glyph_id: A..Z 0..25, 0..9 26..35), built at load */
    P4_CAMP_SPR_KB0 = 900              /* 900 + i: sprite i of init/camp.arc/keyboard.spr (a labelled key plate, or 28 = the blank plate) */
};
enum { P4_CAMP_GLYPH_W = 20, P4_CAMP_GLYPH_H = 28, P4_CAMP_GLYPHS = 36, P4_CAMP_KB_BLANK = 28 };
typedef struct P4CampQuad {
    int16_t sprite;                    /* c_main01x2 index, a P4_CAMP_* id, or P4_CAMP_RECT / P4_CAMP_TEXT */
    float x, y;                        /* top-left, 960 x 540 space (the centre when `centred`) */
    float w, h;                        /* 0 = the sprite's own size (texels / 2) */
    uint8_t r, g, b, a;                /* tint (255 = as authored) and opacity */
    uint8_t centred;
    uint8_t front;                     /* a rectangle that stands in front of the sprites and the text (the item card) */
    char text[48];
} P4CampQuad;
enum { P4_CAMP_OPTIONS = 8 };
/* One button prompt of the footer: nothing, a labelled keyboard plate (`sprite` = its keyboard.spr index), a blank plate with the key name `text` drawn on it, or a gamepad
 * face-button glyph (`sprite` = its c_main01x2 index). */
enum { P4_CAMP_PROMPT_NONE = 0, P4_CAMP_PROMPT_PLATE, P4_CAMP_PROMPT_KEY, P4_CAMP_PROMPT_PAD };
typedef struct P4CampPrompt {
    uint8_t kind;
    int16_t sprite;
    char text[8];
} P4CampPrompt;
/* The main menu, in the order Golden shows it (the UI maps the PS2 rows onto it): `count` rows, `option[i]` the option id of row i (0 Skill, 1 Item, 2 Equip, 3 Persona,
 * 4 Status, 5 S.Link, 6 System, 7 Quest), `selection` the highlighted row, `slide[i]` / `alpha[i]` the tween of row i (x offset in reference pixels, opacity 0..255),
 * `rise[i]` the vertical offset of row i (the selection tween), help_alpha / money_alpha / footer_alpha the tweens of the description, the money plate and the footer
 * (footer_slide its x offset), `money` the yen, `prompt[0]` the OK key, `prompt[1]` the Back key. Returns the number of quads written (at most `max`). */
typedef struct P4CampMenu {
    int count, selection;
    uint8_t option[P4_CAMP_OPTIONS];
    float slide[P4_CAMP_OPTIONS], rise[P4_CAMP_OPTIONS];
    uint8_t alpha[P4_CAMP_OPTIONS];
    uint8_t help_alpha, money_alpha, footer_alpha;
    float footer_slide;
    int64_t money;
    P4CampPrompt prompt[2];
} P4CampMenu;
int p4_golden_camp_menu_layout(const P4CampMenu *menu, P4CampQuad *out, int max);
/* The Quest row (Golden's eighth option; the PS2 camp has seven). Quest stands before the last row (System). The shim keeps the PS2 selection on the row above
 * while Quest is focused; these map between the PS2 list (count rows) and Golden's (count + 1): */
int p4_golden_camp_quest_row(int ps2_count);                                       /* display row of Quest, or -1 below two rows */
int p4_golden_camp_display_row(int ps2_selection, int quest_focused, int ps2_count); /* the highlighted display row */
void p4_golden_camp_resolve_row(int display_row, int ps2_count, int *ps2_selection, int *quest_focused);
/* The selection tween (PS2 titleLayoutSlots): the row that becomes selected drops in over three frames moving `direction` (+1 down the list, -1 up); returns the vertical
 * offset in reference pixels and sets the opacity (127 -> 255) at `frame` 0..3. */
float p4_golden_camp_select_tween(int frame, int direction, uint8_t *alpha);
/* The pen advance of one glyph of Golden's font (font0.fnt, 64-texel cells): a glyph with ink columns left..right advances (right - left + 1) texels, a space 44, a glyph without ink 64, all times `k` reference pixels per texel and `track`.
 * The glyph's cropped bitmap is drawn AT the pen (not at pen + left): the left bearing is already inside the previous advance. */
float p4_golden_camp_glyph_advance(int ch, int left, int right, float k, float track);
/* A name as the PS2 name entry stores it, translated to ASCII for Golden's font: the entry writes a letter as the pair 0x80 (0x80 + glyph index) (frFont's glyph index of a pair 0x80xx is xx - 0x80, and
 * glyph g is ASCII 0x20 + g), so 'A' is 0x80 0xA1. Returns 1 when every byte was ASCII or such a pair (dst holds the text); 0 when another pair is present (dst holds what could be translated). */
int p4_golden_camp_name_ascii(char *dst, size_t size, const char *src);
/* Key names. The labelled plates of keyboard.spr by the SDL key name (upper case): the keyboard.spr index, or 0 when the name has no plate. */
int p4_golden_camp_key_plate(const char *key_name);
/* The glyph of one key-name character (A..Z, 0..9) as a P4_CAMP_GLYPH_W x P4_CAMP_GLYPH_H RGBA image (white, anti-aliased, from a built-in 5 x 7 pattern). */
int p4_golden_camp_glyph_id(char c);
void p4_golden_camp_glyph_rgba(int id, uint8_t *dst);
/* A sprite turned counter-clockwise by `degrees` into a new RGBA image (bilinear, premultiplied): size first, then the pixels (dst is ow * oh * 4). */
void p4_golden_camp_rotated_size(int w, int h, float degrees, int *ow, int *oh);
void p4_golden_camp_rotate_rgba(const uint8_t *src, int w, int h, float degrees, uint8_t *dst, int ow, int oh);

/* The Item screen (Camp > Item): the list of seven rows, the scroll bar, the heading and caption, the leader's plate and the footer. `row[i]` is the item shown on row i,
 * `selected` the highlighted row (-1 none), `total` the number of items of the category and `first` the index of the first row shown (the scroll bar). Tweens are the PS2
 * ones (dx in reference pixels, opacities 0..255). `prompt[0..4]` are the keys of Q, E, F, Space and C. Returns the quads written (at most `max`). */
enum { P4_CAMP_ITEM_ROWS = 7 };
typedef struct P4CampItemRow {
    char name[48];
    int16_t icon;                      /* c_main01x2 sprite of the item's kind icon, -1 none */
    int32_t count;
    float dx;
    uint8_t icon_alpha, text_alpha;
} P4CampItemRow;
/* One row of the target phase's party list (Use it on whom?): the member's plate. `highlight` = the cursor row (a dark plate, slid right), dx / alpha its PS2 tween. */
enum { P4_CAMP_MEMBERS = 4 };
typedef struct P4CampMember {
    char name[24];
    int level, hp, hp_max, sp, sp_max;
    int highlight;                     /* 0 the light plate, 1 the dark cursor plate (slid right), 2 the orange plate of the member whose list is open */
    float dx;
    uint8_t alpha;
} P4CampMember;
typedef struct P4CampItem {
    int rows, selected, total, first;
    int target;                        /* the target phase: the item card in place of the list, the party rows, "Use it on whom?" */
    int members;
    P4CampMember member[P4_CAMP_MEMBERS];
    char card_name[48];                /* the card's title: the item chosen (target phase) */
    int card_icon, card_count;
    uint8_t card_title_alpha;
    P4CampItemRow row[P4_CAMP_ITEM_ROWS];
    float bar_dx;
    uint8_t bar_alpha, scroll_alpha, label_alpha, caption_alpha, footer_alpha;
    float footer_slide;
    int caption;                       /* c_main01x2 sprite of the line under the heading (548 "Use which item?"), 0 none */
    int info;                          /* the Show Info card is up (the F caption reads Hide Info) */
    int info_item;                     /* the item whose help the card shows */
    uint8_t card_alpha;
    P4CampPrompt prompt[5];
} P4CampItem;
int p4_golden_camp_item_layout(const P4CampItem *item, P4CampQuad *out, int max);

/* The Skill screen (Camp > Skill): the party plates, the skill list of the cursor member (eight rows) and, once a member is chosen, the cursor bar in it. Measured on retail
 * (GoldenBoot-36/retail/frames_RC12, a party of four). `list_phase` 0 = choosing the member (heading 'Skill' and 'Use whose skill?' at the left, no bar), 1 = choosing the skill. */
enum { P4_CAMP_SKILL_ROWS = 8 };
typedef struct P4CampSkillRow {
    char name[48];
    int16_t icon;                      /* the element tile (c_main01x2 67..78), -1 none */
    int hp, sp;                        /* the cost: both zero draws the three dashes of a passive skill */
    float dx;
    uint8_t icon_alpha, text_alpha;
} P4CampSkillRow;
typedef struct P4CampSkill {
    int rows, selected, total, first, list_phase;
    P4CampSkillRow row[P4_CAMP_SKILL_ROWS];
    int members;
    P4CampMember member[P4_CAMP_MEMBERS];
    uint8_t bar_alpha, scroll_alpha, label_alpha, footer_alpha;
    float footer_slide;
    P4CampPrompt prompt[3];            /* F (Skill Info), Space (OK), C (Back) */
} P4CampSkill;
int p4_golden_camp_skill_layout(const P4CampSkill *skill, P4CampQuad *out, int max);
/* The Equip screen (Camp > Equip): the party's names (choosing the member), then the member's equipment cards (choosing the slot). Measured on retail (GoldenBoot-36/retail/frames_RC13 e0..e5, a party
 * of seven names: Rise never equips). `phase` 0 = the cards bare at x 420 (choosing the member: the names stand at the left), 1 = the cards on bars at x 522 (choosing the slot: the member's name on an
 * orange tab, the selected card dark). Tweens are the PS2 ones (alpha 0..255). */
enum { P4_CAMP_EQUIP_MEMBERS = 8, P4_CAMP_EQUIP_SLOTS = 4, P4_CAMP_EQUIP_ROWS = 6 };
typedef struct P4CampEquipSlot {
    char label[16];                    /* Weapons / Armor / Accessories / Clothes */
    char name[48];                     /* the equipped item */
    int16_t icon;                      /* c_main01x2 kind sprite of the equipped item, -1 none */
    uint8_t alpha, bar_alpha;          /* the card's content, its bar (the slot phase) */
} P4CampEquipSlot;
/* One item of the list phase (or its equipped header): `stat[2]` are the two numbers (Attack and Hit, or Defense and Evasion; `nstat` of the screen says 2 or 0 = four dashes), `arrow[k]` -1 / 0 / +1 the change against the
 * equipped item (down, none, up), `count` the owned number (-1 none). */
typedef struct P4CampEquipRow {
    char name[48];
    int16_t icon;
    int stat[2];
    int8_t arrow[2];
    int count;
    float dx;
    uint8_t alpha, icon_alpha;
} P4CampEquipRow;
typedef struct P4CampEquip {
    int phase, members, selected_member, slots, selected_slot;
    char member[P4_CAMP_EQUIP_MEMBERS][24];
    float member_dx[P4_CAMP_EQUIP_MEMBERS];
    uint8_t member_alpha[P4_CAMP_EQUIP_MEMBERS], tab_alpha, label_alpha, footer_alpha;   /* a zero alpha hides the row / the tab */
    P4CampEquipSlot slot[P4_CAMP_EQUIP_SLOTS];
    float footer_slide;
    P4CampPrompt prompt[2];            /* Space (OK), C (Back) */
    /* the list phase (`phase` 2): the member's tab, the equipped item's band, the list of the slot's items and, with `info`, the Show Info card of the selected row. `kind` 0 weapon (Attack, Hit), 1 armor (Defense,
     * Evasion), 2 accessory (dashes). */
    int kind, nstat, rows, selected, total, first, info, info_item;
    P4CampEquipRow band, row[P4_CAMP_EQUIP_ROWS];
    uint8_t band_alpha, bar_alpha, scroll_alpha, card_alpha, caption_alpha;
    P4CampPrompt list_prompt[5];       /* Q, E, F, Space (Equip), C (Back) */
} P4CampEquip;
int p4_golden_camp_equip_layout(const P4CampEquip *equip, P4CampQuad *out, int max);
/* The Status screen (Camp > Status), page 1: the party's names with their levels (choosing whose status to view) and the member's bust. Measured on retail (GoldenBoot-36/retail/frames_RC15 u0,
 * eight members). `bust` is the character's portrait (P4_CAMP_BUST0 + character index 0..7, 0 none) drawn at its natural place, with its dark shadow. */
enum { P4_CAMP_STATUS_MEMBERS = 8, P4_CAMP_BUST0 = 1100, P4_CAMP_PERSONA_ART = 1110 };   /* P4_CAMP_PERSONA_ART: the persona art (the player's camp/persona/pst_NNN.tmx), `art` selects the persona id */
typedef struct P4CampStatusList {
    int members, selected, bust;
    char name[P4_CAMP_STATUS_MEMBERS][24];
    int level[P4_CAMP_STATUS_MEMBERS];
    float dx[P4_CAMP_STATUS_MEMBERS];
    uint8_t alpha[P4_CAMP_STATUS_MEMBERS], label_alpha, caption_alpha, bust_alpha, footer_alpha;
    float footer_slide;
    P4CampPrompt prompt[2];            /* Space (OK), C (Back) */
} P4CampStatusList;
int p4_golden_camp_status_list_layout(const P4CampStatusList *status, P4CampQuad *out, int max);
/* Status page 2 (one member's status: Camp > Status > OK): the plate with the level, the full name, HP / SP with their gauges, the next experience, the Persona's name, arcana and level, the Attack and Defense,
 * the heading with its caption, the member's bust and the footer (Persona Status, Switch Char, Back). Measured on retail (GoldenBoot-36/retail/frames_RC15 u2). */
typedef struct P4CampStatusPage {
    int level, hp, max_hp, sp, max_sp, next_exp, persona_level, attack, defense, bust;
    char name[40], persona[40], arcana[24];
    uint8_t alpha, label_alpha, bust_alpha, footer_alpha;
    float footer_slide;
    P4CampPrompt prompt[4];            /* D (Persona Status), Q, E (Switch Char), C (Back) */
} P4CampStatusPage;
int p4_golden_camp_status_page_layout(const P4CampStatusPage *page, P4CampQuad *out, int max);
/* The English arcana name of a persona's arcana byte (1 = Fool ... 21 = Judgement, 22 = Aeon); "" for an unknown value (the status page names it in text, Golden's sheet only has the Japanese art). */
const char *p4_golden_camp_arcana_name(int arcana);
/* Status page 3 (the member's Persona: Status > Persona Status): the name tab, the arcana tab with the Persona's level, the Persona's name and next experience, the seven resistances, the five stats
 * with their bars, the eight skills, the Persona's art and the footer. Measured on retail (GoldenBoot-36/retail/frames_RC15 u3). `resist[i]` is "" for a normal affinity (a dash is drawn), else "Wk" / "Nul" / "Rs" /
 * "Dr" / "Rpl"; the elements are physical, fire, ice, electric, wind, light, dark. */
typedef struct P4CampStatusPersona {
    int level, next_exp, art, stat[5];
    char member[24], persona[40], arcana[24], resist[7][4], skill[8][40];
    uint8_t alpha, art_alpha, label_alpha, footer_alpha;
    float footer_slide;
    P4CampPrompt prompt[2];            /* A (Character Status), C (Back) */
} P4CampStatusPersona;
int p4_golden_camp_status_persona_layout(const P4CampStatusPersona *page, P4CampQuad *out, int max);

/* The Persona list (Camp > Persona: the hero's stock of up to twelve Personas, the cursor row slid right on a dark bar, the Persona's art at the right). Measured on retail (GoldenBoot-37/retail/frames_RC14 r0..r4).
 * `row[i].present` 0 = an empty slot (the plate alone), `active` = the Persona the hero has equipped (the orange dot), `dx` the PS2 slide of the row (the cursor row rests 45 pixels right). `art` is the Persona id
 * (the art is the player's camp/persona/pst_NNN.tmx), 0 none. `prompt[0..3]` are the keys of Dismiss, Persona Status, Assign and Back. */
enum { P4_CAMP_PERSONA_ROWS = 12 };
typedef struct P4CampPersonaRow {
    char name[40];
    int level, present, active;
    float dx, dy;
    uint8_t alpha;
} P4CampPersonaRow;
typedef struct P4CampPersonaList {
    int rows, selected, art;
    P4CampPersonaRow row[P4_CAMP_PERSONA_ROWS];
    uint8_t label_alpha, caption_alpha, art_alpha, footer_alpha;   /* the heading, the line under it, the art, the footer */
    float footer_slide;
    P4CampPrompt prompt[4];
} P4CampPersonaList;
int p4_golden_camp_persona_list_layout(const P4CampPersonaList *list, P4CampQuad *out, int max);

/* The S.Link list (Camp > S.Link: the social links, five rows of 70 pixels at a pitch of 74, the heading and the flower at the top right, the protagonist's bust and a scroll bar at the right). Measured on retail
 * (GoldenBoot-36/retail/frames_RC16 l1 / l2, GoldenBoot-39/retail/frames_RC28 l0..l5, every link at Max). `row[i].mode` 0 a rank under 10 (the rank number), 1 Max, 2 reversed, 3 broken; `rank` 1..10.
 * `total` / `first` drive the scroll bar. `bust` is a P4_CAMP_BUST0 id. Tweens (dx, dy, alpha 0..255) are the PS2 ones. */
enum { P4_CAMP_SLINK_ROWS = 5 };
typedef struct P4CampSlinkRow {
    char name[40], arcana[16];
    int rank, mode;
    float dx, dy;
    uint8_t alpha;
} P4CampSlinkRow;
typedef struct P4CampSlinkList {
    int rows, selected, total, first, bust;
    P4CampSlinkRow row[P4_CAMP_SLINK_ROWS];
    uint8_t label_alpha, caption_alpha, bust_alpha, scroll_alpha, footer_alpha;
    float footer_slide;
    P4CampPrompt prompt[2];            /* Details (Space), Back (C) */
} P4CampSlinkList;
int p4_golden_camp_slink_list_layout(const P4CampSlinkList *list, P4CampQuad *out, int max);
/* An affinity word of the PS2 persona record (datCalcGetAffinity: 0x01000000 null, 0x02000000 repel, 0x04000000 drain, 0x08000000 weak, 0x10000000 resist) as the status page's short text. */
const char *p4_golden_camp_affinity_text(uint32_t word);
#endif
