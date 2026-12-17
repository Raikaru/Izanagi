/* SPDX-License-Identifier: MIT */
/* Persona 4 (SLUS_217.82) binding of the RenderWare clean layer: where this program keeps the engine's globals.
 * Interoperability facts (data addresses, recorded as numbers); the build gives each name its address (the decomp's
 * D_<address> data symbols). Another game provides bind/<game>.h with the same RWC_* names (docs/rw_clean.md,
 * "Binding a game"). Included by rwc.h after RwcModuleInfo and the allocator slot types are declared. */
#ifndef RWC_BIND_P4_H
#define RWC_BIND_P4_H

/* The engine's globals block (RwEngineInstance, 0x008872E0). */
extern RwUInt8 D_008872E0[];
#define RWC_ENGINE_BLOCK D_008872E0

/* The engine's allocator slots (0x008873E8..0x008873FC): malloc, free, realloc, calloc, then the free-list allocate and free entries. */
#ifdef RWC_PLCORE      /* the plcore sources define RWC_PLCORE before rwc.h: the math units' declarations (and their census rows) stay as they were */
extern RwcMallocFn D_008873E8;
extern RwcFreeFn D_008873EC;
extern RwcReallocFn D_008873F0;
extern RwcCallocFn D_008873F4;
#define RWC_ALLOC_MALLOC D_008873E8
#define RWC_ALLOC_FREE D_008873EC
#define RWC_ALLOC_REALLOC D_008873F0
#define RWC_ALLOC_CALLOC D_008873F4
#endif
extern RwcFreeListAllocFn D_008873F8;
extern RwcFreeListFreeFn D_008873FC;
#define RWC_ALLOC_FREELIST_ALLOC D_008873F8
#define RWC_ALLOC_FREELIST_FREE D_008873FC

/* Module bookkeeping records (gp-relative words): vector 0x00764890, matrix 0x00764858; the colour module's
 * instance count 0x0076484C; the matrix free list's descriptor 0x008871C0. */
extern RwcModuleInfo D_00764890;
extern RwcModuleInfo D_00764858;
extern RwInt32 D_0076484C;
extern RwUInt8 D_008871C0[];
#define RWC_VECTOR_MODULE D_00764890
#define RWC_MATRIX_MODULE D_00764858
#define RWC_COLOR_INSTANCES D_0076484C
#define RWC_MATRIX_FREELIST_DESC D_008871C0

#ifdef RWC_PLCORE
/* The error module's bookkeeping record (0x00764850), the engine's list of every free list (0x00764868: head link) and the free list
 * the descriptors come from (0x008871F0). */
extern RwcModuleInfo D_00764850;
extern RwUInt8 D_00764868[];
extern RwUInt8 D_008871F0[];
extern RwInt32 D_00764860;
extern RwcModuleInfo D_00764870;
extern RwUInt32 D_00887408;
extern RwUInt32 D_00764864;
#define RWC_ERROR_MODULE D_00764850
#define RWC_FREELIST_LINKS_ADDR D_00764868
#define RWC_FREELIST_DESCRIPTORS D_008871F0
/* The memory module's open flag (0x00764860) and the word holding the descriptors' free list (0x00764864). */
#define RWC_MEMORY_OPEN D_00764860
/* The resource module's record (0x00764870) and the engine's resource arena size word (0x00887408, the engine block + 0x128). */
#define RWC_RES_MODULE D_00764870
#define RWC_RES_ARENA_SIZE_WORD D_00887408
#define RWC_MEMORY_DESCRIPTORS_WORD D_00764864
/* The stream module's bookkeeping record (0x00764878) and its free list's descriptor (0x00887220). */
extern RwcModuleInfo D_00764878;
extern RwUInt8 D_00887220[];
#define RWC_STREAM_MODULE D_00764878
#define RWC_STREAM_FREELIST_DESC D_00887220
/* The plugin registry module: the word holding its entries' free list (0x00764888), the descriptor that list is created in place at (0x00887250) and the
 * engine's "open" word (0x007648A8, set by the engine's open: plugins can only be added while it is 0). */
extern void *D_00764888;
extern RwUInt8 D_00887250[];
extern RwInt32 D_007648A8;
extern RwInt32 D_00763C68[];
#define RWC_PLUGIN_FREELIST_WORD D_00764888
#define RWC_PLUGIN_FREELIST_DESC D_00887250
#define RWC_ENGINE_OPENED D_007648A8
/* The engine's table of string functions (0x008873A4, 17 words: the engine block + 0xC4). The type is the string unit's own (rwc_string.c). */
struct RwcStringFuncs;
extern struct RwcStringFuncs D_008873A4;
#define RWC_STRING_FUNCS D_008873A4
/* The chunk group module: its bookkeeping record (0x00764898: the offset of its one word of globals, 0x488, and its open count) and the descriptor its free list is created at (0x00887280). */
extern RwcModuleInfo D_00764898;
extern RwUInt8 D_00887280[];
#define RWC_GROUP_MODULE D_00764898
#define RWC_GROUP_LIST_DESC D_00887280
/* The registry's entries' free list parameters (0x00763C68: entries per block, blocks to preallocate; initial data 0x40 and 1). */
#define RWC_PLUGIN_LIST_PARAMS D_00763C68
#endif

#ifdef RWC_CORE
/* The frame module (core-frame): its bookkeeping record (0x007648B0: the offset of its globals in the engine block, 0x164, and its open count), the descriptor
 * its free list is created in place at (0x0088B2E0), the engine's list of dirty root frames (0x0088739C: head link) and the frame plugin registry (0x0070B7A0). */
extern RwcModuleInfo D_007648B0;
extern RwUInt8 D_0088B2E0[];
extern RwUInt8 D_0088739C[];
extern RwUInt8 D_0070B7A0[];
#define RWC_FRAME_MODULE D_007648B0
#define RWC_FRAME_LIST_DESC D_0088B2E0
#define RWC_FRAME_DIRTY_ADDR D_0088739C
#define RWC_FRAME_REGISTRY_ADDR D_0070B7A0
/* The texture module (core-texture): its bookkeeping record (0x007648D0: the offset of its globals, 0x3F4, and its open count), the word that keeps its default dictionary (0x007648C8),
 * the descriptors its two free lists are created in place at (a texture's 0x0088B3D0, a dictionary's 0x0088B3A0), the registries of textures (0x0070B800) and dictionaries
 * (0x0070B820) and the engine's device entry a texture that gets a raster calls (0x00887348). */
extern RwcModuleInfo D_007648D0;
extern void *D_007648C8;
extern RwUInt8 D_0088B3D0[];
extern RwUInt8 D_0088B3A0[];
extern RwUInt8 D_0070B800[];
extern RwUInt8 D_0070B820[];
extern RwInt32 (*D_00887348)(void *, void *, RwInt32);
#define RWC_TEX_MODULE D_007648D0
#define RWC_TEX_DEFAULT_DICT D_007648C8
#define RWC_TEX_LIST_DESC D_0088B3D0
#define RWC_TEXDICT_LIST_DESC D_0088B3A0
#define RWC_TEX_REGISTRY_ADDR D_0070B800
#define RWC_TEXDICT_REGISTRY_ADDR D_0070B820
#define RWC_TEX_RASTER_ENTRY D_00887348
/* The raster module (core-raster): its bookkeeping record (0x007648C0: the offset of its globals, 0x390, and its open count), the descriptor its free list is created in place at
 * (0x0088B370), the raster registry (0x0070B7E0: the device's extension of 0x5c bytes after the raster's own 0x34) and the device's standard functions (engine block): create
 * (0x00887338), destroy (0x0088733C), lock (0x00887364), unlock (0x00887368), lock palette (0x00887384), unlock palette (0x00887388), show (0x00887378). */
extern RwcModuleInfo D_007648C0;
extern RwUInt8 D_0088B370[];
extern RwUInt8 D_0070B7E0[];
extern RwInt32 (*D_00887338)(void *, void *, RwInt32);
extern RwInt32 (*D_0088733C)(void *, void *, RwInt32);
extern RwInt32 (*D_00887364)(void *, void *, RwInt32);
extern RwInt32 (*D_00887368)(void *, void *, RwInt32);
extern RwInt32 (*D_00887384)(void *, void *, RwInt32);
extern RwInt32 (*D_00887388)(void *, void *, RwInt32);
extern RwInt32 (*D_00887378)(void *, void *, RwInt32);
#define RWC_RASTER_MODULE D_007648C0
#define RWC_RASTER_LIST_DESC D_0088B370
#define RWC_RASTER_REGISTRY_ADDR D_0070B7E0
#define RWC_RASTER_CREATE_ENTRY D_00887338
#define RWC_RASTER_DESTROY_ENTRY D_0088733C
#define RWC_RASTER_LOCK_ENTRY D_00887364
#define RWC_RASTER_UNLOCK_ENTRY D_00887368
#define RWC_RASTER_LOCKPAL_ENTRY D_00887384
#define RWC_RASTER_UNLOCKPAL_ENTRY D_00887388
#define RWC_RASTER_SHOW_ENTRY D_00887378
/* A word the program sets (0x00763C78, 1 as loaded) before it reads frame lists. */
extern RwInt32 D_00763C78;
#define RWC_FRAMELIST_FLAG D_00763C78
#endif

#endif
