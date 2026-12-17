/* p4vk: the program pack as the executor sees it. A pack entry is what the offline tool made of one GL program (the assembled GLSL text of its two stages):
 * SPIR-V for both stages plus the reflection the executor needs to answer glGetUniformLocation locally and to feed uniforms. Today's source of entries is the
 * development pack (p4vk_devpack_dev.c: the spike's tools/p4vk_pack.py output, a directory of files); the exactness core's embedded pack (p4vk_core_iface.h:
 * p4vk_shader_pack_get / p4vk_resolve_gl_program) replaces it behind the same function without touching the executor. */
#ifndef P4VK_DEVPACK_H
#define P4VK_DEVPACK_H

#include <stddef.h>
#include <stdint.h>

#define P4VK_MAX_SAMP 6
#define P4VK_MAX_ATTR 16

enum { P4VK_U_F1, P4VK_U_F2, P4VK_U_F3, P4VK_U_F4, P4VK_U_I1, P4VK_U_M3, P4VK_U_M4 };

typedef struct P4VkPackUniform {
    char name[64];
    int type, count, offset; /* std140 byte offset in the program's uniform block */
} P4VkPackUniform;

typedef struct P4VkPackProgram {
    uint64_t srcKey;
    const uint32_t *vs, *fs;
    uint32_t vsBytes, fsBytes;
    const uint32_t *fs2;        /* the fragment shader reading the colour attachment instead of the snapshot (a destination-alpha test), or NULL */
    uint32_t fs2Bytes;
    int hasFs2;
    int uboSize;                /* bytes of the uniform block (0 = none) */
    int fetch;                  /* the fragment shader reads the colour attachment (subpassLoad at binding 7): needs a fetch-capable pass */
    int bones;                  /* P4Bones block at set 0 binding 1 */
    int snap;                   /* the fragment shader reads the game's snapshot texture (uDest): a copy of the target made before the draw is live */
    char deadSampler[64];       /* a sampler the pack dropped as unused (the copy path's uDest when the destination is read from the attachment) */
    int nUniform;
    P4VkPackUniform *uniform;
    int nSamp;
    struct { char name[64]; int binding; } samp[P4VK_MAX_SAMP];
    int nAttr;
    int attrLoc[P4VK_MAX_ATTR]; /* vertex input locations in the SPIR-V, in the order the pack lists them */
    uint8_t attrUint[P4VK_MAX_ATTR]; /* 1: an integer input (uvec4, read as R8G8B8A8_UINT: the bone indices) */
} P4VkPackProgram;

/* FNV-1a 64 of the vertex source, one NUL byte, the fragment source: the key every pack is indexed by (same as the offline tool). */
uint64_t p4vk_devpack_key(const char *vs, size_t vsLen, const char *fs, size_t fsLen);
/* find by the program's texts: the key (FNV-1a 64), with a fallback to the key the spike's development packs were written under */
const P4VkPackProgram *p4vk_devpack_find_src(const char *vs, size_t vsLen, const char *fs, size_t fsLen, uint64_t *keyOut);
/* The entry for a key, or NULL when the pack does not have the program. The returned memory lives until p4vk_devpack_close. */
const P4VkPackProgram *p4vk_devpack_find(uint64_t srcKey);
void p4vk_devpack_open(const char *devPackDir);
void p4vk_devpack_close(void);
/* Appends the source of programs the pack missed to <dir>/<key>.{vs,fs}.glsl (P4VK_DUMP_SHADERS=dir) so the offline tool can build them. */
void p4vk_devpack_note_miss(uint64_t srcKey, const char *vs, size_t vsLen, const char *fs, size_t fsLen);

#endif
