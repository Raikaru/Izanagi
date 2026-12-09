#ifndef P4PC_GOLDEN_LMAP_PAGE_H
#define P4PC_GOLDEN_LMAP_PAGE_H
/* The second page of Golden's town map list, drawn over the PS2 map screen (golden_model_game.c, docs/golden_mode/specs/re/town-map-areas-golden-vs-ps2.md section 3):
 * a dark plate over the PS2 list's rows with the names of the page's entries, the selected one marked, and a footer line. Queued into the ordering table's last bucket
 * (the same seam as the new-game difficulty screen); call it once per update while the page is showing. Nothing is drawn, allocated or kept until it is called. */
#ifdef __cplusplus
extern "C" {
#endif
void p4_golden_lmap_page_draw(const char *const *rows, int count, int selected, const char *footer);
#ifdef __cplusplus
}
#endif
#endif
