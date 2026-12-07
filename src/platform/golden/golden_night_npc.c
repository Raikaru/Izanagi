/* Golden's night NPC table / script names (include/p4pc/golden_night_npc.h). */
#include "p4pc/golden_night_npc.h"
#include "p4pc/game_mode.h"
#include <stdio.h>
#include <string.h>

int p4_golden_night_npc_active(unsigned time_slot)
{
    return p4_game_mode() == P4_GAME_MODE_GOLDEN && (time_slot & 0xFFu) == (unsigned)P4_GOLDEN_NIGHT_SLOT;
}

static int digit3(const char *s) { return s[0] >= '0' && s[0] <= '9' && s[1] >= '0' && s[1] <= '9' && s[2] >= '0' && s[2] <= '9'; }

int p4_golden_night_npc_name(char *path, size_t capacity, unsigned time_slot)
{
    static const char suffix[] = "_yoru";
    static unsigned logged;
    if (!path || !p4_golden_night_npc_active(time_slot)) return 0;
    size_t length = strlen(path);
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    size_t base_length = length - (size_t)(base - path);
    /* the shapes of the engine's formats: n%03d_%03d.bin and n%03d_%03d.bf (lower case) */
    if (base_length < 11 || base[0] != 'n' || !digit3(base + 1) || base[4] != '_' || !digit3(base + 5)) return 0;
    const char *extension = base + 8;
    if (strcmp(extension, ".bin") && strcmp(extension, ".bf")) return 0;
    if (length + sizeof suffix > capacity) return 0;                      /* sizeof suffix counts the terminator, so this keeps room for it */
    memmove(path + (extension - path) + sizeof suffix - 1, extension, strlen(extension) + 1);
    memcpy(path + (extension - path), suffix, sizeof suffix - 1);
    if (logged < 12) {
        ++logged;
        fprintf(stderr, "Golden night NPC files: %s%c", path, 10);
    }
    return 1;
}
