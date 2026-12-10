/* Animation retargeting (docs/modding/animations.md): a donor character's animation clips re-expressed on a host
 * skeleton by world-space rotation copy, and the animated weapon grip. Pure C: no RenderWare, guest memory or package
 * state.
 *
 * Rotations: for every biped node (HAnim ids 1000..1099) both rigs have, the host's world rotation is the donor's
 * (the biped bind poses agree, so limb directions and hand poses are the donor's); the host's local rotation is the
 * parent's inverse world rotation times it. Translations stay the host's bind translations (bone lengths), except
 * that a donor node whose translation moves (pelvis, foot targets) moves the host's the same world distance scaled
 * by the host/donor pelvis height. Every key time of the donor is kept: donor timing is preserved.
 *
 * Grip: all donors hold the weapon in a dummy that animates under the hand; a free host dummy under the host's hand
 * is driven so that a weapon attached to it sits relative to the hand exactly as on the donor, per key time. */
#ifndef P4PC_PLATFORM_MODELS_P4MODEL_RETARGET_H
#define P4PC_PLATFORM_MODELS_P4MODEL_RETARGET_H

#include "p4model.h"
#include "p4model_rmd.h"

typedef struct P4Rig {
    uint32_t frames;
    int32_t *parent;         /* frame -> parent frame or -1 */
    double (*bindR)[9];      /* local bind rotation, column-vector convention (the transpose of RenderWare's rows) */
    double (*bindT)[3];
    uint32_t *order;         /* frames, parents first */
    uint32_t nodes;          /* animated hierarchy nodes */
    int32_t *nodeId;         /* node -> HAnim id (negative: not a biped id) */
    uint32_t *nodeFrame;     /* node -> frame */
    int32_t *frameNode;      /* frame -> node or -1 */
} P4Rig;

/* An empty rig for `frames` frames and `nodes` nodes (all arrays allocated and zeroed; frameNode -1). */
int p4_rig_alloc(P4Rig *rig, uint32_t frames, uint32_t nodes);
/* Fills `order` from `parent`. 0, or -1 when a frame's parent chain loops. */
int p4_rig_finish(P4Rig *rig);
int p4_rig_from_rmd(const P4Rmd *rmd, P4Rig *rig);
void p4_rig_free(P4Rig *rig);
int32_t p4_rig_node_of_id(const P4Rig *rig, int32_t nodeId);
/* The world Y of a node at bind pose. */
double p4_rig_bind_world_y(const P4Rig *rig, int32_t nodeId);

/* Matrices: 3x3 row-major in column-vector convention; the 4x4 of a weapon grip is RenderWare's row-vector form. */
void p4_quat_to_m(const double q[4], double m[9]);
void p4_m_to_quat(const double m[9], double q[4]);

typedef struct P4Grip {
    int32_t hostNodeId;      /* the free host dummy that is driven (5023) */
    uint32_t donorFrame;     /* the donor frame the weapon hangs from */
    double matrix[16];       /* the donor's attach entry matrix (row-vector 4x4) */
    int32_t donorHandId;     /* the biped hand both rigs share (1075) */
    int32_t hostHandId;
} P4Grip;

typedef struct P4RetargetOptions {
    double scale;            /* host / donor pelvis height */
    int delta;               /* donor local axes differ from the host's: copy the world delta from the donor's bind */
    const P4Grip *grip;      /* drive the grip dummy, or NULL */
} P4RetargetOptions;

/* Re-expresses `clip` (tracks per donor node) on the host rig: tracks per host node, every donor key time kept,
 * rotation signs made continuous, tracks that never move reduced to two keys (time 0 and the duration). 0, or -1. */
int p4_retarget_clip(const P4Rig *host, const P4Rig *donor, const P4RmdClip *clip, const P4RetargetOptions *options,
                     P4RmdClip *out, char *error, size_t error_size);

/* ------------------------------------------------------------------------------------------------
 * Kits */

#define P4_KIT_MAGIC 0x4B413450u /* "P4AK" */
#define P4_KIT_VERSION 2u
#define P4_KIT_COOKER_ID "p4model-retarget-3"
#define P4_KIT_ROW_FIRST 0x1Au   /* MODEL.TBL party row: hit intervals and 27 ten-byte motion records */
#define P4_KIT_ROW_BYTES 0x130u
#define P4_KIT_GRIP_NONE 0u
#define P4_KIT_GRIP_DRIVEN 1u    /* attach 500 -> the driven dummy, identity */
#define P4_KIT_GRIP_STATIC 2u    /* attach 500 -> gripNode with gripMatrix */

typedef struct P4KitHeader {
    uint32_t magic, version, bytes, bodyCrc;
    char source[68];             /* SHA-256 hex of the cooker id and every input byte, NUL-terminated */
    uint32_t unit;               /* the party member whose model takes the set */
    uint32_t gripMode;
    int32_t gripNode;            /* HAnim node id attach 500 is moved to */
    float gripMatrix[12];        /* right, up, at, pos (a static grip) */
    uint32_t hasRow;
    uint8_t row[P4_KIT_ROW_BYTES];
    uint32_t nodes, nodeIdsOffset;        /* the host hierarchy the animations are built for (int32 ids) */
    uint32_t animations, animationsOffset; /* P4ModelCookedAnimation[animations], layer 0, slot = the table slot */
    uint32_t hasKind;            /* the donor's party-table kind byte (+0x14A: 0 Yu/Yosuke/Teddie slash, 2-4 blunt, 5 gun) */
    uint32_t kind;               /* which presentation the Attack skill takes: hit effect and sound slots (btlActionGetEffectIndices), ranged or not */
    uint32_t reserved[4];
} P4KitHeader;

typedef struct P4KitInput {
    const P4Rmd *host;
    const P4Rig *hostRig;
    const P4Rig *donorRig;
    /* The donor's clip for host slot `slot`: 0 with a clip, 1 when the donor has none (the host keeps its own),
     * -1 on error. */
    int (*clip)(void *user, uint32_t slot, P4RmdClip *out, char *error, size_t error_size);
    void *user;
    P4RetargetOptions options;
    uint32_t gripMode;
    int32_t gripNode;
    float gripMatrix[12];
    const uint8_t *row;          /* P4_KIT_ROW_BYTES of the donor's MODEL.TBL row, or NULL */
    int hasKind;
    uint32_t kind;
    uint32_t unit;
    const char *source;          /* 64 hex characters */
} P4KitInput;

/* Cooks a kit blob (malloc'd). 0, or -1 with a reason. */
int p4_kit_cook(const P4KitInput *input, uint8_t **blob, size_t *size, char *error, size_t error_size);
/* 0 when `blob` is a complete, self-consistent kit. */
int p4_kit_check(const uint8_t *blob, size_t size);

static inline const P4KitHeader *p4_kit_header(const uint8_t *blob)
{
    return (const P4KitHeader *)(const void *)blob;
}
static inline const int32_t *p4_kit_node_ids(const uint8_t *blob)
{
    return (const int32_t *)(const void *)(blob + p4_kit_header(blob)->nodeIdsOffset);
}
static inline const P4ModelCookedAnimation *p4_kit_animation(const uint8_t *blob, uint32_t i)
{
    return (const P4ModelCookedAnimation *)(const void *)(blob + p4_kit_header(blob)->animationsOffset) + i;
}
/* The RtAnimAnimation chunk (0x1B) of kit animation `i`, via p4_model_animation_stream; size as there. */
size_t p4_kit_animation_stream(const uint8_t *blob, uint32_t i, uint8_t *out, size_t capacity, char *error, size_t error_size);

/* Cache: <directory>/<source>.p4ak, written atomically. */
int p4_kit_cache_load(const char *directory, const char *source, uint8_t **out, size_t *out_size);
int p4_kit_cache_store(const char *directory, const uint8_t *blob, size_t size);

#endif
