/* p4vk: the frame's command list (see p4vk_ir.h). */
#include "p4vk_ir.h"

static P4VkCmd *sCmds;
static size_t sN, sCap;

P4VkCmd *p4vk_ir_push(P4VkCmdKind kind)
{
    P4VkCmd *c;

    if (sN == sCap) {
        sCap = sCap != 0 ? sCap * 2 : 1024;
        sCmds = (P4VkCmd *)realloc(sCmds, sCap * sizeof *sCmds);
        if (sCmds == NULL) {
            fprintf(stderr, "p4vk: out of memory for the frame list\n");
            abort();
        }
    }
    c = &sCmds[sN++];
    memset(c, 0, sizeof *c);
    c->kind = kind;
    return c;
}

size_t p4vk_ir_count(void)
{
    return sN;
}

/* planner access: the list stays valid until p4vk_ir_reset */
P4VkCmd *p4vk_ir_cmds(void)
{
    return sCmds;
}

void p4vk_ir_reset(void)
{
    sN = 0;
}
