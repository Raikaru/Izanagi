/* Golden's town map list: the area ids, the flag-driven entries, the list slot a CALL_LMAP argument starts on, the lmap.bf procedure of an entry
 * (docs/golden_mode/specs/re/town-map-areas-golden-vs-ps2.md; P4G.exe 0x669570 / 0x6693E1). Pure tables, no guest memory. */
#include "p4pc/golden_lmap.h"
#include <stdio.h>
#include <string.h>
static int failures;
#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "golden_lmap_test: %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)
#define BIT(n) (1u << (n))
int main(void)
{
    P4GoldenLmapList list;
    static const int base_area[5] = {0, 1, 2, 3, 5};
    /* no flag: the base list, one page; School Road (4) is no entry */
    p4_golden_lmap_list(0, 100, 0, &list);
    CHECK(list.count == 5 && p4_golden_lmap_list_pages(&list) == 1);
    for (int s = 0; s < 5; ++s) {
        CHECK(p4_golden_lmap_list_area(&list, 0, s) == base_area[s]);
        CHECK(p4_golden_lmap_list_proc(&list, 0, s, -7) == base_area[s] + 1);   /* sel_000 is procedure 1; slot 4 (Dojima Residence) starts sel_005 */
        CHECK(p4_golden_lmap_list_index(&list, base_area[s]) == s);             /* the scripts' CALL_LMAP argument is an area: f006 0, f008 1, f009 2, f010 3, f007 5 */
    }
    CHECK(p4_golden_lmap_list_proc(&list, 0, 4, -7) == 6);
    CHECK(p4_golden_lmap_list_area(&list, 0, 5) == -1 && p4_golden_lmap_list_area(&list, 0, -1) == -1 && p4_golden_lmap_list_area(&list, 1, 0) == -1);
    CHECK(p4_golden_lmap_list_index(&list, 4) == 0 && p4_golden_lmap_list_index(&list, 6) == 0 && p4_golden_lmap_list_index(&list, 99) == 0);
    /* flag-driven entries, appended in the order 8, 6, 7 (0x669649..0x6696BE) */
    p4_golden_lmap_list(BIT(20), 100, 0, &list);                                  /* Shichiri Beach: bit 20 set, bit 21 clear */
    CHECK(list.count == 6 && list.area[5] == 8 && p4_golden_lmap_list_pages(&list) == 2);
    CHECK(p4_golden_lmap_list_area(&list, 1, 0) == 8 && p4_golden_lmap_list_proc(&list, 1, 0, -7) == 9 && p4_golden_lmap_list_area(&list, 1, 1) == -1);
    p4_golden_lmap_list(BIT(20) | BIT(21), 100, 0, &list);                        /* bit 21 hides it again */
    CHECK(list.count == 5);
    p4_golden_lmap_list(BIT(14), 100, 0, &list);                                  /* Okina City: bit 14, not bit 16 */
    CHECK(list.count == 6 && list.area[5] == 6);
    p4_golden_lmap_list(BIT(14) | BIT(16), 100, 0, &list);
    CHECK(list.count == 5);
    p4_golden_lmap_list(BIT(15), 0x14A, 0, &list);                                /* Mt. Yasogami: bit 15, not bit 17, date index <= 0x14A */
    CHECK(list.count == 6 && list.area[5] == 7 && p4_golden_lmap_list_proc(&list, 1, 0, -7) == 8);
    p4_golden_lmap_list(BIT(15), 0x14B, 0, &list);
    CHECK(list.count == 5);
    p4_golden_lmap_list(BIT(15) | BIT(17), 100, 0, &list);
    CHECK(list.count == 5);
    p4_golden_lmap_list(BIT(20) | BIT(14) | BIT(15), 100, 0, &list);              /* all three: 8, 6, 7 */
    CHECK(list.count == 8 && list.area[5] == 8 && list.area[6] == 6 && list.area[7] == 7);
    CHECK(p4_golden_lmap_list_area(&list, 1, 2) == 7 && p4_golden_lmap_list_area(&list, 1, 3) == -1 && p4_golden_lmap_list_proc(&list, 1, 3, -7) == -7);
    CHECK(p4_golden_lmap_list_index(&list, 6) == 6 && p4_golden_lmap_list_index(&list, 8) == 5 && p4_golden_lmap_list_index(&list, 7) == 7);   /* the cursor starts on the entry of the area */
    /* the preview (the constructor's mode flag): all eight, whatever the flags */
    p4_golden_lmap_list(0, 0, 1, &list);
    CHECK(list.count == 8 && list.area[5] == 8 && list.area[6] == 6 && list.area[7] == 7);
    /* names */
    CHECK(!strcmp(p4_golden_lmap_area_name(6), "Okina City") && !strcmp(p4_golden_lmap_area_name(7), "Mt. Yasogami") && !strcmp(p4_golden_lmap_area_name(8), "Shichiri Beach"));
    CHECK(!strcmp(p4_golden_lmap_area_name(5), "Dojima Residence") && !p4_golden_lmap_area_name(9) && !p4_golden_lmap_area_name(-1));
    if (failures) return 1;
    puts("golden_lmap_test: ok");
    return 0;
}
