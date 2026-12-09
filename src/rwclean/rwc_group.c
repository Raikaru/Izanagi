/* SPDX-License-Identifier: MIT */
/* Izanagi RenderWare clean layer: the chunk group module (docs/rw_clean.md, plcore-group).
 *
 * The module keeps one free list of 0x24-byte entries (16 to a block, 4-aligned, one block at once, created in place at the descriptor the program keeps for it); its
 * one word of globals in the engine block holds the list. The engine's module walk opens and closes it. */
#define RWC_PLCORE 1
#include "rwc.h"

typedef struct RwcGroupGlobals {
    void *freeList;
} RwcGroupGlobals;

#define RWC_GROUP_GLOBALS RWC_MODULE_GLOBALS(RwcGroupGlobals, RWC_GROUP_MODULE)
#define RWC_GROUP_HINT 0x00040412u
#define RWC_GROUP_ENTRY 0x21
#define RWC_GROUP_PER_BLOCK 16
#define RWC_GROUP_ALIGN 4

void *RwFreeListCreateAndPreallocateSpace(RwInt32 entrySize, RwInt32 entriesPerBlock, RwInt32 alignment, RwInt32 numBlocksToPreallocate,
                                          void *inPlaceSpaceForFreeListStruct, RwUInt32 hint);
RwBool RwFreeListDestroy(void *freeList);

// FUN_003E46E0
void *_rwChunkGroupOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    RwcGroupGlobals *g;

    (void)size;
    RWC_GROUP_MODULE.globalsOffset = offset;
    g = RWC_GROUP_GLOBALS;
    g->freeList = RwFreeListCreateAndPreallocateSpace(RWC_GROUP_ENTRY, RWC_GROUP_PER_BLOCK, RWC_GROUP_ALIGN, 1, RWC_GROUP_LIST_DESC, RWC_GROUP_HINT);
    if (!g->freeList)
        return 0;
    RWC_GROUP_MODULE.numInstances++;
    return instance;
}

/* The list goes; the module's word keeps its address. */
// FUN_003E4760
void *_rwChunkGroupClose(void *instance, RwInt32 offset, RwInt32 size)
{
    RwcGroupGlobals *g = RWC_GROUP_GLOBALS;

    (void)offset;
    (void)size;
    RwFreeListDestroy(g->freeList);
    RWC_GROUP_MODULE.numInstances--;
    return instance;
}
