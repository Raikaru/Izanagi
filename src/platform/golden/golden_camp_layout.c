/* Golden's camp main menu layout (include/p4pc/golden_camp_layout.h). Measured on retail frames; original code. */
#include "p4pc/golden_camp_layout.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { YEN = 1, DIGIT0 = 2, COMMA = 12 };
/* option ids 0..6 are the PS2 options (Skill, Item, Equip, Persona, Status, S.Link, System), 7 is Golden's Quest: the sprite of its big label, small label and one-line description */
static const int16_t LABEL_BIG[8] = {267, 268, 269, 270, 271, 272, 273, 275}, LABEL_SMALL[8] = {278, 279, 280, 281, 282, 283, 284, 285}, HELP[8] = {287, 288, 289, 290, 291, 292, 293, 294};
static int push(P4CampQuad *q, int *n, int max, int sprite, float x, float y, float w, float h, unsigned r, unsigned g, unsigned b, unsigned a)
{
    if (*n >= max || !a) return 0;
    memset(&q[*n], 0, sizeof q[*n]);
    q[*n].sprite = (int16_t)sprite; q[*n].x = x; q[*n].y = y; q[*n].w = w; q[*n].h = h;
    q[*n].r = (uint8_t)r; q[*n].g = (uint8_t)g; q[*n].b = (uint8_t)b; q[*n].a = (uint8_t)a;
    ++*n;
    return 1;
}
static void push_centred(P4CampQuad *q, int *n, int max, int sprite, float x, float y, unsigned a)
{
    if (push(q, n, max, sprite, x, y, 0, 0, 255, 255, 255, a)) q[*n - 1].centred = 1;
}
/* The footer, measured on the retail frame (OK / Back with the key plates at the bottom right): the 80 x 80 key plates (half size 40, the plate 28 wide inside) at
 * (775, 503) and (856, 503), the captions turned 30 degrees counter-clockwise, centred at (825.5, 504) and (913, 500). */
static void footer(const P4CampMenu *m, P4CampQuad *out, int *n, int max)
{
    static const float plate_x[2] = {775.0f, 856.0f}, caption_x[2] = {825.5f, 914.0f}, caption_y[2] = {504.0f, 499.0f};
    if (!m->footer_alpha) return;
    for (int i = 0; i < 2; ++i) {
        const P4CampPrompt *p = &m->prompt[i];
        const float x = plate_x[i] + m->footer_slide;
        if (p->kind == P4_CAMP_PROMPT_PLATE) push(out, n, max, P4_CAMP_SPR_KB0 + p->sprite, x, 503.0f, 0, 0, 255, 255, 255, m->footer_alpha);
        else if (p->kind == P4_CAMP_PROMPT_PAD) push(out, n, max, p->sprite, x, 503.0f, 0, 0, 255, 255, 255, m->footer_alpha);
        else if (p->kind == P4_CAMP_PROMPT_KEY) {
            push(out, n, max, P4_CAMP_SPR_KB0 + P4_CAMP_KB_BLANK, x, 503.0f, 0, 0, 255, 255, 255, m->footer_alpha);
            if (push(out, n, max, P4_CAMP_TEXT, x + 20.0f, 523.0f, strlen(p->text) > 1 ? 0.7f : 1.0f, 0, 255, 255, 255, m->footer_alpha)) {
                out[*n - 1].centred = 1;
                snprintf(out[*n - 1].text, sizeof out[*n - 1].text, "%s", p->text);
            }
        }
        push_centred(out, n, max, i == 0 ? P4_CAMP_SPR_OK : P4_CAMP_SPR_BACK, caption_x[i] + m->footer_slide, caption_y[i], m->footer_alpha);
    }
}
int p4_golden_camp_menu_layout(const P4CampMenu *m, P4CampQuad *out, int max)
{
    int n = 0;
    if (!m || !out || m->count < 1 || m->count > P4_CAMP_OPTIONS) return 0;
    for (int row = 0; row < m->count; ++row) {
        const int option = m->option[row];
        const float slide = m->slide[row] * 1.5f;
        if (row == m->selection) push(out, &n, max, LABEL_BIG[option & 7], 230.0f + slide, 49.0f + 40.0f * (float)row + m->rise[row], 0, 0, 255, 255, 255, m->alpha[row]);
        else push(out, &n, max, LABEL_SMALL[option & 7], 230.0f + slide, (row < m->selection ? 41.0f : 80.0f) + 40.0f * (float)row, 0, 0, 255, 255, 255, m->alpha[row]);
    }
    if (m->selection >= 0 && m->selection < m->count) push(out, &n, max, HELP[m->option[m->selection] & 7], 227.0f, 430.0f, 0, 0, 255, 255, 255, m->help_alpha);
    /* the money plate: a dark bar along the bottom edge, the yen sign standing on it and the grouped digits in Golden's italic digit sprites */
    if (m->money_alpha) {
        char text[24];
        float x = 60.0f;
        push(out, &n, max, P4_CAMP_RECT, 0.0f, 495.0f, 265.0f, 31.0f, 34, 34, 34, m->money_alpha);
        push(out, &n, max, YEN, 12.0f, 468.0f, 0, 0, 255, 255, 255, m->money_alpha);
        snprintf(text, sizeof text, "%lld", (long long)(m->money < 0 ? 0 : m->money));
        {
            const size_t len = strlen(text);
            for (size_t i = 0; i < len; ++i) {
                push(out, &n, max, DIGIT0 + (text[i] - '0'), x, 499.0f, 0, 0, 255, 255, 255, m->money_alpha);
                x += 21.0f;
                if (i + 1 < len && (len - i - 1) % 3 == 0) { push(out, &n, max, COMMA, x, 499.0f, 0, 0, 255, 255, 255, m->money_alpha); x += 13.0f; }
            }
        }
    }
    footer(m, out, &n, max);
    return n;
}

/* ---- the Item screen ------------------------------------------------------------------------------------------------------------------------------------------ */
/* Measured on retail frames (E:/p4pc-out/GoldenBoot-34/retail/frames_RC8, RC9b; notes in docs/golden_mode/camp-native.md). */
static void put_prompt(P4CampQuad *out, int *n, int max, const P4CampPrompt *p, float x, unsigned alpha)
{
    if (p->kind == P4_CAMP_PROMPT_PLATE) push(out, n, max, P4_CAMP_SPR_KB0 + p->sprite, x, 503.0f, 0, 0, 255, 255, 255, alpha);
    else if (p->kind == P4_CAMP_PROMPT_PAD) push(out, n, max, p->sprite, x, 503.0f, 0, 0, 255, 255, 255, alpha);
    else if (p->kind == P4_CAMP_PROMPT_KEY) {
        push(out, n, max, P4_CAMP_SPR_KB0 + P4_CAMP_KB_BLANK, x, 503.0f, 0, 0, 255, 255, 255, alpha);
        if (push(out, n, max, P4_CAMP_TEXT, x + 20.0f, 523.0f, strlen(p->text) > 1 ? 0.7f : 1.0f, 0, 255, 255, 255, alpha)) {
            out[*n - 1].centred = 1;
            snprintf(out[*n - 1].text, sizeof out[*n - 1].text, "%s", p->text);
        }
    }
}
/* a number in Golden's italic digit sprites (2..11), right edge `right`, top `y`, `scale` of the sprite's own size, advance `adv` */
static void put_number(P4CampQuad *out, int *n, int max, long v, float right, float y, float scale, float adv, unsigned r, unsigned g, unsigned b, unsigned a)
{
    char text[16];
    size_t len;
    snprintf(text, sizeof text, "%ld", v < 0 ? 0 : v);
    len = strlen(text);
    for (size_t i = 0; i < len; ++i)
        push(out, n, max, DIGIT0 + (text[i] - '0'), right - 30.0f * scale - adv * (float)(len - 1 - i), y, 30.0f * scale, 24.0f * scale, r, g, b, a);
}
/* One member's plate (the list phase shows all of them, the target phase highlights one), measured on retail (E:/p4pc-out/GoldenBoot-36/retail/frames_RC21 t0 / t1 / t5, a party of four, plate pitch 96):
 * the light plate is an opaque (255, 255, 127) rectangle x 0..95, 90 high, with the level in orange-yellow digits (the 44 x 38 sprites 14..23, boxes at x 28 + 30 i), grey-yellow HP / SP captions, the name
 * and the two values beside it and the gauges (x 180, 140 x 14: a black frame, the gradient fill 132 x 10 inset by 4 and 2, the black track showing for what is missing). The highlighted member's plate is
 * dark (34, 34, 34), 135 wide, white digits, everything else 40 pixels further right (digits 38). `top` is the plate's top edge. */
static void gauge(P4CampQuad *out, int *n, int max, float x, float y, int cur, int mx, int sp, unsigned a)
{
    const float ratio = mx > 0 ? (float)(cur < 0 ? 0 : cur) / (float)mx : 0.0f, fill = 132.0f * (ratio > 1.0f ? 1.0f : ratio);
    static const uint8_t from[2][3] = {{255, 233, 96}, {136, 255, 94}}, to[2][3] = {{255, 250, 176}, {169, 255, 140}};
    push(out, n, max, P4_CAMP_RECT, x, y, 140.0f, 14.0f, 0, 0, 0, a);
    for (int k = 0; k < 8 && fill > 0.0f; ++k) {
        const float x0 = 16.5f * (float)k, w = fill - x0 < 16.5f ? fill - x0 : 16.5f, t = ((float)k + 0.5f) / 8.0f;
        if (w <= 0.0f) break;
        push(out, n, max, P4_CAMP_RECT, x + 4.0f + x0, y + 2.0f, w, 10.0f, (unsigned)((float)from[sp][0] + t * (float)(to[sp][0] - from[sp][0])), (unsigned)((float)from[sp][1] + t * (float)(to[sp][1] - from[sp][1])),
            (unsigned)((float)from[sp][2] + t * (float)(to[sp][2] - from[sp][2])), a);
    }
}
static void member_plate(P4CampQuad *out, int *n, int max, const P4CampMember *p, float top)
{
    const unsigned a = p->alpha;
    const int dark = p->highlight == 1, orange = p->highlight == 2;
    const float dx = dark ? 40.0f : 0.0f;
    char text[8];
    size_t len;
    if (!a) return;
    if (dark) push(out, n, max, P4_CAMP_RECT, 0.0f + p->dx, top, 135.0f, 90.0f, 34, 34, 34, a);
    else if (orange) push(out, n, max, P4_CAMP_RECT, 0.0f + p->dx, top, 96.0f, 90.0f, 255, 164, 0, a);
    else push(out, n, max, P4_CAMP_RECT, 0.0f + p->dx, top, 96.0f, 90.0f, 255, 255, 127, a);
    snprintf(text, sizeof text, "%d", p->level < 0 ? 0 : p->level % 100);
    len = strlen(text);
    if (dark) push(out, n, max, 304, 24.0f + p->dx, top + 14.0f, 52.0f, 18.0f, 76, 76, 76, a);
    for (size_t i = 0; i < len; ++i)
        push(out, n, max, 14 + (text[i] - '0'), (dark ? 66.0f : 28.0f) + 30.0f * (float)(i + (len < 2)) + p->dx, top, 0, 0, dark ? 255 : 255, dark ? 255 : orange ? 236 : 215, dark ? 255 : orange ? 90 : 23, a);
    if (push(out, n, max, P4_CAMP_NAME, 102.0f + dx + p->dx, top + 6.0f, 1.0f, 0, dark ? 34 : 247, dark ? 34 : 124, dark ? 34 : 0, a)) snprintf(out[*n - 1].text, sizeof out[*n - 1].text, "%s", p->name);
    push(out, n, max, 301, 44.0f + dx + p->dx, top + 39.0f, 0, 0, dark ? 120 : 255, dark ? 120 : orange ? 236 : 215, dark ? 120 : orange ? 90 : 23, a);
    push(out, n, max, 302, 44.0f + dx + p->dx, top + 63.0f, 0, 0, dark ? 120 : 255, dark ? 120 : orange ? 236 : 215, dark ? 120 : orange ? 90 : 23, a);
    put_number(out, n, max, p->hp, 172.0f + dx + p->dx, top + 38.0f, 0.8f, 20.0f, dark ? 34 : 247, dark ? 34 : 124, dark ? 34 : 0, a);
    put_number(out, n, max, p->sp, 172.0f + dx + p->dx, top + 62.0f, 0.8f, 20.0f, dark ? 34 : 247, dark ? 34 : 124, dark ? 34 : 0, a);
    gauge(out, n, max, 180.0f + dx + p->dx, top + 43.0f, p->hp, p->hp_max, 0, a);
    gauge(out, n, max, 180.0f + dx + p->dx, top + 67.0f, p->sp, p->sp_max, 1, a);
}
/* The target phase of the Item screen ("Use it on whom?"): the item's orange card where the list was, the party plates, the heading and the Use / Back footer. */
static int item_target_layout(const P4CampItem *m, P4CampQuad *out, int max)
{
    enum { CARD_X = 392, CARD_Y = 40, CARD_W = 464, CARD_H = 180 };
    int n = 0;
    for (int i = 0; i < m->members && i < P4_CAMP_MEMBERS; ++i) member_plate(out, &n, max, &m->member[i], 45.0f + 96.0f * (float)i);
    /* the heading and its line stand further right than in the list phase (retail t1: 'Item' at (426, 442), 'Use it on whom?' at (300, 504)) */
    if (m->label_alpha) push(out, &n, max, 268, 426.0f, 442.0f, 0, 0, 255, 255, 255, m->label_alpha);
    if (m->caption && m->caption_alpha) push(out, &n, max, m->caption, 300.0f, 504.0f, 0, 0, 255, 255, 255, m->caption_alpha);
    if (m->card_alpha) {
        const unsigned a = m->card_alpha;
        push(out, &n, max, P4_CAMP_RECT, (float)CARD_X, (float)CARD_Y, (float)CARD_W, (float)CARD_H, 255, 164, 0, a);
        push(out, &n, max, P4_CAMP_RECT, (float)CARD_X, 74.0f, (float)CARD_W, 6.0f, 207, 107, 0, a);
        if (m->card_icon > 0) push(out, &n, max, m->card_icon, 403.0f, 42.0f, 0, 0, 34, 34, 34, a);
        if (push(out, &n, max, P4_CAMP_NAME, 449.0f, 45.0f, 1.0f, 0, 34, 34, 34, a)) snprintf(out[n - 1].text, sizeof out[n - 1].text, "%s", m->card_name);
        push(out, &n, max, 162, 756.0f, 50.0f, 0, 0, 34, 34, 34, a);
        put_number(out, &n, max, m->card_count, 831.0f, 46.0f, 1.0f, 21.0f, 34, 34, 34, a);
        push(out, &n, max, 307, 410.0f, 80.0f, 0, 0, 207, 107, 0, a);
        if (push(out, &n, max, P4_CAMP_HELP, 436.0f, 104.0f, 0, 0, 255, 254, 128, a)) snprintf(out[n - 1].text, sizeof out[n - 1].text, "%d", m->info_item);
    }
    if (m->footer_alpha) {
        const unsigned a = m->footer_alpha;
        const float s = m->footer_slide;
        put_prompt(out, &n, max, &m->prompt[3], 775.0f + s, a);
        put_prompt(out, &n, max, &m->prompt[4], 856.0f + s, a);
        push_centred(out, &n, max, P4_CAMP_SPR_USE, 832.5f + s, 504.0f, a);
        push_centred(out, &n, max, P4_CAMP_SPR_BACK, 922.0f + s, 499.0f, a);
    }
    return n;
}
int p4_golden_camp_item_layout(const P4CampItem *m, P4CampQuad *out, int max)
{
    if (m && out && m->target) return item_target_layout(m, out, max);
    enum { ROW_X = 392, ROW_Y = 42, ROW_W = 464, ROW_H = 32 };
    static const float key_x[5] = {581.0f, 610.0f, 694.0f, 775.0f, 856.0f};
    int n = 0;
    if (!m || !out || m->rows < 0 || m->rows > P4_CAMP_ITEM_ROWS) return 0;
    /* every party member's plate (the list phase; the target phase highlights one) */
    for (int i = 0; i < m->members && i < P4_CAMP_MEMBERS; ++i) member_plate(out, &n, max, &m->member[i], 45.0f + 96.0f * (float)i);
    if (m->label_alpha) push(out, &n, max, 268, 154.0f, 442.0f, 0, 0, 255, 255, 255, m->label_alpha);
    if (m->caption && m->caption_alpha) push(out, &n, max, m->caption, 112.0f, 504.0f, 0, 0, 255, 255, 255, m->caption_alpha);
    /* the highlight bar, then the rows */
    if (m->selected >= 0 && m->selected < m->rows && m->bar_alpha)
        push(out, &n, max, P4_CAMP_RECT, (float)ROW_X + m->bar_dx, (float)(ROW_Y + ROW_H * m->selected), (float)ROW_W, (float)ROW_H, 34, 34, 34, m->bar_alpha);
    for (int r = 0; r < m->rows; ++r) {
        const P4CampItemRow *row = &m->row[r];
        const float top = (float)(ROW_Y + ROW_H * r) + 0.0f;
        const int sel = r == m->selected;
        const unsigned cr = sel ? 255 : 240, cg = sel ? 255 : 120, cb = sel ? 255 : 20;
        if (row->icon > 0) push(out, &n, max, row->icon, 403.0f + row->dx, top, 0, 0, cr, cg, cb, row->icon_alpha);
        if (push(out, &n, max, P4_CAMP_NAME, 449.0f + row->dx, top + 3.0f, 1.0f, 0, cr, cg, cb, row->text_alpha)) snprintf(out[n - 1].text, sizeof out[n - 1].text, "%s", row->name);
        push(out, &n, max, 162, 756.0f + row->dx, top + 8.0f, 0, 0, cr, cg, cb, row->text_alpha);
        put_number(out, &n, max, row->count, 831.0f + row->dx, top + 4.0f, 1.0f, 21.0f, cr, cg, cb, row->text_alpha);
    }
    /* the Show Info card under the selected row: a dark panel over the rows below it, the 'Help' title and the item's help text (measured on RC9b a4) */
    if (m->info && m->card_alpha && m->selected >= 0 && m->selected < m->rows) {
        const float top = (float)(ROW_Y + ROW_H * (m->selected + 1));
        if (push(out, &n, max, P4_CAMP_RECT, (float)ROW_X, top, (float)ROW_W, 145.0f, 20, 20, 20, m->card_alpha * 204 / 255)) out[n - 1].front = 1;
        push(out, &n, max, 533, 396.0f, top + 2.0f, 0, 0, 150, 150, 150, m->card_alpha * 150 / 255);
        if (push(out, &n, max, P4_CAMP_HELP, 436.0f, top + 28.0f, 0, 0, 255, 255, 255, m->card_alpha)) snprintf(out[n - 1].text, sizeof out[n - 1].text, "%d", m->info_item);
    }
    /* the scroll bar: a dark track with a lighter inside, the thumb is the dark part that moves */
    if (m->scroll_alpha && m->total > 0) {
        const float track = 179.0f, thumb = m->total > P4_CAMP_ITEM_ROWS ? fmaxf(24.0f, track * (float)P4_CAMP_ITEM_ROWS / (float)m->total) : track;
        const int span = m->total - P4_CAMP_ITEM_ROWS;
        const float at = span > 0 ? (track - thumb) * (float)(m->first < 0 ? 0 : m->first > span ? span : m->first) / (float)span : 0.0f;
        push(out, &n, max, P4_CAMP_RECT, 863.0f, 44.0f, 16.0f, 183.0f, 20, 20, 20, m->scroll_alpha);
        push(out, &n, max, P4_CAMP_RECT, 866.0f, 47.0f, 10.0f, track, 255, 240, 60, m->scroll_alpha);
        push(out, &n, max, P4_CAMP_RECT, 866.0f, 47.0f + at, 10.0f, thumb, 34, 34, 34, m->scroll_alpha);
    }
    /* the footer: Q E (switch category), F (show / hide info), Space (OK), C (back) */
    if (m->footer_alpha) {
        const unsigned a = m->footer_alpha;
        const float s = m->footer_slide;
        for (int i = 0; i < 5; ++i) put_prompt(out, &n, max, &m->prompt[i], key_x[i] + s, a);
        push_centred(out, &n, max, P4_CAMP_SPR_SWITCH, 714.0f + s, 479.0f, a);
        push_centred(out, &n, max, m->info ? P4_CAMP_SPR_HIDE : P4_CAMP_SPR_SHOW, 771.0f + s, 492.0f, a);
        push_centred(out, &n, max, P4_CAMP_SPR_OK, 832.5f + s, 504.0f, a);
        push_centred(out, &n, max, P4_CAMP_SPR_BACK, 922.0f + s, 499.0f, a);
    }
    return n;
}

/* ---- the Skill screen ---------------------------------------------------------------------------------------------------------------------------------------- */
int p4_golden_camp_skill_layout(const P4CampSkill *m, P4CampQuad *out, int max)
{
    enum { ROW_X = 392, ROW_Y = 42, ROW_W = 464, ROW_H = 32 };
    static const float key_x[3] = {694.0f, 775.0f, 856.0f};
    int n = 0;
    if (!m || !out || m->rows < 0 || m->rows > P4_CAMP_SKILL_ROWS) return 0;
    for (int i = 0; i < m->members && i < P4_CAMP_MEMBERS; ++i) member_plate(out, &n, max, &m->member[i], 45.0f + 96.0f * (float)i);
    /* heading and the line under it: at the left while a member is chosen, further right once the list is open (retail s0 / s4: 'Skill' at (28, 440) / (218, 440), the line at (31, 505) / (105, 505)) */
    if (m->label_alpha) {
        push(out, &n, max, 267, m->list_phase ? 218.0f : 28.0f, 440.0f, 0, 0, 255, 255, 255, m->label_alpha);
        push(out, &n, max, m->list_phase ? 553 : 552, m->list_phase ? 105.0f : 31.0f, 504.0f, 0, 0, 255, 255, 255, m->label_alpha);
    }
    if (m->selected >= 0 && m->selected < m->rows && m->bar_alpha)
        push(out, &n, max, P4_CAMP_RECT, (float)ROW_X, (float)(ROW_Y + ROW_H * m->selected), (float)ROW_W, (float)ROW_H, 34, 34, 34, m->bar_alpha);
    for (int r = 0; r < m->rows; ++r) {
        const P4CampSkillRow *row = &m->row[r];
        const float top = (float)(ROW_Y + ROW_H * r);
        const int sel = r == m->selected;
        const unsigned cr = sel ? 255 : 247, cg = sel ? 255 : 124, cb = sel ? 255 : 0, ur = sel ? 176 : 236, ug = sel ? 176 : 156, ub = sel ? 176 : 0;
        if (row->icon > 0) push(out, &n, max, row->icon, 403.0f + row->dx, top, 0, 0, cr, cg, cb, row->icon_alpha);
        if (push(out, &n, max, P4_CAMP_NAME, 449.0f + row->dx, top + 3.0f, 1.0f, 0, cr, cg, cb, row->text_alpha)) snprintf(out[n - 1].text, sizeof out[n - 1].text, "%s", row->name);
        if (row->hp > 0 || row->sp > 0) {
            put_number(out, &n, max, row->hp > 0 ? row->hp : row->sp, 788.0f + row->dx, top + 4.0f, 0.8f, 20.0f, cr, cg, cb, row->text_alpha);
            push(out, &n, max, row->hp > 0 ? 301 : 302, 801.0f + row->dx, top + 8.0f, 36.0f, 16.0f, ur, ug, ub, row->text_alpha);
        } else {
            for (int k = 0; k < 3; ++k) push(out, &n, max, P4_CAMP_RECT, 741.0f + 36.0f * (float)k + row->dx, top + 16.0f, 28.0f, 4.0f, ur == 176 ? 176 : 247, ur == 176 ? 176 : 124, ur == 176 ? 176 : 0, row->text_alpha);
        }
    }
    if (m->scroll_alpha && m->total > P4_CAMP_SKILL_ROWS) {              /* retail shows the bar only for a list longer than its eight rows */
        const float track = 179.0f, thumb = m->total > P4_CAMP_SKILL_ROWS ? fmaxf(24.0f, track * (float)P4_CAMP_SKILL_ROWS / (float)m->total) : track;
        const int span = m->total - P4_CAMP_SKILL_ROWS;
        const float at = span > 0 ? (track - thumb) * (float)(m->first < 0 ? 0 : m->first > span ? span : m->first) / (float)span : 0.0f;
        push(out, &n, max, P4_CAMP_RECT, 863.0f, 44.0f, 16.0f, 183.0f, 20, 20, 20, m->scroll_alpha);
        push(out, &n, max, P4_CAMP_RECT, 866.0f, 47.0f, 10.0f, track, 255, 240, 60, m->scroll_alpha);
        push(out, &n, max, P4_CAMP_RECT, 866.0f, 47.0f + at, 10.0f, thumb, 34, 34, 34, m->scroll_alpha);
    }
    if (m->footer_alpha) {
        const unsigned a = m->footer_alpha;
        const float s = m->footer_slide;
        if (m->list_phase) {
            put_prompt(out, &n, max, &m->prompt[0], key_x[0] + s, a);
            push_centred(out, &n, max, P4_CAMP_SPR_SHOW, 771.0f + s, 492.0f, a);
        }
        put_prompt(out, &n, max, &m->prompt[1], key_x[1] + s, a);
        put_prompt(out, &n, max, &m->prompt[2], key_x[2] + s, a);
        push_centred(out, &n, max, P4_CAMP_SPR_OK, 832.5f + s, 504.0f, a);
        push_centred(out, &n, max, P4_CAMP_SPR_BACK, 922.0f + s, 499.0f, a);
    }
    return n;
}

/* ---- the Equip screen ---------------------------------------------------------------------------------------------------------------------------------------- */
static void name_text_t(P4CampQuad *out, int *n, int max, float x, float y, float track, int centred, unsigned r, unsigned g, unsigned b, unsigned a, const char *text)
{
    if (push(out, n, max, P4_CAMP_NAME, x, y, 1.0f, track, r, g, b, a)) {
        out[*n - 1].centred = (uint8_t)centred;
        snprintf(out[*n - 1].text, sizeof out[*n - 1].text, "%s", text);
    }
}
static void name_text(P4CampQuad *out, int *n, int max, float x, float y, int centred, unsigned r, unsigned g, unsigned b, unsigned a, const char *text)
{
    name_text_t(out, n, max, x, y, 1.0f, centred, r, g, b, a, text);
}
static void equip_row(P4CampQuad *out, int *n, int max, const P4CampEquipRow *r, float top, int sel, int band, int nstat, float x0)
{
    const unsigned a = r->alpha;
    const unsigned cr = band || sel ? (band ? 34 : 255) : 247, cg = band || sel ? (band ? 34 : 255) : 124, cb = band || sel ? (band ? 34 : 255) : 0;
    if (r->icon > 0) push(out, n, max, r->icon, x0 + 201.0f + r->dx, top + (band ? 0.0f : 0.0f), 0, 0, cr, cg, cb, r->icon_alpha);
    name_text_t(out, n, max, x0 + 243.0f + r->dx, top + (band ? 5.0f : 3.0f), 1.0f, 0, cr, cg, cb, a, r->name);
    if (nstat == 2) {
        const float right[2] = {band ? 609.0f : 605.0f, band ? 751.0f : 747.0f};
        for (int k = 0; k < 2; ++k) {
            put_number(out, n, max, r->stat[k], right[k] + r->dx, top + (band ? 5.0f : 3.0f), 1.0f, 21.0f, cr, cg, cb, a);
            if (r->arrow[k]) push(out, n, max, r->arrow[k] > 0 ? 459 : 458, right[k] + 12.0f + r->dx, top + 5.0f, 0, 0, cr, cg, cb, a);
        }
    } else {
        for (int k = 0; k < 4; ++k) push(out, n, max, P4_CAMP_RECT, 570.0f + 56.0f * (float)k + r->dx, top + 14.0f, 28.0f, 4.0f, cr, cg, cb, a);
    }
    if (!band && r->count >= 0) {
        push(out, n, max, 162, 802.0f + r->dx, top + 8.0f, 0, 0, cr, cg, cb, a);
        put_number(out, n, max, r->count, 870.0f + r->dx, top + 3.0f, 1.0f, 21.0f, cr, cg, cb, a);
    }
}
static int equip_list_layout(const P4CampEquip *m, P4CampQuad *out, int max)
{
    static const float key_x[5] = {590.0f, 619.0f, 701.0f, 782.0f, 864.0f}, label_x[3] = {79.0f, 58.0f, 42.0f};
    static const int16_t label_sprite[3] = {433, 434, 435};
    int n = 0;
    if (m->rows < 0 || m->rows > P4_CAMP_EQUIP_ROWS || m->kind < 0 || m->kind > 2) return 0;
    /* the camp's turning flower (the PS2 draws it rotating, here it stands still): the paler copy behind the orange one */
    push(out, &n, max, 328, 810.0f, 30.0f, 0, 0, 255, 255, 129, m->label_alpha);
    push(out, &n, max, 328, 836.0f, -4.0f, 0, 0, 251, 162, 0, m->label_alpha);
    push(out, &n, max, 269, 698.0f, 36.0f, 0, 0, 255, 255, 255, m->label_alpha);
    if (m->caption_alpha) push(out, &n, max, 559, 25.0f, 504.0f, 0, 0, 255, 255, 255, m->caption_alpha);
    if (m->selected_member >= 0 && m->selected_member < m->members) {
        push(out, &n, max, P4_CAMP_RECT, 28.0f, 121.0f, 254.0f, 36.0f, 255, 164, 0, m->tab_alpha);
        name_text(out, &n, max, 155.0f, 127.0f, 1, 34, 34, 34, m->tab_alpha, m->member[m->selected_member]);
    }
    push(out, &n, max, P4_CAMP_RECT, 28.0f, 157.0f, 900.0f, 44.0f, 255, 164, 0, m->band_alpha);
    push(out, &n, max, label_sprite[m->kind], label_x[m->kind], 166.0f, 0, 0, 255, 255, 170, m->band_alpha);
    if (m->nstat == 2) {
        const char *h0 = m->kind == 0 ? "Attack" : "Defense", *h1 = m->kind == 0 ? "Hit" : "Evasion";
        name_text(out, &n, max, m->kind == 0 ? 551.0f : 543.0f, 131.0f, 0, 247, 124, 0, m->band_alpha, h0);
        name_text(out, &n, max, m->kind == 0 ? 692.0f : 683.0f, 131.0f, 0, 247, 124, 0, m->band_alpha, h1);
    }
    equip_row(out, &n, max, &m->band, 163.0f, 0, 1, m->nstat, 0.0f);
    if (m->info) {
        const float top = 218.0f;
        if (m->selected >= 0 && m->selected < m->rows) {
            push(out, &n, max, P4_CAMP_RECT, 186.0f, top, 722.0f, 194.0f, 34, 34, 34, m->card_alpha);
            equip_row(out, &n, max, &m->row[m->selected], top + 4.0f, 1, 0, m->nstat, 0.0f);
            push(out, &n, max, P4_CAMP_RECT, 200.0f, top + 32.0f, 694.0f, 36.0f, 255, 254, 128, m->card_alpha);
            push(out, &n, max, P4_CAMP_RECT, 200.0f, top + 70.0f, 694.0f, 112.0f, 255, 244, 36, m->card_alpha);
            push(out, &n, max, 307, 204.0f, top + 72.0f, 0, 0, 255, 254, 160, m->card_alpha);
            name_text_t(out, &n, max, 207.0f, top + 36.0f, 1.0f, 0, 247, 124, 0, m->card_alpha, "Effect:");
            push(out, &n, max, 436, 326.0f, top + 38.0f, 0, 0, 247, 124, 0, m->card_alpha);
            if (push(out, &n, max, P4_CAMP_EFFECT, 362.0f, top + 36.0f, 0, 0, 247, 124, 0, m->card_alpha)) snprintf(out[n - 1].text, sizeof out[n - 1].text, "%d", m->info_item);
            if (push(out, &n, max, P4_CAMP_HELP, 364.0f, top + 78.0f, 0, 0, 247, 124, 0, m->card_alpha)) snprintf(out[n - 1].text, sizeof out[n - 1].text, "%d", m->info_item);
        }
    } else {
        if (m->selected >= 0 && m->selected < m->rows) push(out, &n, max, P4_CAMP_RECT, 186.0f, 208.0f + 32.0f * (float)m->selected, 722.0f, 32.0f, 34, 34, 34, m->bar_alpha);
        for (int r = 0; r < m->rows; ++r) equip_row(out, &n, max, &m->row[r], 208.0f + 32.0f * (float)r, r == m->selected, 0, m->nstat, 0.0f);
    }
    if (m->scroll_alpha && m->total > P4_CAMP_EQUIP_ROWS) {
        const float track = 172.0f, thumb = fmaxf(24.0f, track * (float)P4_CAMP_EQUIP_ROWS / (float)m->total);
        const int span = m->total - P4_CAMP_EQUIP_ROWS;
        const float at = span > 0 ? (track - thumb) * (float)(m->first < 0 ? 0 : m->first > span ? span : m->first) / (float)span : 0.0f;
        push(out, &n, max, P4_CAMP_RECT, 915.0f, 209.0f, 12.0f, 178.0f, 20, 20, 20, m->scroll_alpha);
        push(out, &n, max, P4_CAMP_RECT, 917.0f, 211.0f, 8.0f, track, 255, 240, 60, m->scroll_alpha);
        push(out, &n, max, P4_CAMP_RECT, 917.0f, 211.0f + at, 8.0f, thumb, 34, 34, 34, m->scroll_alpha);
    }
    if (m->footer_alpha) {
        const unsigned a = m->footer_alpha;
        const float s = m->footer_slide;
        for (int i = 0; i < 5; ++i) put_prompt(out, &n, max, &m->list_prompt[i], key_x[i] + s, a);
        push_centred(out, &n, max, P4_CAMP_SPR_SWITCHCHAR, 710.0f + s, 476.0f, a);
        push_centred(out, &n, max, m->info ? P4_CAMP_SPR_HIDE : P4_CAMP_SPR_SHOW, 784.0f + s, 480.0f, a);
        push_centred(out, &n, max, P4_CAMP_SPR_EQUIP, 846.0f + s, 494.0f, a);
        push_centred(out, &n, max, P4_CAMP_SPR_BACK, 922.0f + s, 499.0f, a);
    }
    return n;
}
int p4_golden_camp_equip_layout(const P4CampEquip *m, P4CampQuad *out, int max)
{
    enum { BAR_X = 96, BAR_Y = 34, BAR_W = 236, BAR_H = 32, BAR_PITCH = 36, CARD_PITCH = 92 };
    int n = 0;
    const int slot_phase = m && m->phase >= 1;
    if (!m || !out || m->members < 0 || m->members > P4_CAMP_EQUIP_MEMBERS || m->slots < 0 || m->slots > P4_CAMP_EQUIP_SLOTS) return 0;
    if (m->phase >= 2) return equip_list_layout(m, out, max);
    for (int i = 0; i < m->members; ++i) {
        const int sel = i == m->selected_member;
        const unsigned a = m->member_alpha[i];
        const float x = (float)BAR_X + m->member_dx[i], y = (float)(BAR_Y + BAR_PITCH * i);
        push(out, &n, max, P4_CAMP_RECT, x, y, (float)BAR_W, (float)BAR_H, sel ? 34 : 255, sel ? 34 : 255, sel ? 34 : 127, a);
        name_text(out, &n, max, x + (float)BAR_W * 0.5f, y + 3.0f, 1, sel ? 255 : 247, sel ? 255 : 124, sel ? 255 : 0, a, m->member[i]);
    }
    if (m->tab_alpha && m->selected_member >= 0 && m->selected_member < m->members) {
        push(out, &n, max, P4_CAMP_RECT, (float)BAR_X, (float)BAR_Y, (float)BAR_W, (float)BAR_H, 255, 164, 0, m->tab_alpha);
        name_text(out, &n, max, (float)BAR_X + (float)BAR_W * 0.5f, (float)(BAR_Y + 3), 1, 34, 34, 34, m->tab_alpha, m->member[m->selected_member]);
    }
    if (m->label_alpha) {
        push(out, &n, max, 269, slot_phase ? 272.0f : 22.0f, 436.0f, 0, 0, 255, 255, 255, m->label_alpha);
        push(out, &n, max, slot_phase ? 558 : 557, slot_phase ? 241.0f : 25.0f, 504.0f, 0, 0, 255, 255, 255, m->label_alpha);
    }
    for (int s = 0; s < m->slots; ++s) {
        const P4CampEquipSlot *p = &m->slot[s];
        const int sel = slot_phase && s == m->selected_slot;
        const float top = 98.0f + (float)CARD_PITCH * (float)s, x = slot_phase ? 522.0f : 414.0f;
        const unsigned a = p->alpha;
        if (slot_phase) push(out, &n, max, P4_CAMP_RECT, x, top, 344.0f, 84.0f, sel ? 34 : 255, sel ? 34 : 255, sel ? 34 : 127, p->bar_alpha);
        push(out, &n, max, P4_CAMP_RECT, x + 6.0f, top + 8.0f, 42.0f, 32.0f, sel ? 255 : 246, sel ? 255 : 123, sel ? 255 : 0, a);
        if (p->icon > 0) push(out, &n, max, p->icon, x + 12.0f, top + 8.0f, 0, 0, sel ? 34 : 255, sel ? 34 : 255, sel ? 34 : 127, a);
        name_text(out, &n, max, x + 57.0f, top + 9.0f, 0, sel ? 255 : 247, sel ? 255 : 124, sel ? 255 : 0, a, p->label);
        name_text(out, &n, max, x + 57.0f, top + 47.0f, 0, sel ? 255 : slot_phase ? 247 : 34, sel ? 255 : slot_phase ? 124 : 34, sel ? 255 : slot_phase ? 0 : 34, a, p->name);
    }
    if (m->footer_alpha) {
        const unsigned a = m->footer_alpha;
        const float s = m->footer_slide;
        put_prompt(out, &n, max, &m->prompt[0], 775.0f + s, a);
        put_prompt(out, &n, max, &m->prompt[1], 856.0f + s, a);
        push_centred(out, &n, max, P4_CAMP_SPR_OK, 832.5f + s, 504.0f, a);
        push_centred(out, &n, max, P4_CAMP_SPR_BACK, 922.0f + s, 499.0f, a);
    }
    return n;
}

/* ---- the Status screen ------------------------------------------------------------------------------------------------------------------------------------- */
int p4_golden_camp_status_list_layout(const P4CampStatusList *m, P4CampQuad *out, int max)
{
    enum { BAR_X = 556, BAR_W = 338, BAR_H = 32 };
    const float pitch = 37.857f;
    int n = 0;
    if (!m || !out || m->members < 0 || m->members > P4_CAMP_STATUS_MEMBERS) return 0;
    if (m->bust > 0 && m->bust_alpha) {
        const float size = 430.08f;      /* the 1024-texel bust drawn at 0.42 of a texel (fitted on retail) */
        push(out, &n, max, m->bust, 135.0f - 30.0f, 148.0f + 8.0f, size, size, 0, 0, 0, (unsigned)m->bust_alpha * 200u / 255u);
        push(out, &n, max, m->bust, 135.0f, 148.0f, size, size, 255, 255, 255, m->bust_alpha);
    }
    if (m->label_alpha) push(out, &n, max, 271, 12.0f, 12.0f, 0, 0, 255, 255, 255, m->label_alpha);
    if (m->caption_alpha) push(out, &n, max, 561, 31.0f, 72.0f, 0, 0, 255, 255, 255, m->caption_alpha);
    for (int i = 0; i < m->members; ++i) {
        const int sel = i == m->selected;
        const unsigned a = m->alpha[i];
        const float x = (float)BAR_X + m->dx[i], y = 34.0f + pitch * (float)i;
        char digits[8];
        size_t len;
        push(out, &n, max, P4_CAMP_RECT, x, y, (float)BAR_W, (float)BAR_H, sel ? 34 : 255, sel ? 34 : 255, sel ? 34 : 127, a);
        name_text(out, &n, max, x + 114.0f, y + 3.0f, 1, sel ? 255 : 247, sel ? 255 : 124, sel ? 255 : 0, a, m->name[i]);
        if (sel) push(out, &n, max, 304, x + 200.0f, y + 4.0f, 0, 0, 101, 101, 101, a);
        snprintf(digits, sizeof digits, "%d", m->level[i] < 0 ? 0 : m->level[i] % 100);
        len = strlen(digits);
        for (size_t k = 0; k < len; ++k)
            push(out, &n, max, 14 + (digits[k] - '0'), x + 248.0f + 30.0f * (float)(k + (len < 2)), y - 3.0f, 0, 0, sel ? 255 : 255, sel ? 255 : 191, sel ? 255 : 34, a);
    }
    if (m->footer_alpha) {
        const unsigned a = m->footer_alpha;
        const float s = m->footer_slide;
        put_prompt(out, &n, max, &m->prompt[0], 775.0f + s, a);
        put_prompt(out, &n, max, &m->prompt[1], 856.0f + s, a);
        push_centred(out, &n, max, P4_CAMP_SPR_OK, 832.5f + s, 504.0f, a);
        push_centred(out, &n, max, P4_CAMP_SPR_BACK, 922.0f + s, 499.0f, a);
    }
    return n;
}

/* a number in the big italic digit sprites (14 + digit) drawn at `scale`, its first digit's sprite at x (the status page's HP, SP, experience, Attack and Defense: two thirds of the level's size) */
static void put_small_big(P4CampQuad *out, int *n, int max, long v, float x, float y, float scale, unsigned r, unsigned g, unsigned b, unsigned a)
{
    char text[16];
    snprintf(text, sizeof text, "%ld", v < 0 ? 0 : v);
    for (size_t i = 0; text[i]; ++i) push(out, n, max, 14 + (text[i] - '0'), x + 30.0f * scale * (float)i, y, 44.0f * scale, 38.0f * scale, r, g, b, a);
}
/* a horizontal gauge, measured on retail (status page 2): a soft shadow, a black outline and a gradient fill of `frac` of its width (Golden draws it from sprites 311 / 312 and a stretched middle; rectangles reproduce it) */
static void bar_gauge(P4CampQuad *out, int *n, int max, float x, float y, float frac, const uint8_t c0[3], const uint8_t c1[3], unsigned a)
{
    const float w = 132.0f;
    push(out, n, max, P4_CAMP_RECT, x, y, 140.0f, 17.0f, 0, 0, 0, a * 90u / 255u);
    push(out, n, max, P4_CAMP_RECT, x + 1.0f, y + 2.0f, 138.0f, 14.0f, 14, 13, 4, a);
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;
    for (int i = 0; i < 8; ++i) {
        const float x0 = w * (float)i / 8.0f, x1 = w * (float)(i + 1) / 8.0f, t = (float)i / 7.0f;
        const float lo = x0 < w * frac ? x0 : w * frac, hi = x1 < w * frac ? x1 : w * frac;
        if (hi <= lo) continue;
        push(out, n, max, P4_CAMP_RECT, x + 4.0f + lo, y + 4.0f, hi - lo, 10.0f, (unsigned)((float)c0[0] + ((float)c1[0] - (float)c0[0]) * t), (unsigned)((float)c0[1] + ((float)c1[1] - (float)c0[1]) * t),
            (unsigned)((float)c0[2] + ((float)c1[2] - (float)c0[2]) * t), a);
    }
}
int p4_golden_camp_status_page_layout(const P4CampStatusPage *m, P4CampQuad *out, int max)
{
    static const uint8_t hp0[3] = {255, 233, 96}, hp1[3] = {255, 250, 175}, sp0[3] = {136, 255, 94}, sp1[3] = {169, 255, 140};
    const unsigned a = m ? m->alpha : 0;
    int n = 0;
    if (!m || !out) return 0;
    if (m->bust > 0 && m->bust_alpha) {
        const float size = 512.0f;
        push(out, &n, max, m->bust, 430.0f + 30.0f, 114.0f + 12.0f, size, size, 20, 20, 20, m->bust_alpha);      /* the shadow falls to the right on this page (fitted on retail u2), to the left on page 1 */
        push(out, &n, max, m->bust, 430.0f, 114.0f, size, size, 255, 255, 255, m->bust_alpha);
    }
    push(out, &n, max, P4_CAMP_RECT, 0.0f, 44.0f, 137.0f, 91.0f, 255, 164, 0, a);
    push(out, &n, max, P4_CAMP_SPR_PLV, 21.0f, 52.0f, 0, 0, 214, 114, 0, a);
    {   /* the level in the big italic digits */
        char d[8];
        size_t len;
        snprintf(d, sizeof d, "%d", m->level < 0 ? 0 : m->level % 100);
        len = strlen(d);
        for (size_t k = 0; k < len; ++k) push(out, &n, max, 14 + (d[k] - '0'), 67.0f + 30.0f * (float)(k + (len < 2)), 44.0f, 0, 0, 255, 254, 128, a);
    }
    push(out, &n, max, 301, 83.0f, 84.0f, 0, 0, 214, 114, 0, a);
    push(out, &n, max, 302, 83.0f, 107.0f, 0, 0, 214, 114, 0, a);
    name_text(out, &n, max, 142.0f, 50.0f, 0, 34, 34, 34, a, m->name);
    put_small_big(out, &n, max, m->hp, 142.0f, 81.0f, 2.0f / 3.0f, 34, 34, 34, a);
    put_small_big(out, &n, max, m->sp, 142.0f, 105.0f, 2.0f / 3.0f, 34, 34, 34, a);
    push(out, &n, max, 303, 216.0f, 82.0f, 0, 0, 255, 164, 0, a);
    push(out, &n, max, 303, 216.0f, 106.0f, 0, 0, 255, 164, 0, a);
    put_small_big(out, &n, max, m->max_hp, 244.0f, 81.0f, 2.0f / 3.0f, 255, 164, 0, a);
    put_small_big(out, &n, max, m->max_sp, 244.0f, 105.0f, 2.0f / 3.0f, 255, 164, 0, a);
    bar_gauge(out, &n, max, 326.0f, 86.0f, m->max_hp > 0 ? (float)m->hp / (float)m->max_hp : 0.0f, hp0, hp1, a);
    bar_gauge(out, &n, max, 326.0f, 110.0f, m->max_sp > 0 ? (float)m->sp / (float)m->max_sp : 0.0f, sp0, sp1, a);
    push(out, &n, max, 306, 127.0f, 130.0f, 0, 0, 255, 164, 0, a);
    put_small_big(out, &n, max, m->next_exp, 281.0f, 133.0f, 2.0f / 3.0f, 34, 34, 34, a);
    push(out, &n, max, P4_CAMP_RECT, 28.0f, 168.0f, 112.0f, 72.0f, 255, 255, 127, a);
    push(out, &n, max, 305, 28.0f, 209.0f, 0, 0, 255, 164, 0, a);
    {
        char d[8];
        size_t len;
        snprintf(d, sizeof d, "%d", m->persona_level < 0 ? 0 : m->persona_level % 100);
        len = strlen(d);
        for (size_t k = 0; k < len; ++k) push(out, &n, max, 14 + (d[k] - '0'), 66.0f + 30.0f * (float)(k + (len < 2)), 197.0f, 0, 0, 255, 164, 0, a);
    }
    name_text(out, &n, max, 145.0f, 172.0f, 0, 255, 164, 0, a, m->persona);
    name_text(out, &n, max, 143.0f, 204.0f, 0, 255, 164, 0, a, m->arcana);
    push(out, &n, max, P4_CAMP_RECT, 28.0f, 263.0f, 112.0f, 37.0f, 255, 255, 127, a);
    push(out, &n, max, P4_CAMP_RECT, 28.0f, 307.0f, 112.0f, 37.0f, 255, 255, 127, a);
    name_text(out, &n, max, 31.0f, 268.0f, 0, 255, 164, 0, a, "Attack");
    name_text(out, &n, max, 31.0f, 312.0f, 0, 255, 164, 0, a, "Defense");
    put_small_big(out, &n, max, m->attack, 148.0f, 270.0f, 2.0f / 3.0f, 255, 164, 0, a);
    put_small_big(out, &n, max, m->defense, 146.0f, 313.0f, 2.0f / 3.0f, 255, 164, 0, a);
    if (m->label_alpha) {
        push(out, &n, max, 271, 12.0f, 404.0f, 0, 0, 255, 255, 255, m->label_alpha);
        push(out, &n, max, 562, 31.0f, 464.0f, 0, 0, 255, 255, 255, m->label_alpha);
    }
    if (m->footer_alpha) {
        const unsigned f = m->footer_alpha;
        const float s = m->footer_slide;
        put_prompt(out, &n, max, &m->prompt[0], 410.0f + s, f);
        push(out, &n, max, 141, 451.0f + s, 503.0f, 0, 0, 255, 255, 255, f);
        put_prompt(out, &n, max, &m->prompt[1], 651.0f + s, f);
        put_prompt(out, &n, max, &m->prompt[2], 681.0f + s, f);
        push(out, &n, max, 136, 723.0f + s, 503.0f, 0, 0, 255, 255, 255, f);
        put_prompt(out, &n, max, &m->prompt[3], 859.0f + s, f);
        push(out, &n, max, 128, 894.0f + s, 503.0f, 0, 0, 255, 255, 255, f);
    }
    return n;
}

const char *p4_golden_camp_affinity_text(uint32_t word)
{
    if (word & 0x04000000u) return "Dr";
    if (word & 0x02000000u) return "Rpl";
    if (word & 0x01000000u) return "Nul";
    if (word & 0x08000000u) return "Wk";
    if (word & 0x10000000u) return "Rs";
    return "";
}
int p4_golden_camp_status_persona_layout(const P4CampStatusPersona *m, P4CampQuad *out, int max)
{
    static const float plate_x[7] = {44.0f, 114.0f, 170.0f, 226.0f, 282.0f, 338.0f, 394.0f};
    static const int element[7] = {67, 68, 69, 70, 71, 73, 74};
    static const char *const label[5] = {"St", "Ma", "En", "Ag", "Lu"};
    static const float bar_y[5] = {246.0f, 270.0f, 294.0f, 319.0f, 343.0f};
    const unsigned a = m ? m->alpha : 0;
    int n = 0;
    if (!m || !out) return 0;
    if (m->art > 0 && push(out, &n, max, P4_CAMP_PERSONA_ART, 434.0f, -14.0f, 563.2f, 563.2f, 255, 255, 255, m->art_alpha)) snprintf(out[n - 1].text, sizeof out[n - 1].text, "%d", m->art);
    push(out, &n, max, 270, 12.0f, 8.0f, 0, 0, 255, 255, 255, a);
    push(out, &n, max, P4_CAMP_RECT, 0.0f, 60.0f, 352.0f, 32.0f, 34, 34, 34, a);
    name_text(out, &n, max, 176.0f, 63.0f, 1, 255, 255, 255, a, m->member);
    push(out, &n, max, P4_CAMP_RECT, 0.0f, 98.0f, 138.0f, 64.0f, 34, 34, 34, a);
    name_text_t(out, &n, max, 73.0f, 105.0f, 0.88f, 1, 255, 255, 255, a, m->arcana);
    push(out, &n, max, 305, 20.0f, 140.0f, 0, 0, 255, 255, 255, a);
    {
        char d[8];
        size_t len;
        snprintf(d, sizeof d, "%d", m->level < 0 ? 0 : m->level % 100);
        len = strlen(d);
        for (size_t k = 0; k < len; ++k) push(out, &n, max, 14 + (d[k] - '0'), 66.0f + 30.0f * (float)(k + (len < 2)), 127.0f, 0, 0, 255, 255, 255, a);
    }
    name_text(out, &n, max, 142.0f, 103.0f, 0, 34, 34, 34, a, m->persona);
    push(out, &n, max, 306, 135.0f, 137.0f, 0, 0, 34, 34, 34, a);
    put_small_big(out, &n, max, m->next_exp, 285.0f, 142.0f, 2.0f / 3.0f, 34, 34, 34, a);
    push(out, &n, max, P4_CAMP_RECT, 0.0f, 168.0f, 454.0f, 68.0f, 255, 164, 0, a);
    for (int i = 0; i < 7; ++i) {
        push(out, &n, max, element[i], plate_x[i] + 9.0f, 171.0f, 0, 0, 255, 255, 255, a);
        push(out, &n, max, P4_CAMP_RECT, plate_x[i], 204.0f, 52.0f, 28.0f, 255, 241, 34, a);
        if (m->resist[i][0]) name_text(out, &n, max, plate_x[i] + 26.0f, 205.0f, 1, 255, 164, 0, a, m->resist[i]);
        else push(out, &n, max, P4_CAMP_RECT, plate_x[i] + 15.0f, 216.0f, 21.0f, 4.0f, 255, 164, 0, a);
    }
    push(out, &n, max, P4_CAMP_RECT, 0.0f, 242.0f, 82.0f, 122.0f, 255, 164, 0, a);
    for (int i = 0; i < 5; ++i) {
        const int v = m->stat[i] < 0 ? 0 : m->stat[i] > 99 ? 99 : m->stat[i];
        if (push(out, &n, max, P4_CAMP_NAME, 58.5f, 242.75f + 23.5f * (float)i, 0.78f, 0, 255, 254, 128, a)) { out[n - 1].centred = 1; snprintf(out[n - 1].text, sizeof out[n - 1].text, "%s", label[i]); }
        put_small_big(out, &n, max, v, v > 9 ? 90.0f : 100.0f, bar_y[i] - 5.0f, 2.0f / 3.0f, 34, 34, 34, a);
        push(out, &n, max, P4_CAMP_RECT, 138.0f, bar_y[i], 316.0f, 16.0f, 255, 164, 0, a);
        push(out, &n, max, P4_CAMP_RECT, 143.0f, bar_y[i] + 4.0f, 3.15f * (float)v, 8.0f, 255, 254, 128, a);
    }
    for (int i = 0; i < 8; ++i) {
        const float x = i % 2 ? 332.0f : 34.0f, y = 370.0f + 34.0f * (float)(i / 2);
        push(out, &n, max, P4_CAMP_RECT, x, y, i % 2 ? 288.0f : 290.0f, 30.0f, 255, 255, 127, a);
        if (m->skill[i][0]) name_text(out, &n, max, x + (i % 2 ? 288.0f : 290.0f) * 0.5f, y + 4.0f, 1, 255, 164, 0, a, m->skill[i]);
    }
    if (m->footer_alpha) {
        const unsigned f = m->footer_alpha;
        const float s = m->footer_slide;
        put_prompt(out, &n, max, &m->prompt[0], 212.0f + s, f);
        push(out, &n, max, 142, 252.0f + s, 503.0f, 0, 0, 255, 255, 255, f);
        put_prompt(out, &n, max, &m->prompt[1], 859.0f + s, f);
        push(out, &n, max, 128, 894.0f + s, 503.0f, 0, 0, 255, 255, 255, f);
    }
    return n;
}


/* ---- the Persona list ----------------------------------------------------------------------------------------------------------------------------------------- */
/* A footer prompt with its turned caption: the key plate at x (top 503) and the caption of reference width `w` (its sprite's own size) turned 30 degrees about its left edge's middle, which stands at
 * (x + 33.3, 513.6) (measured on the Item and Persona footers: OK, Back, Dismiss, Persona Status, Assign), so the turned image's centre is (x + 33.3 + w / 2 cos 30, 513.6 - w / 2 sin 30). */
static void turned_prompt(P4CampQuad *out, int *n, int max, const P4CampPrompt *p, int caption, float w, float x, unsigned a)
{
    put_prompt(out, n, max, p, x, a);
    push_centred(out, n, max, caption, x + 33.3f + w * 0.4330127f, 513.6f - w * 0.25f, a);
}
int p4_golden_camp_persona_list_layout(const P4CampPersonaList *m, P4CampQuad *out, int max)
{
    static const float plate_x[4] = {588.0f, 659.0f, 740.0f, 820.0f}, caption_w[4] = {80.0f, 146.0f, 70.0f, 56.0f};
    static const int caption[4] = {P4_CAMP_SPR_DISMISS, P4_CAMP_SPR_PSTATUS, P4_CAMP_SPR_ASSIGN, P4_CAMP_SPR_BACK};
    int n = 0;
    if (!m || !out || m->rows < 0 || m->rows > P4_CAMP_PERSONA_ROWS) return 0;
    if (m->art > 0 && m->art_alpha && push(out, &n, max, P4_CAMP_PERSONA_ART, 434.0f, -14.0f, 563.2f, 563.2f, 255, 255, 255, m->art_alpha)) snprintf(out[n - 1].text, sizeof out[n - 1].text, "%d", m->art);
    for (int i = 0; i < m->rows; ++i) {
        const P4CampPersonaRow *r = &m->row[i];
        const int sel = i == m->selected;
        const unsigned a = r->alpha;
        const float top = 8.0f + 36.0f * (float)i + r->dy, dx = r->dx;
        char digits[8];
        size_t len;
        if (!a) continue;
        push(out, &n, max, P4_CAMP_RECT, 0.0f, top, 122.0f + dx, 32.0f, sel ? 34 : 255, sel ? 34 : 242, sel ? 34 : 40, a);
        if (r->present) {
            if (sel) push(out, &n, max, 305, 2.7f + dx, top + 13.5f, 41.4f, 21.6f, 255, 255, 255, a);
            snprintf(digits, sizeof digits, "%d", r->level < 0 ? 0 : r->level % 100);
            len = strlen(digits);
            for (size_t k = 0; k < len; ++k)
                push(out, &n, max, 14 + (digits[k] - '0'), 83.0f + dx - 31.0f * (float)(len - 1 - k), top - 3.0f, 0, 0, sel ? 255 : 255, sel ? 255 : 194, sel ? 255 : 34, a);
            name_text_t(out, &n, max, 124.8f + dx, top + (sel ? 3.0f : 2.0f), 1.05f, 0, sel ? 34 : 255, sel ? 34 : 194, sel ? 34 : 34, a, r->name);
        }
        if (r->active) {
            push(out, &n, max, P4_CAMP_RECT, 0.0f, top + 14.0f, 24.0f, 4.0f, 247, 124, 0, a);
            push(out, &n, max, 308, 12.6f, top + 1.1f, 28.8f, 28.8f, 247, 124, 0, a);
        }
    }
    push(out, &n, max, 270, 12.0f, 478.0f, 0, 0, 255, 255, 255, m->label_alpha);
    push(out, &n, max, 565, 18.0f, 445.0f, 0, 0, 255, 255, 255, m->caption_alpha);
    if (m->footer_alpha)
        for (int k = 0; k < 4; ++k) turned_prompt(out, &n, max, &m->prompt[k], caption[k], caption_w[k], plate_x[k] + m->footer_slide, m->footer_alpha);
    return n;
}


/* ---- the S.Link list ---------------------------------------------------------------------------------------------------------------------------------------- */
int p4_golden_camp_slink_list_layout(const P4CampSlinkList *m, P4CampQuad *out, int max)
{
    static const uint8_t orange[3] = {247, 124, 0}, window_fill[3] = {254, 246, 119};
    int n = 0;
    static const uint8_t line[6][3] = {{255, 191, 25}, {149, 143, 13}, {255, 191, 25}, {211, 253, 0}, {255, 136, 73}, {85, 255, 84}};
    if (!m || !out || m->rows < 0 || m->rows > P4_CAMP_SLINK_ROWS) return 0;
    for (int i = 0; i <= m->rows && i < 6 && m->rows > 0; ++i)          /* the four-pixel lines between the bands (fixed colours, measured) */
        push(out, &n, max, P4_CAMP_RECT, 0.0f, 104.0f + 74.0f * (float)i, 960.0f, 4.0f, line[i][0], line[i][1], line[i][2], m->row[i < m->rows ? i : m->rows - 1].alpha);
    for (int i = 0; i < m->rows; ++i) {
        const P4CampSlinkRow *r = &m->row[i];
        const int sel = i == m->selected;
        const unsigned a = r->alpha;
        const float top = 108.0f + 74.0f * (float)i + r->dy, x = r->dx;
        const unsigned cr = sel ? 255 : orange[0], cg = sel ? 255 : orange[1], cb = sel ? 255 : orange[2];
        if (!a) continue;
        push(out, &n, max, P4_CAMP_RECT, x, top, 960.0f, 70.0f, sel ? 37 : 255, sel ? 37 : 255, sel ? 37 : 129, a);
        push(out, &n, max, 377, 25.0f + x, top - 2.0f, 0, 0, 255, 255, 255, a);
        push(out, &n, max, 378, 29.0f + x, top + 2.0f, 0, 0, 127, 127, 127, a);
        push(out, &n, max, r->mode == 1 ? 379 : r->mode == 2 ? 381 : r->mode == 3 ? 380 : 0, 29.0f + x, top + 2.0f, 0, 0, 255, 255, 255, a);
        if (r->mode == 1) push(out, &n, max, 330, 86.0f + x, top + 10.0f, 0, 0, cr, cg, cb, a);
        else {
            char d[8];
            push(out, &n, max, 331, 86.0f + x, top + 10.0f, 0, 0, cr, cg, cb, a);
            snprintf(d, sizeof d, "%d", r->rank < 0 ? 0 : r->rank % 100);
            for (size_t k = 0; d[k]; ++k) push(out, &n, max, DIGIT0 + (d[k] - '0'), 166.0f + 21.0f * (float)k + x, top + 9.0f, 0, 0, cr, cg, cb, a);
        }
        push(out, &n, max, P4_CAMP_RECT, 88.0f + x, top + 34.0f, 150.0f, 34.0f, cr, cg, cb, a);
        name_text_t(out, &n, max, 163.0f + x, top + 36.0f, 0.72f, 1, sel ? 34 : 255, sel ? 34 : 255, sel ? 34 : 127, a, r->arcana);
        push(out, &n, max, P4_CAMP_RECT, 242.0f + x, top + 18.0f, 334.0f, 14.0f, cr, cg, cb, a);
        for (int k = 0; k < 10; ++k) {
            const int filled = r->mode == 1 || k < r->rank;
            push(out, &n, max, P4_CAMP_RECT, 252.0f + 32.0f * (float)k + x, top + 22.0f, 28.0f, 6.0f, filled ? (sel ? 37 : window_fill[0]) : (sel ? 37 : 255), filled ? (sel ? 37 : window_fill[1]) : (sel ? 37 : 255), filled ? (sel ? 37 : window_fill[2]) : (sel ? 37 : 129), a);
        }
        name_text_t(out, &n, max, 246.0f + x, top + 36.5f, 1.05f, 0, cr, cg, cb, a, r->name);
    }
    if (m->bust > 0 && m->bust_alpha) {
        const float size = 512.0f;      /* the 1024-texel bust at half size (fitted on retail l2) */
        push(out, &n, max, m->bust, 536.0f - 30.0f, 82.0f + 8.0f, size, size, 0, 0, 0, (unsigned)m->bust_alpha * 200u / 255u);
        push(out, &n, max, m->bust, 536.0f, 82.0f, size, size, 255, 255, 255, m->bust_alpha);
    }
    push(out, &n, max, 272, 600.0f, 18.0f, 0, 0, 255, 255, 255, m->label_alpha);
    push(out, &n, max, 328, 822.0f, 6.0f, 0, 0, 255, 164, 0, m->label_alpha);
    push(out, &n, max, 328, 830.0f, -2.0f, 0, 0, 255, 255, 127, m->label_alpha);
    push(out, &n, max, 567, 24.0f, 495.0f, 0, 0, 255, 255, 255, m->caption_alpha);
    if (m->total > m->rows && m->scroll_alpha) {
        const float travel = 122.0f, y = 294.0f + (m->total > 5 ? travel * (float)m->first / (float)(m->total - 5) : 0.0f);
        push(out, &n, max, P4_CAMP_RECT, 908.0f, 280.0f, 13.0f, 181.0f, 34, 34, 34, m->scroll_alpha);
        push(out, &n, max, P4_CAMP_RECT, 911.0f, 289.0f, 7.0f, 163.0f, 254, 254, 126, m->scroll_alpha);
        push(out, &n, max, P4_CAMP_RECT, 911.0f, y, 7.0f, 30.0f, 37, 37, 37, m->scroll_alpha);
    }
    if (m->footer_alpha) {
        turned_prompt(out, &n, max, &m->prompt[0], P4_CAMP_SPR_DETAILS, 68.0f, 775.0f + m->footer_slide, m->footer_alpha);
        turned_prompt(out, &n, max, &m->prompt[1], P4_CAMP_SPR_BACK, 56.0f, 856.0f + m->footer_slide, m->footer_alpha);
    }
    return n;
}

/* ---- the Quest row -------------------------------------------------------------------------------------------------------------------------------------------- */
int p4_golden_camp_quest_row(int count) { return count >= 2 ? count - 1 : -1; }
int p4_golden_camp_display_row(int selection, int quest, int count)
{
    const int row = p4_golden_camp_quest_row(count);
    if (row < 0) return selection;
    if (quest) return row;
    return selection < row ? selection : selection + 1;
}
void p4_golden_camp_resolve_row(int display, int count, int *selection, int *quest)
{
    const int row = p4_golden_camp_quest_row(count);
    int s = display, q = 0;
    if (row >= 0) {
        if (display == row) { q = 1; s = row - 1; }
        else if (display > row) s = display - 1;
    }
    if (selection) *selection = s;
    if (quest) *quest = q;
}
float p4_golden_camp_select_tween(int frame, int direction, uint8_t *alpha)
{
    /* PS2 titleLayoutSlots: the selected row's y goes from -15 (moving down) or +15 (moving up) to its rest value in three frames, its opacity from 127 to 255; PS2 pixels are 1.5 reference pixels */
    const float t = frame >= 3 ? 1.0f : frame <= 0 ? 0.0f : (float)frame / 3.0f;
    if (alpha) *alpha = (uint8_t)(127.0f + (255.0f - 127.0f) * t + 0.5f);
    return (direction >= 0 ? -20.5f : 20.5f) * (1.0f - t) * 1.5f;
}

float p4_golden_camp_glyph_advance(int ch, int left, int right, float k, float track)
{
    return (ch == ' ' ? 44.0f : right ? (float)(right - left + 1) : 64.0f) * k * track;
}

/* Golden's arcana names; the long ones are abbreviated as its S.Link rows and Persona tabs show them (retail: `Hiero.` on the S.Link list, `Temper.` on the Persona page) */
const char *p4_golden_camp_arcana_name(int arcana)
{
    static const char *const names[] = {"Fool", "Magician", "Priestess", "Empress", "Emperor", "Hiero.", "Lovers", "Chariot", "Justice", "Hermit", "Fortune", "Strength", "Hanged Man", "Death",
        "Temper.", "Devil", "Tower", "Star", "Moon", "Sun", "Judgement", "Aeon"};
    return arcana >= 1 && arcana <= (int)(sizeof names / sizeof names[0]) ? names[arcana - 1] : "";
}
int p4_golden_camp_name_ascii(char *dst, size_t size, const char *src)
{
    size_t n = 0;
    int whole = 1;
    if (!dst || !size) return 0;
    for (const unsigned char *c = (const unsigned char *)(src ? src : ""); *c && n + 1 < size; ++c) {
        if (*c == 0x80 && c[1] >= 0x80 && c[1] <= 0xDE) { dst[n++] = (char)(c[1] - 0x80 + 0x20); ++c; }
        else if (*c >= 0x20 && *c <= 0x7E) dst[n++] = (char)*c;
        else { whole = 0; if (*c >= 0x80 && c[1]) ++c; }
    }
    dst[n] = 0;
    return whole;
}

/* ---- key names -------------------------------------------------------------------------------------------------------------------------------------------------- */
int p4_golden_camp_key_plate(const char *name)
{
    static const struct { const char *name; uint8_t plate; } plates[] = {
        {"UP", 1}, {"DOWN", 2}, {"LEFT", 3}, {"RIGHT", 4}, {"TAB", 7}, {"LEFT SHIFT", 8}, {"RIGHT SHIFT", 9}, {"RETURN", 10}, {"ENTER", 10}, {"BACKSPACE", 13}, {"SPACE", 16},
        {"CAPS LOCK", 29}, {"RIGHT CTRL", 33}, {"LEFT CTRL", 34},
    };
    for (size_t i = 0; name && i < sizeof plates / sizeof plates[0]; ++i) if (!strcmp(name, plates[i].name)) return plates[i].plate;
    return 0;
}
/* 5 x 7 patterns, one row per byte (bit 4 = the left column). */
static const uint8_t font5x7[36][7] = {
    {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30}, {14,17,16,16,16,17,14}, {30,17,17,17,17,17,30}, {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16}, {14,17,16,23,17,17,15},
    {17,17,17,31,17,17,17}, {14,4,4,4,4,4,14}, {7,2,2,2,2,18,12}, {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31}, {17,27,21,21,17,17,17}, {17,17,25,21,19,17,17},
    {14,17,17,17,17,17,14}, {30,17,17,30,16,16,16}, {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17}, {15,16,16,14,1,1,30}, {31,4,4,4,4,4,4}, {17,17,17,17,17,17,14},
    {17,17,17,17,17,10,4}, {17,17,17,21,21,21,10}, {17,17,10,4,10,17,17}, {17,17,10,4,4,4,4}, {31,1,2,4,8,16,31},
    {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14}, {14,17,1,2,4,8,31}, {30,1,1,14,1,1,30}, {2,6,10,18,31,2,2}, {31,16,30,1,1,17,14}, {6,8,16,30,17,17,14}, {31,1,2,4,8,8,8},
    {14,17,17,14,17,17,14}, {14,17,17,15,1,2,12},
};
int p4_golden_camp_glyph_id(char c)
{
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= '0' && c <= '9') return 26 + (c - '0');
    return -1;
}
void p4_golden_camp_glyph_rgba(int id, uint8_t *dst)
{
    enum { S = 4, W = P4_CAMP_GLYPH_W, H = P4_CAMP_GLYPH_H };
    float cover[H][W];
    memset(dst, 0, (size_t)W * H * 4u);
    if (id < 0 || id >= P4_CAMP_GLYPHS) return;
    /* the pattern is a 5 x 7 grid of S x S pixels; coverage is sampled on a 4 x 4 grid per pixel and softened by a [1 2 1] blur */
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        int on = 0;
        for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) {
            const int cx = (x * 4 + i) / (S * 4), cy = (y * 4 + j) / (S * 4);
            if (cx < 5 && cy < 7 && (font5x7[id][cy] >> (4 - cx) & 1)) ++on;
        }
        cover[y][x] = (float)on / 16.0f;
    }
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        float sum = 0.0f, wt = 0.0f;
        for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) {
            const int xx = x + i, yy = y + j;
            const float k = (float)((i ? 1 : 2) * (j ? 1 : 2));
            if (xx < 0 || yy < 0 || xx >= W || yy >= H) { wt += k; continue; }
            sum += cover[yy][xx] * k; wt += k;
        }
        {
            uint8_t *p = dst + ((size_t)y * W + (size_t)x) * 4u;
            const float a = sum / wt;
            p[0] = p[1] = p[2] = 255; p[3] = (uint8_t)(a * 255.0f + 0.5f);
        }
    }
}

/* ---- a turned sprite ------------------------------------------------------------------------------------------------------------------------------------------- */
void p4_golden_camp_rotated_size(int w, int h, float degrees, int *ow, int *oh)
{
    const double a = (double)degrees * 3.14159265358979323846 / 180.0, c = fabs(cos(a)), s = fabs(sin(a));
    if (ow) *ow = (int)ceil((double)w * c + (double)h * s);
    if (oh) *oh = (int)ceil((double)w * s + (double)h * c);
}
void p4_golden_camp_rotate_rgba(const uint8_t *src, int w, int h, float degrees, uint8_t *dst, int ow, int oh)
{
    const double a = (double)degrees * 3.14159265358979323846 / 180.0, c = cos(a), s = sin(a);
    const double scx = (w - 1) * 0.5, scy = (h - 1) * 0.5, dcx = (ow - 1) * 0.5, dcy = (oh - 1) * 0.5;
    for (int y = 0; y < oh; ++y) for (int x = 0; x < ow; ++x) {
        /* the output pixel's place in the source: rotate by -degrees (y axis down: counter-clockwise on screen) */
        const double dx = x - dcx, dy = y - dcy, sx = scx + dx * c - dy * s, sy = scy + dx * s + dy * c;
        const int x0 = (int)floor(sx), y0 = (int)floor(sy);
        const double fx = sx - x0, fy = sy - y0;
        double acc[4] = {0, 0, 0, 0};
        for (int j = 0; j < 2; ++j) for (int i = 0; i < 2; ++i) {
            const int px = x0 + i, py = y0 + j;
            const double wt = (i ? fx : 1.0 - fx) * (j ? fy : 1.0 - fy);
            if (px < 0 || py < 0 || px >= w || py >= h) continue;
            {
                const uint8_t *p = src + ((size_t)py * (size_t)w + (size_t)px) * 4u;
                const double al = p[3] / 255.0;
                acc[0] += wt * p[0] * al; acc[1] += wt * p[1] * al; acc[2] += wt * p[2] * al; acc[3] += wt * al;
            }
        }
        {
            uint8_t *o = dst + ((size_t)y * (size_t)ow + (size_t)x) * 4u;
            if (acc[3] <= 0.0) { o[0] = o[1] = o[2] = o[3] = 0; continue; }
            o[0] = (uint8_t)fmin(255.0, acc[0] / acc[3] + 0.5); o[1] = (uint8_t)fmin(255.0, acc[1] / acc[3] + 0.5); o[2] = (uint8_t)fmin(255.0, acc[2] / acc[3] + 0.5);
            o[3] = (uint8_t)fmin(255.0, acc[3] * 255.0 + 0.5);
        }
    }
}
