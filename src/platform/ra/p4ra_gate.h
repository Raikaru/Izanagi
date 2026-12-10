/* When RetroAchievements may run (docs/platform/retroachievements.md, "Refusals"): the one place that decides, pure so a host test covers every row. */
#ifndef P4PC_PLATFORM_RA_P4RA_GATE_H
#define P4PC_PLATFORM_RA_P4RA_GATE_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct P4RaGateInput {
    int enabled;        /* [retroachievements] enabled / P4PC_RA */
    int player_run;     /* a person's run: no test, gate, capture, lockstep or harness switch (p4cfg_player_run) */
    int plain_ps2;      /* [game] mode is ps2 (not Golden, not invalid) */
    int mods_staged;    /* mods the game loaded (p4_mods_count): the bundled Hard mode, Challenge, Randomizer, QoL ... or any other */
    int packs_staged;   /* engine/content packs the game loaded (p4_packs_count) */
    int scripted;       /* scripted input, the battle simulator, a mod-witness run */
    int supported_os;   /* a platform with a transport (desktop; Android after its launcher bridge) */
    int has_user;       /* a user name is configured */
    int has_token;      /* a token is stored */
    int has_disc;       /* the player's disc image path is known */
    int hard_mode;      /* the bundled Hard mode mod is among the staged mods (named in the reason) */
} P4RaGateInput;

/* The mod policy (docs/platform/retroachievements.md, "Mods and packs"): a staged mod or pack counts as `mods_staged`/`packs_staged` unless its capability claims
 * (p4_package_provider_claims, packages.h P4_PACKAGE_CLAIM_*) say it can only change how the game looks: a cosmetic claim and none of files, script, semantic, tables or
 * native. 1 when `claims` is cosmetic only. Everything that touches game rules, data, files or code is not. */
int p4ra_gate_claims_cosmetic_only(unsigned claims);

/* NULL when RetroAchievements may start; otherwise the reason, a short sentence for the log and the notice. An unset `enabled` returns "" (silently off). */
const char *p4ra_gate_reason(const P4RaGateInput *input);

#ifdef __cplusplus
}
#endif
#endif
