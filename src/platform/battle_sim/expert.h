#ifndef P4PC_BATTLE_SIM_EXPERT_H
#define P4PC_BATTLE_SIM_EXPERT_H
#include "observation.h"
#include <stdint.h>

struct bsim_choice {
    int64_t score;
    uint16_t candidate, target;
    /* Veteran (expert == 2): why the winner won (enum bsim_reason) and the runner-up's score, for the decision log. */
    uint16_t reason;
    int64_t runner_up;
};
enum bsim_reason { BSIM_REASON_NONE, BSIM_REASON_REVIVE, BSIM_REASON_HEAL, BSIM_REASON_GUARD, BSIM_REASON_WEAKNESS,
                   BSIM_REASON_DEBUFF, BSIM_REASON_BUFF, BSIM_REASON_PRIORITY, BSIM_REASON_PERSONA, BSIM_REASON_ATTACK,
                   BSIM_REASON_SP, BSIM_REASON_CURE, BSIM_REASON_EXPLORE, BSIM_REASON_TECHNICAL, BSIM_REASON_ALLOUT,
                   BSIM_REASON_COUNT };
/* Select exclusively from the copied observation; returns zero if there is no
 * legal command. target is the observation's unit index. expert: 0 strategic (policy 8), 1 expert (policy 9),
 * 2 veteran (policy 10, a different scorer: see the veteran section of expert.zig). */
int bsim_choose(const struct bsim_observation *observation, int expert, struct bsim_choice *choice);
/* Optional human-visible decision evidence; stream is a native FILE pointer. */
void bsim_trace_decision(void *stream, const struct bsim_observation *observation,
                         const struct bsim_choice *choice, unsigned policy, unsigned update);
#endif
