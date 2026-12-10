/* Kit donors: the retail RMD of a party member (the PS2 disc's BC004, BC006, BC007 ...) as the source of a borrowed
 * animation set (p4model_retarget.h). The Golden donor is p4model_donor_golden.c. */
#include "p4model_donor.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct RmdDonor {
    const P4Rmd *rmd;
} RmdDonor;

static int rmd_clip(void *user, uint32_t slot, P4RmdClip *out, char *error, size_t error_size)
{
    const P4Rmd *d = ((RmdDonor *)user)->rmd;
    memset(out, 0, sizeof *out);
    if (slot >= d->slotCount) return 1;
    const P4RmdSlot *s = &d->slots[slot];
    int32_t animation = s->animation;
    if (animation < 0 && s->alias >= 0 && (uint32_t)s->alias < d->slotCount) animation = d->slots[s->alias].animation;
    if (animation < 0) return 1;
    return p4_rmd_clip(d, (uint32_t)animation, out, error, error_size) ? -1 : 0;
}

int p4_kit_donor_grip(const P4Rmd *donor, const P4Rig *donorRig, const P4Rig *hostRig, int32_t hostDummyId, P4Grip *grip, char *error,
                      size_t error_size)
{
    const P4RmdAttach *entry = p4_rmd_attach(donor, 500);
    if (!entry) {
        snprintf(error, error_size, "the donor has no attach entry 500 (the weapon slot)");
        return -1;
    }
    const int32_t node = p4_rig_node_of_id(donorRig, entry->node);
    if (node < 0 || p4_rig_node_of_id(donorRig, 1075) < 0 || p4_rig_node_of_id(hostRig, 1075) < 0 ||
        p4_rig_node_of_id(hostRig, hostDummyId) < 0) {
        snprintf(error, error_size, "the grip needs the donor's weapon node %d, hand 1075 and the host's free node %d", (int)entry->node,
                 (int)hostDummyId);
        return -1;
    }
    const int32_t dummy = p4_rig_node_of_id(hostRig, hostDummyId), hand = p4_rig_node_of_id(hostRig, 1075);
    int32_t ancestor = hostRig->parent[hostRig->nodeFrame[dummy]];
    while (ancestor >= 0 && ancestor != (int32_t)hostRig->nodeFrame[hand]) ancestor = hostRig->parent[ancestor];
    if (ancestor < 0) {
        snprintf(error, error_size, "the host's free node %d must hang under the hand 1075", (int)hostDummyId);
        return -1;
    }
    memset(grip, 0, sizeof *grip);
    grip->hostNodeId = hostDummyId;
    grip->donorFrame = donorRig->nodeFrame[node];
    grip->donorHandId = grip->hostHandId = 1075;
    const float *m = entry->matrix;
    const double rows[16] = {m[0], m[1], m[2], 0, m[4], m[5], m[6], 0, m[8], m[9], m[10], 0, m[12], m[13], m[14], 1};
    memcpy(grip->matrix, rows, sizeof rows);
    return 0;
}

int p4_kit_cook_rmd_donor(const P4KitRmdDonor *in, uint8_t **blob, size_t *size, char *error, size_t error_size)
{
    P4Rmd host, donor;
    P4Rig hostRig, donorRig;
    int result = -1;
    memset(&host, 0, sizeof host);
    memset(&donor, 0, sizeof donor);
    memset(&hostRig, 0, sizeof hostRig);
    memset(&donorRig, 0, sizeof donorRig);
    if (p4_rmd_parse(in->host, in->hostSize, &host, error, error_size)) {
        return -1;
    }
    if (p4_rmd_parse(in->donor, in->donorSize, &donor, error, error_size)) goto done;
    if (p4_rig_from_rmd(&host, &hostRig) || p4_rig_from_rmd(&donor, &donorRig)) {
        snprintf(error, error_size, "a skeleton is malformed");
        goto done;
    }
    const double hostHeight = p4_rig_bind_world_y(&hostRig, 1000), donorHeight = p4_rig_bind_world_y(&donorRig, 1000);
    if (!(hostHeight > 1.0) || !(donorHeight > 1.0)) {
        snprintf(error, error_size, "a skeleton has no pelvis (node 1000) above the ground");
        goto done;
    }
    RmdDonor user = {&donor};
    P4Grip grip;
    P4KitInput input;
    memset(&input, 0, sizeof input);
    input.host = &host;
    input.hostRig = &hostRig;
    input.donorRig = &donorRig;
    input.clip = rmd_clip;
    input.user = &user;
    input.options.scale = hostHeight / donorHeight;
    input.row = in->row;
    input.hasKind = in->hasKind;
    input.kind = in->kind;
    input.unit = in->unit;
    input.source = in->source;
    if (in->grip) {
        if (p4_kit_donor_grip(&donor, &donorRig, &hostRig, in->gripDummy, &grip, error, error_size)) goto done;
        input.options.grip = &grip;
        input.gripMode = P4_KIT_GRIP_DRIVEN;
        input.gripNode = in->gripDummy;
    }
    result = p4_kit_cook(&input, blob, size, error, error_size);
done:
    p4_rig_free(&hostRig);
    p4_rig_free(&donorRig);
    p4_rmd_free(&host);
    p4_rmd_free(&donor);
    return result;
}
