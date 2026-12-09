/* A page of a Golden message dialog as plain lines (include/p4pc/golden_difficulty_text.h). */
#include "p4pc/golden_difficulty_text.h"
#include <string.h>

static int put(P4GoldenModePage *out, unsigned *length, char c)
{
    if (!out->count) out->count = 1;
    if (*length + 1 >= P4_MODE_TEXT_LINE) return -1;
    out->line[out->count - 1][(*length)++] = c;
    out->line[out->count - 1][*length] = 0;
    return 0;
}
const char *p4_golden_mode_page_text(const P4GoldenMessage *message, uint32_t dialog, uint16_t page, const char *variable, P4GoldenModePage *out)
{
    P4GoldenDialog d;
    P4GoldenText text;
    P4GoldenToken token;
    unsigned length = 0;
    const char *error;
    if (!message || !out) return "no message";
    memset(out, 0, sizeof *out);
    if ((error = p4_golden_message_dialog(message, dialog, &d))) return error;
    if ((error = p4_golden_message_page(&d, page, &text))) return error;
    out->count = 1;
    while (!(error = p4_golden_text_next(&text, &token)) && token.kind != P4_GOLDEN_END) {
        if (token.kind == P4_GOLDEN_NEWLINE) {
            if (out->count >= P4_MODE_TEXT_LINES) return "too many lines";
            ++out->count;
            length = 0;
            out->line[out->count - 1][0] = 0;
        } else if (token.kind == P4_GOLDEN_GLYPH) {
            char c = token.scalar >= 0x20 && token.scalar < 0x7f ? (char)token.scalar : 0;
            if (!c && (token.code & 0xFF00u) == 0x8000u && (token.code & 0xFFu) >= 0x80u && (token.code & 0xFFu) <= 0xBFu) c = (char)((token.code & 0xFFu) - 0x60u);
            if (!c) c = '?';
            if (put(out, &length, c)) return "line too long";
        } else if (token.kind == P4_GOLDEN_CONTROL) {
            if (token.code == 0xF244u && variable) {
                for (const char *v = variable; *v; ++v) if (put(out, &length, *v)) return "line too long";
            } else if (token.code == 0xF121u) {
                out->wait = 1;
            }
        }
    }
    if (error) return error;
    /* a trailing newline leaves an empty last line: drop it */
    while (out->count > 1 && !out->line[out->count - 1][0]) --out->count;
    if (out->count == 1 && !out->line[0][0]) out->count = 0;
    return NULL;
}
