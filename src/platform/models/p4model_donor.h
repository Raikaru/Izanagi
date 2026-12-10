/* Kit donors (docs/modding/animations.md). */
#ifndef P4PC_PLATFORM_MODELS_P4MODEL_DONOR_H
#define P4PC_PLATFORM_MODELS_P4MODEL_DONOR_H

#include "p4model_retarget.h"

#define P4_KIT_GRIP_DUMMY 5023 /* the free node under the host's other hand a driven grip uses */

typedef struct P4KitRmdDonor {
    const uint8_t *host, *donor;   /* RMD bytes (a pack member's payload) */
    size_t hostSize, donorSize;
    const uint8_t *row;            /* P4_KIT_ROW_BYTES of the donor's MODEL.TBL row, or NULL */
    int hasKind;                   /* the donor's kind byte (row +0x14A) is taken too */
    uint32_t kind;
    uint32_t unit;
    const char *source;            /* 64 hex characters */
    int grip;                      /* re-point the weapon grip (animated, from the donor's attach entry 500) */
    int32_t gripDummy;
} P4KitRmdDonor;

/* Cooks a kit whose donor is a retail RMD. 0 with a malloc'd blob, or -1 with a reason. */
int p4_kit_cook_rmd_donor(const P4KitRmdDonor *input, uint8_t **blob, size_t *size, char *error, size_t error_size);
/* The driven grip of a donor RMD on a host rig. */
int p4_kit_donor_grip(const P4Rmd *donor, const P4Rig *donorRig, const P4Rig *hostRig, int32_t hostDummyId, P4Grip *grip, char *error,
                      size_t error_size);

typedef struct P4KitGoldenDonor {
    const uint8_t *host;           /* the PS2 host's RMD */
    size_t hostSize;
    const uint8_t *goldenHost;     /* Golden's protagonist AMD: names its bones by the host's HAnim ids */
    size_t goldenHostSize;
    const uint8_t *donor;          /* Golden's donor AMD (the human Teddie) */
    size_t donorSize;
    const uint8_t *gripRmd;        /* a PS2 RMD whose attach entry 500 gives the weapon grip (BC008) */
    size_t gripRmdSize;
    const uint8_t *row;            /* Golden's MODEL.TBL row of the unit (382 bytes), or NULL */
    uint32_t unit;
    const char *source;
} P4KitGoldenDonor;

/* Cooks a kit whose donor is a Golden model. 0 with a malloc'd blob, or -1 with a reason. */
int p4_kit_cook_golden_donor(const P4KitGoldenDonor *input, uint8_t **blob, size_t *size, char *error, size_t error_size);
/* A donor's weapon grip collapsed onto the biped hand `handId`: the node and the 12 matrix floats. */
int p4_kit_static_grip(const P4Rmd *donor, int32_t handId, int32_t *node, float matrix[12], char *error, size_t error_size);

#endif
