#include "p4pc/golden_lmap.h"
#include <stddef.h>
/* Golden's town map list (P4G.exe 0x669570, the constructor of the `L map` task): the entries are area ids, the index into the table of
 * l_map_s_<area>.spr (yaso 0, inaba 1, jyu 2, same 3, tugakuro 4, dou 5, okina 6, yama 7, sichiri 8). The base list is 0, 1, 2, 3, 5
 * (the loop skips 4, School Road: no list entry, only the scripts' own exits); Shichiri Beach (8), Okina City (6) and Mt. Yasogami (7)
 * are appended, in that order, when flags of the play data allow (p4_golden_lmap_list), and the list shows five entries per page. The procedure started on
 * Cross is `list[cursor] + 1` (P4G.exe 0x6693E1: mov eax,[ebx+eax*4+0x28]; inc eax; call 0x798FD0), the argument of CALL_LMAP is the area whose entry
 * the cursor starts on (0x6696C4 searches the list for it). The PS2 engine the port runs keeps its five slots and starts the procedure
 * `slot + 1`; for the base list that is wrong from slot 4 on (slot 4 is area 5, procedure 6, not procedure 5 = School Road). */
static const int base_list[5] = {0, 1, 2, 3, 5};
void p4_golden_lmap_list(unsigned flags, int date_index, int preview, P4GoldenLmapList *list)
{
    list->count = 0;
    for (int i = 0; i < 5; ++i) list->area[list->count++] = base_list[i];
    if (preview) {
        list->area[list->count++] = 8; list->area[list->count++] = 6; list->area[list->count++] = 7;
        return;
    }
    if (!(flags & 0x200000u) && (flags & 0x100000u)) list->area[list->count++] = 8;
    if (!(flags & 0x10000u) && (flags & 0x4000u)) list->area[list->count++] = 6;
    if (!(flags & 0x20000u) && (flags & 0x8000u) && date_index <= 0x14A) list->area[list->count++] = 7;
}
int p4_golden_lmap_list_area(const P4GoldenLmapList *list, int page, int slot)
{
    const int index = page * P4_GOLDEN_LMAP_PAGE + slot;
    if (!list || page < 0 || slot < 0 || slot >= P4_GOLDEN_LMAP_PAGE || index >= list->count) return -1;
    return list->area[index];
}
int p4_golden_lmap_list_pages(const P4GoldenLmapList *list) { return list && list->count > P4_GOLDEN_LMAP_PAGE ? 2 : 1; }
int p4_golden_lmap_list_index(const P4GoldenLmapList *list, int area)
{
    for (int i = 0; list && i < list->count; ++i)
        if (list->area[i] == area) return i;
    return 0;
}
int p4_golden_lmap_list_proc(const P4GoldenLmapList *list, int page, int slot, int fallback)
{
    const int area = p4_golden_lmap_list_area(list, page, slot);
    return area < 0 ? fallback : area + 1;
}
const char *p4_golden_lmap_area_name(int area)
{
    static const char *const names[9] = {"Yasogami High School", "Central Shopping District", "Junes", "Samegawa Flood Plain", "School Road",
                                         "Dojima Residence", "Okina City", "Mt. Yasogami", "Shichiri Beach"};
    return area >= 0 && area < 9 ? names[area] : NULL;
}
