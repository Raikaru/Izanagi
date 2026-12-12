#ifndef P4PC_BATTLE_SIM_OBSERVATION_H
#define P4PC_BATTLE_SIM_OBSERVATION_H

#include <stdint.h>

/* A snapshot contains only visible state, party resources, and remembered
 * outcomes. Enemy HP, affinities and RNG are deliberately not represented. */
enum { BSIM_UNITS_MAX = 12, BSIM_KNOWLEDGE_MAX = 64, BSIM_ITEMS_MAX = 1536,
       BSIM_PERSONAS_MAX = 12, BSIM_CANDIDATES_MAX = BSIM_ITEMS_MAX + 10 + 8 * BSIM_PERSONAS_MAX };
struct bsim_knowledge {
    uint32_t unit_uid, tried, weak, bad, vulnerable, probed, probed2;
    uint16_t native_id;
    uint8_t valid;
    uint32_t seen_elem; /* veteran: element mask of this enemy's damaging skills the party has watched it cast */
};
struct bsim_unit_observation {
    uint64_t action_uid;
    uint32_t unit_uid, status, tried, weak, bad, vulnerable, probed, probed2, expired_buffs;
    uint16_t native_id, hp, sp, max_hp, max_sp;
    int8_t buffs[5];
    uint8_t side, charged;
    /* Veteran (policy 10) additions: all of them are what a player sees or remembers; none reads enemy HP, affinity or RNG. */
    uint32_t seen_elem;   /* enemy: elements of its damaging skills seen cast (the move names it announced) */
    uint16_t hit_max;     /* party: largest single enemy hit seen on this member, scaled to an unguarded hit */
    uint16_t burst;       /* party: last hit taken from a charged enemy, scaled to an unguarded hit (0: none seen yet) */
    uint8_t down;         /* enemy: the Down icon is up (a weakness knocked it over) */
    uint8_t guarded;      /* party: this member guarded on its last command */
    uint8_t charge_kind;  /* enemy: 1 Power Charge (its next physical hit), 2 Mind Charge (its next magic hit), as the status icon shows */
    /* party: the affinity words the Status/Persona menu shows for this member now (retail elements 0..7, element 5 is 0), same flags as the
     * Persona observation below. A player knows which member is weak to Fire. */
    uint32_t aff[8];
};
struct bsim_candidate_observation {
    uint32_t buff_mask, status_mask, cost;
    uint16_t skill, item, menu_index, targets, held_targets, first_target;
    int16_t power, element;
    uint8_t wheel, group, hp_effect, sp_effect, cost_kind, status_mode, persona_slot;
    /* Veteran: HP this heal (skill or item) was last seen to restore on a party member; 0 until seen. */
    uint16_t learned;
};
struct bsim_persona_observation {
    uint16_t id, skills[8];
    uint8_t slot, stats[5];
    /* Veteran: the affinity words of the Persona menu's panel, retail elements 0..7 (phys, fire, ice, elec, wind, almighty,
     * light, dark; element 5 is always 0). Flags: 0x01000000 null, 0x02000000 repel, 0x04000000 drain, 0x08000000 weak, 0x10000000 resist. */
    uint32_t aff[8];
};
struct bsim_observation {
    struct bsim_unit_observation units[BSIM_UNITS_MAX];
    struct bsim_persona_observation personas[BSIM_PERSONAS_MAX];
    struct bsim_candidate_observation candidates[BSIM_CANDIDATES_MAX];
    uint32_t focus_uid, healer_uid[8];
    uint8_t healer_count, durable, setup_pending, switched;
    uint16_t unit_count, candidate_count, actor_index, persona_count, lead_slot;
    uint8_t is_boss;
    /* Veteran: scenario options.first_attempt. The policy then leaves out its boss GUIDE (a published walkthrough) and plays as a first-time player: what it has watched only. */
    uint8_t first_attempt;
};
/* Knowledge is copied from observed hit packets, never hidden affinity. */
int bsim_observe(struct bsim_observation *out, uint32_t panel, uint32_t actor,
                 uint32_t scratch, uint32_t skill_base, uint32_t skill_rows,
                 const struct bsim_knowledge *knowledge, unsigned knowledge_count);

#endif
