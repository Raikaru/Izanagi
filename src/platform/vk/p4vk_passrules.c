#include "p4vk_passrules.h"

int p4vk_rule_split_before_draw(const P4VkPassFacts *pass, const P4VkDrawFacts *draw, const P4VkDeviceRules *dev)
{
    if (!dev->lrzGuard || pass->opaque3d == 0) {
        return 0;
    }
    return draw->depthWrite && (draw->blend || !draw->colorMaskFull);
}

int p4vk_rule_feedback_layout_allowed(void)
{
    return 0;
}

int p4vk_rule_roaa_allowed(const P4VkPassFacts *pass, const P4VkDrawFacts *draw, const P4VkDeviceRules *dev)
{
    if (!dev->roaaIntraOk || !draw->selfOverlap || !draw->readsDest) {
        return 0;
    }
    return pass->non3dExactFree == 0;
}

int p4vk_rule_two_subpass(const P4VkPassFacts *pass, const P4VkDrawFacts *draw, const P4VkDeviceRules *dev)
{
    (void)pass;
    if (draw->dateAlphaWrite && dev->dateRectCopy) {
        return 0; /* T2 rect copy */
    }
    return draw->readsDest ? 1 : 0; /* a destination read through the attachment, copy-free (the direct DATE alpha read as well) */
}

P4VkLoad p4vk_rule_load_op(int firstOpIsFullClear, int fullyOverwrittenBeforeRead)
{
    if (firstOpIsFullClear) {
        return P4VK_LOAD_CLEAR;
    }
    return fullyOverwrittenBeforeRead ? P4VK_LOAD_DONT_CARE : P4VK_LOAD_LOAD;
}

int p4vk_rule_store_op(int readLaterByAPass, int readByTransferOrPresent)
{
    return readLaterByAPass || readByTransferOrPresent;
}
