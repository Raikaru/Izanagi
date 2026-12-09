#include "p4ra_gate.h"

const char *p4ra_gate_reason(const P4RaGateInput *in)
{
    if (!in->enabled) return "";
    if (!in->player_run) return "RetroAchievements is off in test, capture and harness runs";
    if (!in->plain_ps2) return "RetroAchievements runs only in plain PS2 mode, not in Golden mode";
    if (in->mods_staged) return "RetroAchievements is off while mods are enabled (they can change the game)";
    if (in->packs_staged) return "RetroAchievements is off while engine packs are enabled (they can change the game)";
    if (in->scripted) return "RetroAchievements is off in scripted runs";
    if (!in->supported_os) return "RetroAchievements is not available on this platform yet";
    if (!in->has_user || !in->has_token) return "RetroAchievements is on but you are not logged in: run p4pc --ra-login";
    if (!in->has_disc) return "RetroAchievements needs the path of your disc image";
    return 0;
}
