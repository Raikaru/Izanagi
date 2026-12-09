/* Model effect blocks: the embedded EPL (the engine's particle-effect format) that an RMD file's
 * 0xF0F000E0 chunk carries, and what [resource-effect] (docs/modding/models.md, "Model effects") may
 * attach to a model. Pure C: no RenderWare, guest memory or package state.
 *
 * Layout, as the retail effect loader reads it (decomp mdlEffect.c, effParticle.c):
 *   chunk   12-byte header (type 0xF0F000E0, length, stamp), a 20-byte record { u16 first, u16 last,
 *           u32 length, u32 skip, u32 flags, u32 unknown }, `skip` bytes, then `length` bytes of EPL
 *   EPL     0x80 bytes of root state, +0x80 node count, +0x88 offset of the node table, nodes of 0xC0
 *           bytes: +0x90 offset of the node's source descriptor, +0x94/+0x98 source index and flags,
 *           +0x9C the node's name
 *   source  a descriptor (+0x0C id, +0x10/+0x14 offset and size of the parameter block, +0x1C kind,
 *           +0x20/+0x24 offset and size of the resource block), offsets counted from the descriptor
 *   P-SPIRL id 3, kind 4: a 0xF4-byte WaveSpawnParameters block and a 4-byte resource holding the
 *           effect texture index (the 22 `effect/be_00NN` textures); P-SMOKE (id 1, 0xF0 bytes), P-SPARK (id 2,
 *           0xE0) and P-HSPAK (id 5, 0xE8) share its header fields (emission duration, rate, colour keys,
 *           lifetime) and are accepted too
 * The loader trusts these offsets, so every block is validated before it can reach the engine. */
#ifndef P4PC_PLATFORM_MODELS_P4MODEL_EFFECT_H
#define P4PC_PLATFORM_MODELS_P4MODEL_EFFECT_H

#include <stddef.h>
#include <stdint.h>

#define P4_EFFECT_CHUNK_TYPE 0xF0F000E0u
#define P4_EFFECT_BLOCK_MAX 16384u   /* the largest EPL a declaration may attach */
#define P4_EFFECT_NODES_MAX 8u
#define P4_EFFECT_TEXTURES 22u        /* effect/be_0001 .. be_0022: texture indices 0..21 */
#define P4_EFFECT_COLORS 4u           /* colour key slots of a particle emitter */
#define P4_EFFECT_LIFE_MAX 240u       /* frames */
#define P4_EFFECT_DURATION_MAX 3600  /* frames an emitter may be asked to emit for */
#define P4_EFFECT_RATE_MAX 8          /* particles per frame a declaration may ask for */
#define P4_EFFECT_SIZE_MIN 10         /* percent of the block's particle size */
#define P4_EFFECT_SIZE_MAX 400
#define P4_EFFECT_SCALE_MAX 400       /* percent for speed, height and radius */
#define P4_EFFECT_OFFSET_MAX 200      /* centimetres, each axis */
/* P4EffectNodePatch.set bits: which of the optional numeric knobs are written (zero = untouched). */
#define P4_EFFECT_SET_OFFSET 1u
#define P4_EFFECT_SET_SPEED 2u
#define P4_EFFECT_SET_HEIGHT 4u
#define P4_EFFECT_SET_RADIUS 8u
#define P4_EFFECT_SET_ALPHA 16u

/* An RGB triple per colour key; the key's alpha is kept. */
typedef struct P4EffectNodePatch {
    unsigned colorCount;                  /* 0: colours untouched, else 1..P4_EFFECT_COLORS keys to replace */
    uint8_t colors[P4_EFFECT_COLORS][3];
    int texture;                          /* -1: untouched, else 0..P4_EFFECT_TEXTURES-1 */
    int life;                             /* -1: untouched, else frames 1..P4_EFFECT_LIFE_MAX */
    int size;                             /* -1: untouched, else percent P4_EFFECT_SIZE_MIN..MAX of the particle size */
    int rate;                             /* -1: untouched, else the base count per frame, 1..P4_EFFECT_RATE_MAX (the block's emissionVariation scales it by rand * (1.1 - variation)) */
    int duration;                         /* 0: untouched, -1: emit for as long as the model is shown, else frames 1..P4_EFFECT_DURATION_MAX */
    uint32_t set;                         /* P4_EFFECT_SET_* bits of the fields below that are written */
    int local;                            /* 0: untouched, 1: particles live in the attach point's frame (follow the weapon), 2: world space */
    int axis;                             /* 0: untouched, 1: the emitter's own +Y runs along the attach point's +Y, 2: along -Y */
    int blend;                            /* 0: untouched, 1: alpha blend, 2: additive */
    float offset[3];                      /* the emitter's position in the attach point's frame, cm (SET_OFFSET) */
    int speed, height, radius;            /* percent of a spiral emitter's rise speed, height range and (end) radius (SET_SPEED/HEIGHT/RADIUS) */
    int alpha;                            /* 0..255 particle opacity (SET_ALPHA) */
} P4EffectNodePatch;
/* A patch that changes nothing (texture, life, size and rate use -1 for untouched). */
#define P4_EFFECT_PATCH_NONE ((P4EffectNodePatch){0, {{0}}, -1, -1, -1, -1, 0, 0, 0, 0, 0, {0, 0, 0}, 0, 0, 0, 0})

/* The chunk with the given ordinal (0 = first, in file order) among a model file's 0xF0F000E0 chunks:
 * `payload` points into the file at its EPL. The scan needs the chunk's own header and record to be
 * consistent and inside the file; the EPL itself is not trusted (validate it). 0, or -1 when absent. */
int p4_effect_chunk_find(const uint8_t *file, size_t size, unsigned ordinal, const uint8_t **payload, uint32_t *length,
                         uint16_t *first, uint16_t *last, uint32_t *flags);
/* Accepts only an EPL whose every offset stays inside it and whose nodes are all kind-4 particle emitters (family 1:
 * smoke, spark, spiral, hit spark) with their known parameter block size and a texture index below P4_EFFECT_TEXTURES. Bounded
 * particle counts, finite numbers. 0, or -1 with a reason. */
int p4_effect_validate(const uint8_t *epl, size_t size, char *why, size_t capacity);
/* The number of nodes of a valid EPL (the patch's node indices are below it). */
unsigned p4_effect_node_count(const uint8_t *epl);
/* Rewrites the node's colour keys' RGB, texture index, particle lifetime, size and emission rate in place, then validates the
 * result. Colours replace only keys the block already has (colour mode + 2, in the order start, end, middles). 0, or -1 with a
 * reason (the block is then partly written: discard it). */
int p4_effect_patch(uint8_t *epl, size_t size, unsigned node, const P4EffectNodePatch *patch, char *why, size_t capacity);
/* The colour keys' count of a node: its colour mode (params +0x2C) plus two. */
unsigned p4_effect_node_colors(const uint8_t *epl, unsigned node);

#endif
