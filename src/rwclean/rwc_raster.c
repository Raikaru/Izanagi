/* SPDX-License-Identifier: MIT */
/* Izanagi RenderWare clean layer: rasters (docs/rw_clean.md, core-raster).
 *
 * A raster is a block of pixels (or a part of another raster's) with a width, height, depth and stride, a type and flags; the work on the pixels, the palette and the
 * display belongs to the device (the engine's table of standard functions: the sky driver's). This module keeps the raster free list and the bookkeeping the device does not do: the
 * fields every raster has before the device sees it (the device sets the rest: the type and the flags it keeps, the pixels, the stride, the format and the originals), the locked flags, a subraster's view of its parent, and the calls into the device. A raster is 0x34 bytes of its own; the
 * registry's plugins (the device's extension) follow. */
#define RWC_CORE 1
#include "rwc_frame.h"
#include <stddef.h>

typedef struct RwcPluginRegistry RwcPluginRegistry;
struct RwcPluginRegistry {
    RwInt32 sizeOfStruct;
    RwInt32 origSizeOfStruct;
    RwInt32 maxSizeOfStruct;
    RwInt32 staticAlloc;
    void *firstEntry;
    void *lastEntry;
};

typedef struct RwcRaster RwcRaster;
struct RwcRaster {
    RwcRaster *parent;
    RwUInt32 pixels;      /* guest addresses kept as numbers: a subraster's pixels are the parent's plus an offset, also from NULL */
    RwUInt32 palette;
    RwInt32 width;
    RwInt32 height;
    RwInt32 depth;
    RwInt32 stride;
    RwInt16 offsetX;
    RwInt16 offsetY;
    RwUInt8 type;
    RwUInt8 flags;
    RwUInt8 privateFlags;
    RwUInt8 format;
    RwUInt32 originalPixels;
    RwInt32 originalWidth;
    RwInt32 originalHeight;
    RwInt32 originalStride;
};

typedef struct RwcRect {
    RwInt32 x, y, w, h;
} RwcRect;

_Static_assert(sizeof(RwcRaster) == 0x34, "a raster is 0x34 bytes of its own");
_Static_assert(__builtin_offsetof(RwcRaster, offsetX) == 0x1c, "a raster's offsets are at 0x1c");
_Static_assert(__builtin_offsetof(RwcRaster, type) == 0x20, "a raster's type is at 0x20");
_Static_assert(__builtin_offsetof(RwcRaster, originalPixels) == 0x24, "a raster's original pixels are at 0x24");

/* The module's globals (the record's offset: 0x390 in the engine block): a pointer to the area cleared at the open, 0x28 bytes the module does not touch, 0x34 cleared at the open, and the free list. */
typedef struct RwcRasterGlobals {
    void *cleared_area;      /* the open points it at the area it clears (G+0x2c) */
    RwUInt8 untouched[0x28];
    RwUInt32 cleared[13];
    void *freeList;
} RwcRasterGlobals;

#define RWC_RASTER_GLOBALS RWC_MODULE_GLOBALS(RwcRasterGlobals, RWC_RASTER_MODULE)
#define RWC_RASTER_REGISTRY ((RwcPluginRegistry *)RWC_RASTER_REGISTRY_ADDR)
#define RWC_RASTER_LIST_HINT 0x00040407u
#define RWC_RASTER_ENTRY_HINT 0x00030407u
#define RWC_RASTER_PER_BLOCK 0x80
#define RWC_RASTER_OPEN_WORD 0x8000u      /* (a word of the cleared area the open then sets: the program's own value) */
#define RWC_RASTER_TYPEMASK 0x0f
#define RWC_RASTER_DONTALLOCATE 0x80

/* The device's standard functions take (output, input, number). */
#define RWC_DEVICE(slot) (slot)

typedef void *(*RwcPluginFn)();      /* a plugin's callback, passed through as it comes */

void *RwFreeListCreateAndPreallocateSpace(RwInt32 entrySize, RwInt32 entriesPerBlock, RwInt32 alignment, RwInt32 numBlocksToPreallocate,
                                          void *inPlaceSpaceForFreeListStruct, RwUInt32 hint);
RwBool RwFreeListDestroy(void *freeList);
RwcPluginRegistry *_rwPluginRegistryInitObject(RwcPluginRegistry *reg, void *object);
RwcPluginRegistry *_rwPluginRegistryDeInitObject(RwcPluginRegistry *reg, void *object);
RwInt32 _rwPluginRegistryAddPlugin(RwcPluginRegistry *reg, RwInt32 size, RwUInt32 pluginID, RwcPluginFn constructCB, RwcPluginFn destructCB, RwcPluginFn copyCB);
void _rwResourcesPurge(void);
void *memset(void *dst, int c, size_t n);

// FUN_003EC590
RwcRaster *RwRasterCreate(RwInt32 width, RwInt32 height, RwInt32 depth, RwInt32 flags)
{
    RwcRasterGlobals *g = RWC_RASTER_GLOBALS;
    RwcRaster *raster = (RwcRaster *)RWC_ALLOC_FREELIST_ALLOC(g->freeList, RWC_RASTER_ENTRY_HINT);

    if (!raster)
        return 0;
    raster->parent = raster;
    raster->pixels = 0;
    raster->palette = 0;
    raster->width = width;
    raster->height = height;
    raster->depth = depth;
    raster->offsetX = 0;
    raster->offsetY = 0;
    raster->flags = 0;
    raster->privateFlags = 0;
    if (!RWC_DEVICE(RWC_RASTER_CREATE_ENTRY)(0, raster, flags)) {
        ((RwcFreeListFreeFn)RWC_ALLOC_FREELIST_FREE)(g->freeList, raster);
        return 0;
    }
    _rwPluginRegistryInitObject(RWC_RASTER_REGISTRY, raster);
    return raster;
}

// FUN_003EC330
RwInt32 RwRasterDestroy(RwcRaster *raster)
{
    RwcRasterGlobals *g = RWC_RASTER_GLOBALS;

    _rwPluginRegistryDeInitObject(RWC_RASTER_REGISTRY, raster);
    RWC_DEVICE(RWC_RASTER_DESTROY_ENTRY)(0, raster, 0);
    ((RwcFreeListFreeFn)RWC_ALLOC_FREELIST_FREE)(g->freeList, raster);
    return 1;
}

/* A part of another raster (the subraster was created with the do-not-allocate flag, or this refuses): the raster's root as parent, its pixels the root's moved by the corner's offset in the raster. */
// FUN_003EC4F0
RwcRaster *RwRasterSubRaster(RwcRaster *sub, RwcRaster *raster, RwcRect *rect)
{
    RwcRaster *root;

    if (!(sub->flags & RWC_RASTER_DONTALLOCATE))
        return 0;
    root = raster->parent;
    sub->parent = root;
    sub->pixels = root->pixels + (RwUInt32)((raster->offsetY + rect->y) * root->stride + ((raster->offsetX + rect->x) * root->depth) / 8);
    sub->palette = 0;
    sub->width = rect->w;
    sub->height = rect->h;
    sub->depth = raster->depth;
    sub->stride = raster->stride;
    sub->offsetX = (RwInt16)(raster->offsetX + rect->x);
    sub->offsetY = (RwInt16)(raster->offsetY + rect->y);
    sub->type = raster->type;
    sub->format = raster->format;
    sub->originalPixels = sub->pixels;
    sub->originalWidth = rect->w;
    sub->originalHeight = rect->h;
    sub->originalStride = raster->stride;
    return sub;
}

/* The pixels of a level, locked by the device for reading and/or writing (NULL when it refuses; the device keeps the locked flags in the raster's private flags). */
// FUN_003EC6A0
RwUInt8 *RwRasterLock(RwcRaster *raster, RwUInt8 level, RwInt32 mode)
{
    RwUInt8 *pixels = 0;

    if (!RWC_DEVICE(RWC_RASTER_LOCK_ENTRY)(&pixels, raster, (RwInt32)level << 8 | mode))
        return 0;
    return pixels;
}

// FUN_003EC2A0
RwcRaster *RwRasterUnlock(RwcRaster *raster)
{
    RWC_DEVICE(RWC_RASTER_UNLOCK_ENTRY)(0, raster, 0);
    return raster;
}

// FUN_003EC3D0
RwUInt8 *RwRasterLockPalette(RwcRaster *raster, RwInt32 mode)
{
    RwUInt8 *palette = 0;

    if (!RWC_DEVICE(RWC_RASTER_LOCKPAL_ENTRY)(&palette, raster, mode))
        return 0;
    return palette;
}

// FUN_003EC2E0
RwcRaster *RwRasterUnlockPalette(RwcRaster *raster)
{
    RWC_DEVICE(RWC_RASTER_UNLOCKPAL_ENTRY)(0, raster, 0);
    return raster;
}

// FUN_003EC420
RwInt32 RwRasterGetNumLevels(RwcRaster *raster)
{
    (void)raster;
    return 1;
}

/* The raster on the display: the resource arena is purged first, then the device shows it (its show takes the raster, the device word and the flags). */
// FUN_003EC480
RwcRaster *RwRasterShowRaster(RwcRaster *raster, void *device, RwInt32 flags)
{
    _rwResourcesPurge();
    if (!RWC_DEVICE(RWC_RASTER_SHOW_ENTRY)(raster, device, flags))
        return 0;
    return raster;
}

// FUN_003EC3A0
RwInt32 rwcRasterRegisterPlugin(RwInt32 size, RwUInt32 pluginID, void *constructCB, void *destructCB, void *copyCB)
{
    return _rwPluginRegistryAddPlugin(RWC_RASTER_REGISTRY, size, pluginID, (RwcPluginFn)constructCB, (RwcPluginFn)destructCB, (RwcPluginFn)copyCB);
}

// FUN_003EC760
void *_rwRasterOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    RwcRasterGlobals *g;

    (void)size;
    RWC_RASTER_MODULE.globalsOffset = offset;
    g = RWC_RASTER_GLOBALS;
    memset(g->cleared, 0, sizeof g->cleared);
    g->cleared[8] = RWC_RASTER_OPEN_WORD;
    g->cleared_area = g->cleared;
    g->freeList = RwFreeListCreateAndPreallocateSpace(RWC_RASTER_REGISTRY->sizeOfStruct, RWC_RASTER_PER_BLOCK, 4, 1, RWC_RASTER_LIST_DESC, RWC_RASTER_LIST_HINT);
    if (!g->freeList)
        return 0;
    RWC_RASTER_MODULE.numInstances++;
    return instance;
}

// FUN_003EC6F0
void *_rwRasterClose(void *instance, RwInt32 offset, RwInt32 size)
{
    RwcRasterGlobals *g = RWC_RASTER_GLOBALS;

    (void)offset;
    (void)size;
    RwFreeListDestroy(g->freeList);
    g->freeList = 0;
    RWC_RASTER_MODULE.numInstances--;
    return instance;
}
