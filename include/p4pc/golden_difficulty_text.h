/* A page of a Golden message dialog as plain lines (the difficulty screens' texts). The glyph scalars are ASCII; the stylised option names of the list use the codes 0x8000 +
 * (ASCII + 0x60); a newline splits a line; the variable control 0xF244 inserts the caller's text (the difficulty name); the page-wait control 0xF121 sets `wait`; the speaker /
 * colour controls at the head of a page are dropped. Pure: borrowed bytes in, a copy out. */
#ifndef P4PC_GOLDEN_DIFFICULTY_TEXT_H
#define P4PC_GOLDEN_DIFFICULTY_TEXT_H
#include "p4pc/golden_message.h"

#define P4_MODE_TEXT_LINES 8
#define P4_MODE_TEXT_LINE 96
typedef struct P4GoldenModePage {
    char line[P4_MODE_TEXT_LINES][P4_MODE_TEXT_LINE];
    unsigned count;   /* lines used */
    int wait;         /* the page ends with the wait-for-button control */
} P4GoldenModePage;
/* NULL, or a stable named refusal (a missing dialog / page, a bad token, more lines than fit). */
const char *p4_golden_mode_page_text(const P4GoldenMessage *message, uint32_t dialog, uint16_t page, const char *variable, P4GoldenModePage *out);
#endif
