/* The camp main menu layout (golden_camp_layout.c): positions measured on retail frames. */
#include "p4pc/golden_camp_layout.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static P4CampMenu menu(int count, int selection)
{
    static const uint8_t order[8] = {0, 1, 2, 3, 4, 5, 7, 6};
    P4CampMenu m;
    memset(&m, 0, sizeof m);
    m.count = count; m.selection = selection; m.help_alpha = 255; m.money_alpha = 255; m.money = 593726;
    for (int i = 0; i < 8; ++i) { m.option[i] = order[i]; m.alpha[i] = 255; }
    return m;
}
int main(void)
{
    P4CampQuad q[64];
    P4CampMenu m = menu(8, 0);
    int n = p4_golden_camp_menu_layout(&m, q, 64);
    /* Skill selected: its big label at (230, 49), the other seven small labels 40 apart from y 120, the description under the list, then the money plate */
    assert(n > 12 && q[0].sprite == 267 && q[0].x == 230.0f && q[0].y == 49.0f);
    assert(q[1].sprite == 279 && q[1].y == 120.0f && q[7].sprite == 284 && q[7].y == 360.0f);   /* option 6 (System) is the eighth row, Quest (7) the seventh: 285 */
    assert(q[6].sprite == 285);
    assert(q[8].sprite == 287 && q[8].x == 227.0f && q[8].y == 430.0f);
    /* Persona (row 3) selected: the three rows above are small labels at 41 + 40 r, the big one at 49 + 40 r, the rows below at 80 + 40 r */
    m = menu(8, 3);
    n = p4_golden_camp_menu_layout(&m, q, 64);
    assert(q[0].sprite == 278 && q[0].y == 41.0f && q[2].y == 121.0f && q[3].sprite == 270 && q[3].y == 169.0f && q[4].sprite == 282 && q[4].y == 240.0f);
    assert(q[8].sprite == 290);
    /* the money plate: a bar, the yen sign, then 593,726: six digits and one separator */
    {   int rects = 0, yen = 0, digits = 0, commas = 0;
        for (int i = 0; i < n; ++i) { if (q[i].sprite == P4_CAMP_RECT) ++rects; else if (q[i].sprite == 1) ++yen; else if (q[i].sprite >= 2 && q[i].sprite <= 11) ++digits; else if (q[i].sprite == 12) ++commas; }
        assert(rects == 1 && yen == 1 && digits == 6 && commas == 1); }
    /* a faded row is not drawn; the PS2 slide offset is scaled to the reference space */
    m = menu(7, 0); m.alpha[2] = 0; m.slide[1] = 10.0f;
    n = p4_golden_camp_menu_layout(&m, q, 64);
    assert(q[1].x == 245.0f);
    for (int i = 0; i < n; ++i) assert(!(q[i].sprite == 269 && q[i].a == 0));
    assert(!p4_golden_camp_menu_layout(&m, q, 0) && !p4_golden_camp_menu_layout(NULL, q, 64));
    /* the selection tween moves the selected row only */
    m = menu(8, 2); m.rise[2] = -30.0f;
    n = p4_golden_camp_menu_layout(&m, q, 64);
    assert(q[2].sprite == 269 && q[2].y == 49.0f + 80.0f - 30.0f && q[3].y == 80.0f + 120.0f);
    /* the footer: OK and Back captions (turned, centred), keyboard plates; nothing when it is faded out */
    m = menu(8, 0); m.footer_alpha = 200; m.prompt[0].kind = P4_CAMP_PROMPT_PLATE; m.prompt[0].sprite = 16; m.prompt[1].kind = P4_CAMP_PROMPT_KEY; strcpy(m.prompt[1].text, "X");
    n = p4_golden_camp_menu_layout(&m, q, 64);
    {   int ok = 0, back = 0, space = 0, blank = 0, text = 0;
        for (int i = 0; i < n; ++i) {
            if (q[i].sprite == P4_CAMP_SPR_OK) { ++ok; assert(q[i].centred && q[i].x == 825.5f && q[i].a == 200); }
            if (q[i].sprite == P4_CAMP_SPR_BACK) { ++back; assert(q[i].centred && q[i].y == 499.0f); }
            if (q[i].sprite == P4_CAMP_SPR_KB0 + 16) { ++space; assert(q[i].x == 775.0f && q[i].y == 503.0f); }
            if (q[i].sprite == P4_CAMP_SPR_KB0 + P4_CAMP_KB_BLANK) { ++blank; assert(q[i].x == 856.0f); }
            if (q[i].sprite == P4_CAMP_TEXT) { ++text; assert(!strcmp(q[i].text, "X") && q[i].x == 876.0f && q[i].y == 523.0f && q[i].w == 1.0f); }
        }
        assert(ok == 1 && back == 1 && space == 1 && blank == 1 && text == 1); }
    m.footer_alpha = 0;
    n = p4_golden_camp_menu_layout(&m, q, 64);
    for (int i = 0; i < n; ++i) assert(q[i].sprite != P4_CAMP_SPR_OK && q[i].sprite != P4_CAMP_SPR_BACK);
    /* the Quest row stands before System: seven PS2 rows -> eight displayed; Quest keeps the PS2 selection on the row above */
    {   int s, k;
        assert(p4_golden_camp_quest_row(7) == 6 && p4_golden_camp_quest_row(6) == 5 && p4_golden_camp_quest_row(1) == -1);
        for (int d = 0; d < 8; ++d) {
            p4_golden_camp_resolve_row(d, 7, &s, &k);
            assert(p4_golden_camp_display_row(s, k, 7) == d);
            assert(k == (d == 6) && s == (d < 6 ? d : d == 6 ? 5 : 6));
        }
        p4_golden_camp_resolve_row(5, 6, &s, &k); assert(s == 4 && k == 1);   /* S.Link hidden: six PS2 rows, Quest is row 5 */
        p4_golden_camp_resolve_row(4, 6, &s, &k); assert(s == 4 && k == 0); }
    {   uint8_t a;
        assert(p4_golden_camp_select_tween(0, 1, &a) < -30.0f && a == 127);
        assert(p4_golden_camp_select_tween(3, 1, &a) == 0.0f && a == 255);
        assert(p4_golden_camp_select_tween(0, -1, &a) > 30.0f); }
    /* a turned sprite: the size of the turned box, the centre kept opaque, the corners of the box empty (a wide bar turned counter-clockwise rises to the right) */
    {   uint8_t src[16 * 4 * 4], dst[32 * 32 * 4];
        int ow, oh;
        memset(src, 255, sizeof src);
        p4_golden_camp_rotated_size(16, 4, 30.0f, &ow, &oh);
        assert(ow == 16 && oh == 12);                                      /* 16 sin 30 + 4 cos 30 = 11.46 -> 12 */
        p4_golden_camp_rotate_rgba(src, 16, 4, 30.0f, dst, ow, oh);
        assert(dst[((oh / 2) * ow + ow / 2) * 4 + 3] == 255 && dst[3] == 0 && dst[((oh - 1) * ow + ow - 1) * 4 + 3] == 0);
        /* right end of the bar: above the centre line (counter-clockwise), the left end below it */
        assert(dst[(2 * ow + ow - 3) * 4 + 3] > 0 && dst[((oh - 3) * ow + 2) * 4 + 3] > 0 && dst[((oh - 3) * ow + ow - 3) * 4 + 3] == 0);
    }
    /* key names: the labelled plates, the glyph ids and an anti-aliased glyph image */
    assert(p4_golden_camp_key_plate("SPACE") == 16 && p4_golden_camp_key_plate("RETURN") == 10 && p4_golden_camp_key_plate("Z") == 0 && p4_golden_camp_key_plate(NULL) == 0);
    assert(p4_golden_camp_glyph_id('A') == 0 && p4_golden_camp_glyph_id('z') == 25 && p4_golden_camp_glyph_id('0') == 26 && p4_golden_camp_glyph_id('9') == 35 && p4_golden_camp_glyph_id('-') == -1);
    {   static uint8_t g[P4_CAMP_GLYPH_W * P4_CAMP_GLYPH_H * 4];
        unsigned inked = 0;
        p4_golden_camp_glyph_rgba(p4_golden_camp_glyph_id('C'), g);
        for (int i = 0; i < P4_CAMP_GLYPH_W * P4_CAMP_GLYPH_H; ++i) { assert(g[i * 4] == 255); if (g[i * 4 + 3] > 200) ++inked; }
        assert(inked > 60 && inked < 400 && g[3] == 0);           /* a C: some solid pixels, the corner empty */
        p4_golden_camp_glyph_rgba(-1, g); assert(g[3] == 0); }
    /* the Item screen: seven rows 32 apart from y 42, the highlight bar under the selected row (dark, 464 wide), icon / name / x / count per row, the scroll thumb, the footer */
    {   P4CampItem it;
        P4CampQuad iq[160];
        int bars = 0, names = 0, icons = 0, digits = 0, times = 0, rects = 0;
        memset(&it, 0, sizeof it);
        it.rows = 7; it.selected = 1; it.total = 12; it.first = 0; it.bar_alpha = 255; it.scroll_alpha = 255; it.label_alpha = 255; it.caption = 548; it.caption_alpha = 255;
        for (int i = 0; i < 7; ++i) {
            snprintf(it.row[i].name, sizeof it.row[i].name, "Item %d", i);
            it.row[i].icon = 63; it.row[i].count = i == 0 ? 12 : 3; it.row[i].icon_alpha = it.row[i].text_alpha = 255;
        }
        n = p4_golden_camp_item_layout(&it, iq, 160);
        assert(n > 30 && iq[0].sprite == 268 && iq[0].x == 154.0f && iq[0].y == 442.0f && iq[1].sprite == 548 && iq[1].x == 112.0f && iq[1].y == 504.0f);
        for (int i = 0; i < n; ++i) {
            if (iq[i].sprite == P4_CAMP_RECT && iq[i].w == 464.0f) { ++bars; assert(iq[i].x == 392.0f && iq[i].y == 74.0f && iq[i].h == 32.0f); }
            else if (iq[i].sprite == P4_CAMP_RECT) ++rects;
            if (iq[i].sprite == P4_CAMP_NAME) { ++names; if (!strcmp(iq[i].text, "Item 1")) assert(iq[i].r == 255 && iq[i].y == 74.0f + 3.0f); if (!strcmp(iq[i].text, "Item 2")) assert(iq[i].r == 240 && iq[i].g == 120 && iq[i].x == 449.0f); }
            if (iq[i].sprite == 63) { ++icons; assert(iq[i].x == 403.0f); }
            if (iq[i].sprite == 162) { ++times; assert(iq[i].x == 756.0f); }
            if (iq[i].sprite >= 2 && iq[i].sprite <= 11) ++digits;
        }
        assert(bars == 1 && names == 7 && icons == 7 && times == 7 && digits == 8 && rects == 3);   /* the count 12 has two digits; the scroll bar: outline, inside, thumb */
        /* the thumb of 12 items in a window of 7 stays inside the track and moves with `first` */
        it.first = 5;
        n = p4_golden_camp_item_layout(&it, iq, 160);
        {   float lo = 1e9f, hi = -1e9f;
            for (int i = 0; i < n; ++i) if (iq[i].sprite == P4_CAMP_RECT && iq[i].w == 10.0f && iq[i].r == 34) { lo = iq[i].y; hi = iq[i].y + iq[i].h; }
            assert(lo > 47.0f && hi <= 47.0f + 179.0f + 0.01f && hi > 200.0f); }
        /* a faded row is not drawn, the card (selected -1) has no bar, the footer follows the prompts and the Show / Hide Info caption */
        it.selected = -1; it.row[3].text_alpha = 0; it.footer_alpha = 255; it.info = 1;
        it.prompt[3].kind = P4_CAMP_PROMPT_PLATE; it.prompt[3].sprite = 16;
        n = p4_golden_camp_item_layout(&it, iq, 160);
        {   int hide = 0, show = 0, sw = 0, ok = 0, space = 0, row3 = 0;
            for (int i = 0; i < n; ++i) {
                assert(!(iq[i].sprite == P4_CAMP_RECT && iq[i].w == 464.0f));
                if (iq[i].sprite == P4_CAMP_SPR_HIDE) { ++hide; assert(iq[i].x == 771.0f && iq[i].y == 492.0f); }
                if (iq[i].sprite == P4_CAMP_SPR_SHOW) ++show;
                if (iq[i].sprite == P4_CAMP_SPR_SWITCH) { ++sw; assert(iq[i].x == 714.0f); }
                if (iq[i].sprite == P4_CAMP_SPR_OK) ++ok;
                if (iq[i].sprite == P4_CAMP_SPR_KB0 + 16) { ++space; assert(iq[i].x == 775.0f); }
                if (iq[i].sprite == P4_CAMP_NAME && !strcmp(iq[i].text, "Item 3")) ++row3;
            }
            assert(hide == 1 && show == 0 && sw == 1 && ok == 1 && space == 1 && row3 == 0); }
        /* a party member's plate (the list phase draws every member's: pitch 96 from y 45): the light plate, the level digits at x 28 + 30 i, the gauges (full HP, half SP) as gradient slices inside a black frame */
        it.members = 2; it.member[0].alpha = it.member[1].alpha = 255; strcpy(it.member[0].name, "Yu"); strcpy(it.member[1].name, "Yosuke");
        for (int k = 0; k < 2; ++k) { it.member[k].level = 23; it.member[k].hp = it.member[k].hp_max = 266; it.member[k].sp = 82; it.member[k].sp_max = 164; }
        n = p4_golden_camp_item_layout(&it, iq, 160);
        assert(iq[0].sprite == P4_CAMP_RECT && iq[0].x == 0.0f && iq[0].y == 45.0f && iq[0].w == 96.0f && iq[0].r == 255 && iq[0].b == 127 && iq[1].sprite == 16 && iq[1].x == 28.0f && iq[2].sprite == 17 && iq[2].x == 58.0f);   /* '2' '3' = sprites 14 + 2, 14 + 3 */
        {   float hp0 = 0, sp0 = 0, hp1 = 0; int frames = 0, plates = 0;
            for (int i = 0; i < n; ++i) {
                if (iq[i].sprite == P4_CAMP_RECT && iq[i].w == 140.0f && iq[i].h == 14.0f) ++frames;
                if (iq[i].sprite == P4_CAMP_RECT && iq[i].w == 96.0f && iq[i].h == 90.0f) { ++plates; assert(iq[i].y == 45.0f || iq[i].y == 141.0f); }
                if (iq[i].sprite == P4_CAMP_RECT && iq[i].h == 10.0f && iq[i].a == 255) { if (iq[i].y == 90.0f) hp0 += iq[i].w; if (iq[i].y == 114.0f) sp0 += iq[i].w; if (iq[i].y == 186.0f) hp1 += iq[i].w; }
            }
            assert(frames == 4 && plates == 2 && hp0 > 131.9f && hp0 < 132.1f && sp0 > 65.9f && sp0 < 66.1f && hp1 > 131.9f && hp1 < 132.1f); }
        it.members = 0;
        /* the Show Info card: a front panel under the selected row (row 2: top 42 + 32 * 3 = 138), the HELP title and the item's help text */
        it.selected = 2; it.info = 1; it.card_alpha = 255; it.info_item = 77;
        n = p4_golden_camp_item_layout(&it, iq, 160);
        {   int panel = 0, help = 0, title = 0;
            for (int i = 0; i < n; ++i) {
                if (iq[i].sprite == P4_CAMP_RECT && iq[i].front) { ++panel; assert(iq[i].x == 392.0f && iq[i].y == 138.0f && iq[i].w == 464.0f && iq[i].h == 145.0f && iq[i].a == 204); }
                if (iq[i].sprite == 533) { ++title; assert(iq[i].x == 396.0f); }
                if (iq[i].sprite == P4_CAMP_HELP) { ++help; assert(!strcmp(iq[i].text, "77") && iq[i].x == 436.0f); }
            }
            assert(panel == 1 && title == 1 && help == 1); }
        /* the target phase: the orange item card where the list was, the highlighted member's dark plate (slid right), the heading and the line under it further right than in the list phase */
        memset(&it, 0, sizeof it);
        it.target = 1; it.members = 2; it.card_alpha = it.label_alpha = it.caption_alpha = it.footer_alpha = 255; it.caption = 547; it.card_count = 12; it.card_icon = 63; it.info_item = 5;
        strcpy(it.card_name, "Soul Drop");
        for (int i = 0; i < 2; ++i) { strcpy(it.member[i].name, i ? "Yosuke" : "Yu"); it.member[i].level = 23; it.member[i].hp = it.member[i].hp_max = 266; it.member[i].sp = 82; it.member[i].sp_max = 164; it.member[i].highlight = i == 0; it.member[i].alpha = 255; }
        n = p4_golden_camp_item_layout(&it, iq, 160);
        {   int card = 0, dark = 0, light = 0, label = 0, caption = 0, help = 0, use = 0; float sp_sum = 0;
            for (int i = 0; i < n; ++i) {
                if (iq[i].sprite == P4_CAMP_RECT && iq[i].w == 464.0f && iq[i].h == 180.0f) { ++card; assert(iq[i].x == 392.0f && iq[i].y == 40.0f && iq[i].r == 255 && iq[i].g == 164); }
                if (iq[i].sprite == P4_CAMP_RECT && iq[i].w == 135.0f && iq[i].r == 34) ++dark;
                if (iq[i].sprite == P4_CAMP_RECT && iq[i].w == 96.0f) ++light;
                if (iq[i].sprite == 268) { ++label; assert(iq[i].x == 426.0f && iq[i].y == 442.0f); }
                if (iq[i].sprite == 547) { ++caption; assert(iq[i].x == 300.0f && iq[i].y == 504.0f); }
                if (iq[i].sprite == P4_CAMP_HELP) { ++help; assert(!strcmp(iq[i].text, "5")); }
                if (iq[i].sprite == P4_CAMP_SPR_USE) ++use;
                if (iq[i].sprite == P4_CAMP_RECT && iq[i].h == 10.0f && iq[i].a == 255 && iq[i].y == 114.0f) sp_sum += iq[i].w;
            }
            assert(card == 1 && dark == 1 && light == 1 && label == 1 && caption == 1 && help == 1 && use == 1 && sp_sum > 65.9f && sp_sum < 66.1f); }
        it.target = 0; it.info = 0;
        assert(!p4_golden_camp_item_layout(&it, iq, 0) && !p4_golden_camp_item_layout(NULL, iq, 160));
        it.rows = 9; assert(!p4_golden_camp_item_layout(&it, iq, 160));
    }
    {   /* the Skill screen: the member phase has the heading 'Skill' and 'Use whose skill?' at the left, the list phase moves them right and shows the bar, costs and passives' dashes */
        P4CampQuad sq[300];
        P4CampSkill sk;
        memset(&sk, 0, sizeof sk);
        sk.rows = 3; sk.total = 3; sk.label_alpha = sk.footer_alpha = 255; sk.members = 1; sk.member[0].alpha = 255; sk.member[0].highlight = 1; strcpy(sk.member[0].name, "Yu"); sk.member[0].level = 99;
        for (int r = 0; r < 3; ++r) { snprintf(sk.row[r].name, sizeof sk.row[r].name, "Skill %d", r); sk.row[r].icon = 75; sk.row[r].icon_alpha = sk.row[r].text_alpha = 255; }
        sk.row[0].sp = 7; sk.row[1].hp = 136;                      /* row 2 has no cost: three dashes */
        sk.selected = -1; sk.prompt[1].kind = P4_CAMP_PROMPT_PLATE; sk.prompt[1].sprite = 16;
        n = p4_golden_camp_skill_layout(&sk, sq, 300);
        {   int label = 0, caption = 0, bar = 0, units_sp = 0, units_hp = 0, dashes = 0, show = 0;
            for (int i = 0; i < n; ++i) {
                if (sq[i].sprite == 267) { ++label; assert(sq[i].x == 28.0f && sq[i].y == 440.0f); }
                if (sq[i].sprite == 552) { ++caption; assert(sq[i].x == 31.0f); }
                if (sq[i].sprite == P4_CAMP_RECT && sq[i].w == 464.0f) ++bar;
                if (sq[i].sprite == 302 && sq[i].x == 801.0f) ++units_sp;
                if (sq[i].sprite == 301 && sq[i].x == 801.0f) ++units_hp;
                if (sq[i].sprite == P4_CAMP_RECT && sq[i].h == 4.0f && sq[i].w == 28.0f) ++dashes;
                if (sq[i].sprite == P4_CAMP_SPR_SHOW) ++show;
            }
            assert(label == 1 && caption == 1 && bar == 0 && units_sp == 1 && units_hp == 1 && dashes == 3 && show == 0); }
        sk.list_phase = 1; sk.selected = 1; sk.bar_alpha = 255; sk.member[0].highlight = 2;
        n = p4_golden_camp_skill_layout(&sk, sq, 300);
        {   int label = 0, caption = 0, bar = 0, orange = 0, show = 0;
            for (int i = 0; i < n; ++i) {
                if (sq[i].sprite == 267) { ++label; assert(sq[i].x == 218.0f); }
                if (sq[i].sprite == 553) { ++caption; assert(sq[i].x == 105.0f); }
                if (sq[i].sprite == P4_CAMP_RECT && sq[i].w == 464.0f) { ++bar; assert(sq[i].y == 74.0f && sq[i].h == 32.0f); }
                if (sq[i].sprite == P4_CAMP_RECT && sq[i].w == 96.0f && sq[i].g == 164) ++orange;
                if (sq[i].sprite == P4_CAMP_SPR_SHOW) ++show;
            }
            assert(label == 1 && caption == 1 && bar == 1 && orange == 1 && show == 1); }
        assert(!p4_golden_camp_skill_layout(NULL, sq, 300));
    }
    {   /* Golden's letter spacing, measured on retail ('Blade' at x 470, GoldenBoot-37/retail RC13 e0: the ink of B, l, a, d starts at x 471, 490, 497, 512). The columns are font0's metrics (left, right) and ink start:
         * B 12 54 14, l 24 44 28, a 16 50 15, d 12 50 12. Each glyph is drawn at its pen; the ink starts at pen + (ink - left) * k. */
        static const struct { char c; int left, right, ink; int retail; } g[4] = {{'B', 12, 54, 14, 471}, {'l', 24, 44, 28, 490}, {'a', 16, 50, 15, 497}, {'d', 12, 50, 12, 512}};
        const float k = 0.417f;
        float pen = 470.0f;
        for (int i = 0; i < 4; ++i) {
            const float ink = pen + (float)(g[i].ink - g[i].left) * k;
            assert(ink > (float)g[i].retail - 1.6f && ink < (float)g[i].retail + 1.6f);       /* the old rule (pen + left * k) put 'l' 5 pixels too far right */
            pen += p4_golden_camp_glyph_advance(g[i].c, g[i].left, g[i].right, k, 1.0f);
        }
        assert(p4_golden_camp_glyph_advance(' ', 0, 0, 1.0f, 1.0f) == 44.0f && p4_golden_camp_glyph_advance('x', 0, 0, 1.0f, 1.0f) == 64.0f);
    }
    {   /* the status page (measured on retail RC15 u2, Yosuke, level 99): the plate, the numbers, the heading and the footer */
        P4CampStatusPage pg;
        P4CampQuad q[200];
        int n, found_plate = 0, found_name = 0, found_attack = 0, digits = 0;
        memset(&pg, 0, sizeof pg);
        pg.level = 99; pg.hp = 573; pg.max_hp = 573; pg.sp = 409; pg.max_sp = 409; pg.persona_level = 99; pg.attack = 398; pg.defense = 280; pg.bust = P4_CAMP_BUST0 + 1;
        snprintf(pg.name, sizeof pg.name, "Yosuke Hanamura"); snprintf(pg.persona, sizeof pg.persona, "Takehaya Susano-o"); snprintf(pg.arcana, sizeof pg.arcana, "%s", p4_golden_camp_arcana_name(2));
        pg.alpha = pg.label_alpha = pg.bust_alpha = pg.footer_alpha = 255;
        n = p4_golden_camp_status_page_layout(&pg, q, 200);
        assert(n > 30 && !strcmp(pg.arcana, "Magician") && !strcmp(p4_golden_camp_arcana_name(0), ""));
        for (int i = 0; i < n; ++i) {
            if (q[i].sprite == P4_CAMP_RECT && q[i].x == 0.0f && q[i].y == 44.0f && q[i].w == 137.0f && q[i].r == 255 && q[i].g == 164) found_plate = 1;
            if (q[i].sprite == P4_CAMP_NAME && q[i].x == 142.0f && q[i].y == 50.0f && !strcmp(q[i].text, "Yosuke Hanamura")) found_name = 1;
            if (q[i].sprite == P4_CAMP_NAME && !strcmp(q[i].text, "Attack")) found_attack = 1;
            if (q[i].sprite >= 14 && q[i].sprite <= 23) ++digits;
        }
        assert(found_plate && found_name && found_attack && digits == 2 + 3 * 4 + 1 + 2 + 3 + 3);   /* level, HP / SP and their maxima, next exp (0), persona level, Attack, Defense */
        assert(p4_golden_camp_status_page_layout(&pg, q, 5) == 5);
        pg.footer_alpha = 0; pg.label_alpha = 0;
        assert(p4_golden_camp_status_page_layout(&pg, q, 200) < n);
    }
    {   /* the Persona page (retail RC15 u3, Yosuke's Takehaya Susano-o): resistances, stats, skills and the footer */
        P4CampStatusPersona pg;
        P4CampQuad q[300];
        int n, plates = 0, skills = 0, bars = 0, dashes = 0, resist_text = 0;
        memset(&pg, 0, sizeof pg);
        pg.level = 99; pg.art = 60; pg.stat[0] = 74; pg.stat[1] = 69; pg.stat[2] = 69; pg.stat[3] = 72; pg.stat[4] = 36;
        snprintf(pg.member, sizeof pg.member, "Yosuke"); snprintf(pg.persona, sizeof pg.persona, "Takehaya Susano-o"); snprintf(pg.arcana, sizeof pg.arcana, "Magician");
        snprintf(pg.resist[1], sizeof pg.resist[1], "%s", p4_golden_camp_affinity_text(0x01000000u)); snprintf(pg.resist[3], sizeof pg.resist[3], "%s", p4_golden_camp_affinity_text(0x08000000u));
        snprintf(pg.resist[4], sizeof pg.resist[4], "%s", p4_golden_camp_affinity_text(0x04000000u));
        for (int i = 0; i < 8; ++i) snprintf(pg.skill[i], sizeof pg.skill[i], "Skill %d", i);
        pg.alpha = pg.art_alpha = pg.label_alpha = pg.footer_alpha = 255;
        assert(!strcmp(pg.resist[1], "Nul") && !strcmp(pg.resist[3], "Wk") && !strcmp(pg.resist[4], "Dr") && !strcmp(p4_golden_camp_affinity_text(0x02000000u), "Rpl") &&
               !strcmp(p4_golden_camp_affinity_text(0x10000000u), "Rs") && !strcmp(p4_golden_camp_affinity_text(0), ""));
        n = p4_golden_camp_status_persona_layout(&pg, q, 300);
        for (int i = 0; i < n; ++i) {
            if (q[i].sprite == P4_CAMP_RECT && q[i].y == 204.0f && q[i].w == 52.0f) ++plates;
            if (q[i].sprite == P4_CAMP_RECT && q[i].w == 316.0f && q[i].h == 16.0f) ++bars;
            if (q[i].sprite == P4_CAMP_RECT && q[i].y == 216.0f && q[i].h == 4.0f) ++dashes;
            if (q[i].sprite == P4_CAMP_NAME && !strncmp(q[i].text, "Skill", 5)) ++skills;
            if (q[i].sprite == P4_CAMP_NAME && (!strcmp(q[i].text, "Nul") || !strcmp(q[i].text, "Wk") || !strcmp(q[i].text, "Dr"))) ++resist_text;
        }
        assert(plates == 7 && bars == 5 && skills == 8 && dashes == 4 && resist_text == 3 && q[0].sprite == P4_CAMP_PERSONA_ART && !strcmp(q[0].text, "60"));
        {   /* the 74 point bar's fill is 3.15 pixels per point (233 pixels on retail) */
            int fill = 0;
            for (int i = 0; i < n; ++i) if (q[i].sprite == P4_CAMP_RECT && q[i].x == 143.0f && q[i].y == 250.0f) fill = (int)(q[i].w + 0.5f);
            assert(fill == 233);
        }
        pg.art = 0; pg.footer_alpha = 0;
        assert(p4_golden_camp_status_persona_layout(&pg, q, 300) < n);
    }
    {   /* a name typed on the PS2 name entry is stored as pairs 0x80 (0x80 + glyph index): 'A' is 0x80 0xA1 (seen in a hidden Golden run, "AAAAAAAA"); frFont's index of a pair is xx - 0x80 and glyph g is ASCII 0x20 + g */
        char out[24];
        assert(p4_golden_camp_name_ascii(out, sizeof out, "\x80\xa1\x80\xa1\x80\xa1\x80\xa1\x80\xa1\x80\xa1\x80\xa1\x80\xa1") && !strcmp(out, "AAAAAAAA"));
        assert(p4_golden_camp_name_ascii(out, sizeof out, "Yosuke") && !strcmp(out, "Yosuke"));
        assert(p4_golden_camp_name_ascii(out, sizeof out, "\x80\xa0\x80\xc1\x80\xe0") == 0 && !strcmp(out, "@a"));
        assert(p4_golden_camp_name_ascii(out, 4, "\x80\xa1\x80\xa2\x80\xa3\x80\xa4") && !strcmp(out, "ABC"));
    }
    {   /* the Equip screen (measured on retail RC13): the member names are 236 x 32 bars at x 96 with pitch 36 and the selected one dark; the cards stand at x 414 bare (member phase) or on 344 x 84 bars at
         * x 522 with pitch 92 (slot phase, the selected card dark, the member's name on an orange tab) */
        P4CampQuad eq[200];
        P4CampEquip e;
        memset(&e, 0, sizeof e);
        e.members = 3; e.selected_member = 1; e.slots = 3; e.label_alpha = e.footer_alpha = 255;
        for (int i = 0; i < 3; ++i) { snprintf(e.member[i], sizeof e.member[i], "M%d", i); e.member_alpha[i] = 255; }
        for (int r = 0; r < 3; ++r) { snprintf(e.slot[r].label, sizeof e.slot[r].label, "Slot %d", r); snprintf(e.slot[r].name, sizeof e.slot[r].name, "Item %d", r); e.slot[r].icon = 51; e.slot[r].alpha = 255; }
        n = p4_golden_camp_equip_layout(&e, eq, 200);
        {   int bars = 0, dark = 0, tiles = 0, card_bars = 0, heading = 0, caption = 0;
            for (int i = 0; i < n; ++i) {
                if (eq[i].sprite == P4_CAMP_RECT && eq[i].w == 236.0f) { ++bars; assert(eq[i].x == 96.0f && eq[i].h == 32.0f && eq[i].y == 34.0f + 36.0f * (float)(bars - 1)); if (eq[i].r == 34) ++dark; }
                if (eq[i].sprite == P4_CAMP_RECT && eq[i].w == 42.0f) { ++tiles; assert(eq[i].x == 420.0f && eq[i].y == 106.0f + 92.0f * (float)(tiles - 1)); }
                if (eq[i].sprite == P4_CAMP_RECT && eq[i].w == 344.0f) ++card_bars;
                if (eq[i].sprite == 269) { ++heading; assert(eq[i].x == 22.0f && eq[i].y == 436.0f); }
                if (eq[i].sprite == 557) ++caption;
            }
            assert(bars == 3 && dark == 1 && tiles == 3 && card_bars == 0 && heading == 1 && caption == 1); }
        e.phase = 1; e.selected_slot = 0; e.tab_alpha = 255; e.members = 3;
        for (int i = 0; i < 3; ++i) e.member_alpha[i] = 0;
        for (int r = 0; r < 3; ++r) e.slot[r].bar_alpha = 255;
        n = p4_golden_camp_equip_layout(&e, eq, 200);
        {   int tab = 0, bars = 0, dark = 0, tiles = 0, heading = 0, caption = 0;
            for (int i = 0; i < n; ++i) {
                if (eq[i].sprite == P4_CAMP_RECT && eq[i].w == 236.0f) { ++tab; assert(eq[i].g == 164 && eq[i].y == 34.0f); }
                if (eq[i].sprite == P4_CAMP_RECT && eq[i].w == 344.0f) { ++bars; assert(eq[i].x == 522.0f && eq[i].h == 84.0f && eq[i].y == 98.0f + 92.0f * (float)(bars - 1)); if (eq[i].r == 34) ++dark; }
                if (eq[i].sprite == P4_CAMP_RECT && eq[i].w == 42.0f) { ++tiles; assert(eq[i].x == 528.0f); }
                if (eq[i].sprite == 269) { ++heading; assert(eq[i].x == 272.0f); }
                if (eq[i].sprite == 558) { ++caption; assert(eq[i].x == 241.0f); }
            }
            assert(tab == 1 && bars == 3 && dark == 1 && tiles == 3 && heading == 1 && caption == 1); }
        assert(!p4_golden_camp_equip_layout(NULL, eq, 200));
        e.members = 9; assert(!p4_golden_camp_equip_layout(&e, eq, 200));
        /* the list phase (retail RC25): the orange tab and band, rows at y 208 + 32 r (the selected one a dark 722 x 32 bar at x 186), two stats with change arrows and the count, a scroll bar past six rows */
        memset(&e, 0, sizeof e);
        e.phase = 2; e.members = 1; e.selected_member = 0; snprintf(e.member[0], sizeof e.member[0], "Yu"); e.kind = 0; e.nstat = 2; e.rows = 3; e.total = 9; e.selected = 1;
        e.tab_alpha = e.band_alpha = e.bar_alpha = e.scroll_alpha = e.card_alpha = e.caption_alpha = e.label_alpha = e.footer_alpha = 255;
        snprintf(e.band.name, sizeof e.band.name, "Band"); e.band.icon = 51; e.band.stat[0] = 408; e.band.stat[1] = 96; e.band.count = -1; e.band.alpha = e.band.icon_alpha = 255;
        for (int r = 0; r < 3; ++r) { snprintf(e.row[r].name, sizeof e.row[r].name, "Row %d", r); e.row[r].icon = 51; e.row[r].stat[0] = 100 + r; e.row[r].stat[1] = 50; e.row[r].arrow[0] = (int8_t)(r - 1); e.row[r].count = 1; e.row[r].alpha = e.row[r].icon_alpha = 255; }
        n = p4_golden_camp_equip_layout(&e, eq, 200);
        {   int tab = 0, band = 0, bar = 0, scroll = 0, down = 0, up = 0, heading = 0, caption = 0, times = 0;
            for (int i = 0; i < n; ++i) {
                if (eq[i].sprite == P4_CAMP_RECT && eq[i].w == 254.0f) { ++tab; assert(eq[i].x == 28.0f && eq[i].y == 121.0f); }
                if (eq[i].sprite == P4_CAMP_RECT && eq[i].w == 900.0f) { ++band; assert(eq[i].y == 157.0f); }
                if (eq[i].sprite == P4_CAMP_RECT && eq[i].w == 722.0f) { ++bar; assert(eq[i].x == 186.0f && eq[i].y == 240.0f && eq[i].h == 32.0f); }
                if (eq[i].sprite == P4_CAMP_RECT && eq[i].w == 12.0f) ++scroll;
                if (eq[i].sprite == 458) ++down;
                if (eq[i].sprite == 459) ++up;
                if (eq[i].sprite == 269) { ++heading; assert(eq[i].x == 698.0f && eq[i].y == 36.0f); }
                if (eq[i].sprite == 559) { ++caption; assert(eq[i].x == 25.0f); }
                if (eq[i].sprite == 162) ++times;
            }
            assert(tab == 1 && band == 1 && bar == 1 && scroll == 1 && down == 1 && up == 1 && heading == 1 && caption == 1 && times == 3); }
        e.info = 1;
        n = p4_golden_camp_equip_layout(&e, eq, 200);
        {   int card = 0, effect = 0, help = 0;
            for (int i = 0; i < n; ++i) {
                if (eq[i].sprite == P4_CAMP_RECT && eq[i].w == 722.0f && eq[i].h == 194.0f) { ++card; assert(eq[i].y == 218.0f); }
                if (eq[i].sprite == P4_CAMP_EFFECT) ++effect;
                if (eq[i].sprite == P4_CAMP_HELP) ++help;
            }
            assert(card == 1 && effect == 1 && help == 1); }
        e.rows = 7; assert(!p4_golden_camp_equip_layout(&e, eq, 200));
    }
    {   /* the Status screen's page 1 (retail RC15 u0): bars 338 x 32 at x 556, pitch 37.857 from y 34, the selected one dark with the grey PLV caption, the heading at (12, 12), the bust and its shadow at (135, 148) */
        P4CampQuad sq[200];
        P4CampStatusList st;
        memset(&st, 0, sizeof st);
        st.members = 3; st.selected = 1; st.bust = P4_CAMP_BUST0 + 1; st.label_alpha = st.caption_alpha = st.bust_alpha = st.footer_alpha = 255;
        for (int i = 0; i < 3; ++i) { snprintf(st.name[i], sizeof st.name[i], "M%d", i); st.level[i] = 99 - i; st.alpha[i] = 255; }
        n = p4_golden_camp_status_list_layout(&st, sq, 200);
        {   int bars = 0, dark = 0, plv = 0, busts = 0, heading = 0, caption = 0;
            for (int i = 0; i < n; ++i) {
                if (sq[i].sprite == P4_CAMP_RECT && sq[i].w == 338.0f) { ++bars; assert(sq[i].x == 556.0f && sq[i].h == 32.0f && sq[i].y > 33.9f + 37.8f * (float)(bars - 1) && sq[i].y < 34.1f + 37.9f * (float)(bars - 1)); if (sq[i].r == 34) ++dark; }
                if (sq[i].sprite == 304) ++plv;
                if (sq[i].sprite == P4_CAMP_BUST0 + 1) { ++busts; assert(sq[i].w == sq[i].h && sq[i].w > 400.0f); }
                if (sq[i].sprite == 271) { ++heading; assert(sq[i].x == 12.0f && sq[i].y == 12.0f); }
                if (sq[i].sprite == 561) ++caption;
            }
            assert(bars == 3 && dark == 1 && plv == 1 && busts == 2 && heading == 1 && caption == 1); }
        st.members = 9; assert(!p4_golden_camp_status_list_layout(&st, sq, 200));
    }
    {   /* the Persona list (retail RC14 r0..r4): twelve plates at y 8 + 36 r (122 wide, the cursor row 44 wider and dark with LV), digits ending at x 120, names from x 125, the orange dot on the active row, the art at the right,
         * the heading (270) at (12, 478), the caption (565) at (18, 445) and four prompts at x 588 / 659 / 740 / 820 with turned captions */
        P4CampQuad pq[200];
        P4CampPersonaList pl;
        memset(&pl, 0, sizeof pl);
        pl.rows = 12; pl.selected = 2; pl.art = 0x45; pl.label_alpha = pl.caption_alpha = pl.art_alpha = pl.footer_alpha = 255;
        for (int i = 0; i < 12; ++i) { snprintf(pl.row[i].name, sizeof pl.row[i].name, "P%d", i); pl.row[i].level = 99 - i; pl.row[i].present = i < 11; pl.row[i].alpha = 255; pl.row[i].dx = i == 2 ? 44.0f : 0.0f; }
        pl.row[1].active = 1;
        for (int k = 0; k < 4; ++k) { pl.prompt[k].kind = P4_CAMP_PROMPT_KEY; snprintf(pl.prompt[k].text, sizeof pl.prompt[k].text, "%c", 'A' + k); }
        n = p4_golden_camp_persona_list_layout(&pl, pq, 200);
        {   int plates = 0, dark = 0, lv = 0, dots = 0, arts = 0, heading = 0, caption = 0, turned = 0, tails = 0;
            for (int i = 0; i < n; ++i) {
                if (pq[i].sprite == P4_CAMP_RECT && pq[i].h == 32.0f) { ++plates; assert(pq[i].x == 0.0f && pq[i].y == 8.0f + 36.0f * (float)(plates - 1)); if (pq[i].r == 34) { ++dark; assert(pq[i].w == 166.0f); } else assert(pq[i].w == 122.0f && pq[i].g == 242); }
                if (pq[i].sprite == P4_CAMP_RECT && pq[i].h == 4.0f) { ++tails; assert(pq[i].y == 8.0f + 36.0f + 14.0f); }
                if (pq[i].sprite == 305) { ++lv; assert(pq[i].y > 80.0f && pq[i].y < 100.0f); }
                if (pq[i].sprite == 308) { ++dots; assert(pq[i].y > 44.0f && pq[i].y < 50.0f); }
                if (pq[i].sprite == P4_CAMP_PERSONA_ART) { ++arts; assert(atoi(pq[i].text) == 0x45); }
                if (pq[i].sprite == 270) { ++heading; assert(pq[i].x == 12.0f && pq[i].y == 478.0f); }
                if (pq[i].sprite == 565) { ++caption; assert(pq[i].x == 18.0f && pq[i].y == 445.0f); }
                if (pq[i].sprite == P4_CAMP_SPR_DISMISS || pq[i].sprite == P4_CAMP_SPR_PSTATUS || pq[i].sprite == P4_CAMP_SPR_ASSIGN || pq[i].sprite == P4_CAMP_SPR_BACK) { ++turned; assert(pq[i].centred && pq[i].x > 600.0f && pq[i].y > 440.0f && pq[i].y < 510.0f); }
            }
            assert(plates == 12 && dark == 1 && lv == 1 && dots == 1 && tails == 1 && arts == 1 && heading == 1 && caption == 1 && turned == 4); }
        {   /* the first digit of a two-digit level stands 31 left of the last; the cursor row's digits and name move with its slide */
            int digit_x[2] = {0, 0}, found = 0;
            for (int i = 0; i < n && found < 2; ++i) if (pq[i].sprite >= 14 && pq[i].sprite <= 23 && pq[i].y > 8.0f + 36.0f * 0.0f - 4.0f && pq[i].y < 8.0f - 2.0f) digit_x[found++] = (int)pq[i].x;
            assert(found == 2 && digit_x[1] - digit_x[0] == 31 && digit_x[1] == 83);
        }
        pl.footer_alpha = 0; pl.art = 0;
        n = p4_golden_camp_persona_list_layout(&pl, pq, 200);
        for (int i = 0; i < n; ++i) assert(pq[i].sprite != P4_CAMP_PERSONA_ART && pq[i].sprite != P4_CAMP_SPR_BACK);
        pl.rows = 13; assert(!p4_golden_camp_persona_list_layout(&pl, pq, 200));
    }
    {   /* the S.Link list (retail RC16 l1 / l2, RC28): five bands of 70 at y 108 + 74 r (the cursor row dark), the six four-pixel lines, the card + Max label, the arcana plate, the ten-window bar, the name, the bust with its
         * shadow, the heading (272), the caption (567), a scroll bar past five rows and the Details / Back prompts */
        P4CampQuad lq[200];
        P4CampSlinkList sl;
        memset(&sl, 0, sizeof sl);
        sl.rows = 5; sl.selected = 1; sl.total = 21; sl.first = 3; sl.bust = P4_CAMP_BUST0; sl.label_alpha = sl.caption_alpha = sl.bust_alpha = sl.scroll_alpha = sl.footer_alpha = 255;
        for (int i = 0; i < 5; ++i) { snprintf(sl.row[i].name, sizeof sl.row[i].name, "Link %d", i); snprintf(sl.row[i].arcana, sizeof sl.row[i].arcana, "Fool"); sl.row[i].rank = i == 4 ? 7 : 10; sl.row[i].mode = i == 4 ? 0 : 1; sl.row[i].alpha = 255; }
        for (int k = 0; k < 2; ++k) { sl.prompt[k].kind = P4_CAMP_PROMPT_KEY; snprintf(sl.prompt[k].text, sizeof sl.prompt[k].text, "%c", 'A' + k); }
        n = p4_golden_camp_slink_list_layout(&sl, lq, 200);
        {   int bands = 0, dark = 0, lines = 0, busts = 0, heading = 0, caption = 0, max_labels = 0, rank_labels = 0, windows = 0, thumb = 0, turned = 0;
            for (int i = 0; i < n; ++i) {
                if (lq[i].sprite == P4_CAMP_RECT && lq[i].w == 960.0f && lq[i].h == 70.0f) { ++bands; assert(lq[i].y == 108.0f + 74.0f * (float)(bands - 1)); if (lq[i].r == 37) ++dark; }
                if (lq[i].sprite == P4_CAMP_RECT && lq[i].w == 960.0f && lq[i].h == 4.0f) { ++lines; assert(lq[i].y == 104.0f + 74.0f * (float)(lines - 1)); }
                if (lq[i].sprite == P4_CAMP_BUST0) { ++busts; assert(lq[i].w == 512.0f); }
                if (lq[i].sprite == 272) { ++heading; assert(lq[i].x == 600.0f && lq[i].y == 18.0f); }
                if (lq[i].sprite == 567) { ++caption; assert(lq[i].x == 24.0f && lq[i].y == 495.0f); }
                if (lq[i].sprite == 330) ++max_labels;
                if (lq[i].sprite == 331) ++rank_labels;
                if (lq[i].sprite == P4_CAMP_RECT && lq[i].w == 28.0f && lq[i].h == 6.0f) ++windows;
                if (lq[i].sprite == P4_CAMP_RECT && lq[i].w == 7.0f && lq[i].h == 30.0f) { ++thumb; assert(lq[i].y > 294.0f); }
                if (lq[i].sprite == P4_CAMP_SPR_DETAILS || lq[i].sprite == P4_CAMP_SPR_BACK) { ++turned; assert(lq[i].centred); }
            }
            assert(bands == 5 && dark == 1 && lines == 6 && busts == 2 && heading == 1 && caption == 1 && max_labels == 4 && rank_labels == 1 && windows == 50 && thumb == 1 && turned == 2); }
        sl.total = 5; n = p4_golden_camp_slink_list_layout(&sl, lq, 200);
        for (int i = 0; i < n; ++i) assert(!(lq[i].sprite == P4_CAMP_RECT && lq[i].w == 7.0f));
        sl.rows = 6; assert(!p4_golden_camp_slink_list_layout(&sl, lq, 200));
    }
    puts("golden_camp_layout: ok");
    return 0;
}
