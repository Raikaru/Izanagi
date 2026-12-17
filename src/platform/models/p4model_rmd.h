/* Retail RMD reader for animation retargeting (docs/modding/animations.md): the skeleton (frames, HAnim node
 * order), the animation slot layout of layer 0, the animation clips (RtAnim schemes 1 and 2, decoded to
 * per-node keys) and the attach table of a P4 RMD, read straight from its bytes. Pure C: no RenderWare,
 * guest memory or package state. The layouts are the ones tools/models/rwmodel.py documents and
 * mdlReadAuxChunks (FUN_0047B0C0) reads. */
#ifndef P4PC_PLATFORM_MODELS_P4MODEL_RMD_H
#define P4PC_PLATFORM_MODELS_P4MODEL_RMD_H

#include <stddef.h>
#include <stdint.h>

#define P4_RMD_NODES_MAX 255u
#define P4_RMD_SLOTS_MAX 64u

typedef struct P4RmdFrame {
    float rotation[9];   /* RwMatrix right, up, at rows as stored */
    float position[3];
    int32_t parent;      /* frame index, or -1 */
    int32_t nodeId;      /* HAnim node id, or -1 */
} P4RmdFrame;

typedef struct P4RmdAttach {
    int32_t id;          /* attach id (500: the weapon slot) */
    int32_t node;        /* HAnim node id */
    float matrix[16];    /* RwMatrix words (right, flags, up, pad, at, pad, pos, pad) */
} P4RmdAttach;

typedef struct P4RmdSlot {
    int32_t animation;   /* index into the file's animation chunks, or -1 */
    int32_t alias;       /* source slot, or -1 */
    int32_t placeholder; /* the shared placeholder animation */
} P4RmdSlot;

typedef struct P4RmdKey {
    double time;
    double q[4];         /* x, y, z, w */
    double t[3];
} P4RmdKey;

typedef struct P4RmdTrack {
    uint32_t count;
    P4RmdKey *keys;
} P4RmdTrack;

typedef struct P4RmdClip {
    double duration;
    uint32_t flags;
    uint32_t nodes;
    P4RmdTrack *tracks;  /* one per HAnim node in node order */
} P4RmdClip;

typedef struct P4Rmd {
    const uint8_t *data; /* not owned */
    size_t size;
    uint32_t frameCount;
    P4RmdFrame *frames;
    uint32_t nodeCount;
    int32_t *nodeId;     /* HAnim node order */
    uint32_t *nodeFrame; /* node index -> frame index */
    uint32_t animationCount;
    size_t *animationStart, *animationEnd; /* payload spans of the animation chunks */
    uint32_t slotCount;  /* layer 0 */
    P4RmdSlot slots[P4_RMD_SLOTS_MAX];
    uint32_t attachCount;
    P4RmdAttach *attach;
} P4Rmd;

/* Parses the RMD in `data` (kept by reference). 0, or -1 with a reason. */
int p4_rmd_parse(const uint8_t *data, size_t size, P4Rmd *out, char *error, size_t error_size);
void p4_rmd_free(P4Rmd *rmd);
/* Decodes animation chunk `index` into per-node tracks (times ascending). 0, or -1 with a reason. */
int p4_rmd_clip(const P4Rmd *rmd, uint32_t index, P4RmdClip *out, char *error, size_t error_size);
void p4_rmd_clip_free(P4RmdClip *clip);
/* The attach entry for `id`, or NULL. */
const P4RmdAttach *p4_rmd_attach(const P4Rmd *rmd, int32_t id);
/* The HAnim node index of `nodeId`, or -1. */
int32_t p4_rmd_node_index(const P4Rmd *rmd, int32_t nodeId);

/* A flat pack (252-byte name, u32 size, payload, next entry on a 64-byte boundary): the payload of the member
 * named `name` (case-insensitive) inside `pack`. 0, or -1. */
int p4_pack_member(const uint8_t *pack, size_t size, const char *name, const uint8_t **payload, size_t *payload_size);

#endif
