#ifndef P4PC_GOLDEN_LMAP_H
#define P4PC_GOLDEN_LMAP_H
/* Golden's town map list: the destination areas and their lmap.bf procedures (P4G.exe 0x669570 builds the list, 0x6693E1 starts
 * the procedure). docs/golden_mode/specs/re/town-map-areas-golden-vs-ps2.md. Pure tables; the Golden-mode glue is golden_model_game.c. */

enum { P4_GOLDEN_LMAP_PAGE = 5, P4_GOLDEN_LMAP_MAX = 8 };
/* The list of area ids in Golden's order: 0 (Yasogami High School), 1 (Central Shopping District), 2 (Junes), 3 (Samegawa Flood Plain), 5 (Dojima Residence), then the entries
 * the play data allows: 8 (Shichiri Beach), 6 (Okina City), 7 (Mt. Yasogami), five entries per page. */
typedef struct P4GoldenLmapList { int count; int area[P4_GOLDEN_LMAP_MAX]; } P4GoldenLmapList;

/* The play data's flags decide the appended entries (0x669649..0x6696BE): `flags` is the flag dword at [[0x4E1CE40] + 0x194], i.e. flags 3232..3263 (bit n = flag 3232 + n):
 * area 8 needs bit 20 and not bit 21, area 6 bit 14 and not bit 16, area 7 bit 15 and not bit 17 and a date index of at most 0x14A. `preview` is the constructor's mode flag
 * ([esi + 0x10], the map shown without starting a procedure): the three areas are then always appended (0x66961D). */
void p4_golden_lmap_list(unsigned flags, int date_index, int preview, P4GoldenLmapList *list);
/* The area of list entry `slot` on `page` (5 entries per page), or -1 when there is none. */
int p4_golden_lmap_list_area(const P4GoldenLmapList *list, int page, int slot);
/* The number of pages (1 or 2). */
int p4_golden_lmap_list_pages(const P4GoldenLmapList *list);
/* The list index of the area the scripts' CALL_LMAP passes (0x6696C4 searches the list for it); 0 when the list has no such area (Golden then starts on the first entry). */
int p4_golden_lmap_list_index(const P4GoldenLmapList *list, int area);
/* The lmap.bf procedure Golden starts for an entry: `area + 1` (sel_000 is procedure 1). `fallback` is returned when the entry does not exist. */
int p4_golden_lmap_list_proc(const P4GoldenLmapList *list, int page, int slot, int fallback);
/* The English place name of an area (the map's own name art holds the same words), NULL for an area without a name. */
const char *p4_golden_lmap_area_name(int area);
#endif
