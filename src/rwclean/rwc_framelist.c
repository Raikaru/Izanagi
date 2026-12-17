/* SPDX-License-Identifier: MIT */
/* Izanagi RenderWare clean layer: the frame list, the order in which a hierarchy of frames goes into a stream (docs/rw_clean.md, core-frame).
 *
 * A frame list is two words: an array of frame pointers and its length. The array is filled from a root, parents before children, so that a stream entry can name
 * its parent by an index that is always smaller than its own. The stream form is a frame-list chunk (type 0x0e) that holds a struct chunk (the number of frames,
 * then 56 bytes per frame: the modelling matrix's twelve reals, the parent's index or -1 and the matrix flags) followed by one extension chunk per frame, written
 * by the plugin registry. */
#define RWC_CORE 1
#include "rwc_frame.h"
#include <stddef.h>

typedef struct RwcFrameList {
    RwcFrame **frames;
    RwInt32 numFrames;
} RwcFrameList;

typedef struct RwcPluginRegistry RwcPluginRegistry;
typedef void *(*RwcPluginFn)();      /* a plugin's callback, passed through as it comes */

_Static_assert(sizeof(RwcFrameList) == 8, "a frame list is two words");

#define RWC_FRAMELIST_ARRAY_HINT 0x0004000Eu
#define RWC_FRAMELIST_READ_HINT 0x0003000Eu
#define RWC_ID_STRUCT 1
#define RWC_ID_FRAMELIST 0x0e
#define RWC_ID_EXTENSION 3
#define RWC_ENTRY_BYTES 56
#define RWC_CHUNK_HEADER 12
#define RWC_STREAM_VERSION 0x37002u
#define RWC_STREAM_BUILD 0x37u
/* A stream's matrix is orthonormal (flags 3) when its axes are unit length and perpendicular within 0.01 and its determinant is at least 0.99. */
#define RWC_ROW_TOLERANCE 0.01f
#define RWC_DET_MIN 0.99f

#define RWC_FRAME_REGISTRY ((RwcPluginRegistry *)RWC_FRAME_REGISTRY_ADDR)

RwcFrame *RwFrameCreate(void);
RwcFrame *RwFrameAddChild(RwcFrame *parent, RwcFrame *child);
RwcFrame *RwFrameUpdateObjects(RwcFrame *frame);
RwBool RwFrameDestroyHierarchy(RwcFrame *frame);
RwInt32 RwFrameCount(RwcFrame *frame);
RwBool RwStreamFindChunk(void *stream, RwUInt32 type, RwUInt32 *length, RwUInt32 *version);
RwUInt32 RwStreamRead(void *stream, void *buffer, RwUInt32 length);
void *RwStreamWrite(void *stream, const void *buffer, RwUInt32 length);
void *_rwStreamWriteVersionedChunkHeader(void *stream, RwUInt32 type, RwUInt32 size, RwUInt32 version, RwUInt32 build);
RwInt32 _rwPluginRegistryGetSize(RwcPluginRegistry *reg, const void *object);
RwcPluginRegistry *_rwPluginRegistryReadDataChunks(RwcPluginRegistry *reg, void *stream, void *object);
RwcPluginRegistry *_rwPluginRegistryWriteDataChunks(RwcPluginRegistry *reg, void *stream, const void *object);
RwReal _rwMatrixDeterminant(const RwMatrix *m);
RwReal _rwMatrixOrthogonalError(const RwMatrix *m);
RwReal _rwMatrixNormalError(const RwMatrix *m);
void *memcpy(void *dst, const void *src, size_t count);

/* One entry of a frame-list struct chunk. */
typedef struct RwcFrameEntry {
    RwV3d right, up, at, pos;
    RwInt32 parent;
    RwUInt32 flags;
} RwcFrameEntry;

_Static_assert(sizeof(RwcFrameEntry) == RWC_ENTRY_BYTES, "a stream frame entry is 56 bytes");

/* The word the program sets before it reads frame lists (its value is the program's own: nothing in the frame list's code reads it). */
// FUN_003E5510
void rwcFrameListSetFlag(RwInt32 value)
{
    RWC_FRAMELIST_FLAG = value;
}

/* A plugin's stream callbacks for frames (the registry's AddPluginStream on the frame plugin registry): the extension chunk of every frame is read, written and sized by them. */
RwInt32 _rwPluginRegistryAddPluginStream(RwcPluginRegistry *reg, RwUInt32 pluginID, RwcPluginFn readCB, RwcPluginFn writeCB, RwcPluginFn getSizeCB);

/* The registry's AddPlugin on the frame registry: a frame plugin's registration (the engine's open word refuses it once the engine is open). */
RwInt32 _rwPluginRegistryAddPlugin(RwcPluginRegistry *reg, RwInt32 size, RwUInt32 pluginID, RwcPluginFn constructCB, RwcPluginFn destructCB, RwcPluginFn copyCB);

// FUN_003E9EB0
RwInt32 RwFrameRegisterPlugin(RwInt32 size, RwUInt32 pluginID, void *constructCB, void *destructCB, void *copyCB)
{
    return _rwPluginRegistryAddPlugin(RWC_FRAME_REGISTRY, size, pluginID, (RwcPluginFn)constructCB, (RwcPluginFn)destructCB, (RwcPluginFn)copyCB);
}

// FUN_003E5520
RwInt32 rwcFrameRegisterPluginStream(RwUInt32 pluginID, void *readCB, void *writeCB, void *getSizeCB)
{
    return _rwPluginRegistryAddPluginStream(RWC_FRAME_REGISTRY, pluginID, (RwcPluginFn)readCB, (RwcPluginFn)writeCB, (RwcPluginFn)getSizeCB);
}

/* Appends the children of `frame` to the list and then walks into them, last child first: a frame's children are always listed right after their parent's. */
static void rwcFrameListFill(RwcFrameList *list, RwInt32 *n, RwcFrame *frame)
{
    RwInt32 first = *n, i;
    RwcFrame *c;

    for (c = frame->child; c; c = c->next)
        list->frames[(*n)++] = c;
    for (i = *n - 1; i >= first; i--)
        rwcFrameListFill(list, n, list->frames[i]);
}

// FUN_003E5830
RwcFrameList *_rwFrameListInitialize(RwcFrameList *frameList, RwcFrame *frame)
{
    RwInt32 n = RwFrameCount(frame), filled = 0;

    frameList->frames = (RwcFrame **)RWC_ALLOC_MALLOC((RwUInt32)n * 4u, RWC_FRAMELIST_ARRAY_HINT);
    if (!frameList->frames)
        return 0;
    frameList->numFrames = n;
    frameList->frames[filled++] = frame;
    rwcFrameListFill(frameList, &filled, frame);
    return frameList;
}

// FUN_003E5990
RwInt32 _rwFrameListFindFrame(const RwcFrameList *frameList, const RwcFrame *frame)
{
    RwInt32 i;

    if (!frame)
        return 0;
    for (i = 0; i < frameList->numFrames; i++)
        if (frameList->frames[i] == frame)
            return i;
    return 0;
}

// FUN_003E59E0
RwcFrameList *_rwFrameListDeinitialize(RwcFrameList *frameList)
{
    if (frameList->numFrames)      /* an array of no frames is not given back */
        RWC_ALLOC_FREE(frameList->frames);
    return frameList;
}

/* The size of the frame list's chunk contents (the struct chunk with its header and the extension chunks, not the frame-list header itself). */
// FUN_003E5A30
RwUInt32 _rwFrameListStreamGetSize(const RwcFrameList *frameList)
{
    RwUInt32 size = (RwUInt32)(RWC_CHUNK_HEADER + 4 + RWC_ENTRY_BYTES * frameList->numFrames);
    RwInt32 i;

    for (i = 0; i < frameList->numFrames; i++)
        size += (RwUInt32)(_rwPluginRegistryGetSize(RWC_FRAME_REGISTRY, frameList->frames[i]) + RWC_CHUNK_HEADER);
    return size;
}

// FUN_003E5AE0
RwcFrameList *_rwFrameListStreamWrite(const RwcFrameList *frameList, void *stream)
{
    RwUInt32 size = _rwFrameListStreamGetSize(frameList);
    RwInt32 i, j, count = frameList->numFrames;      /* (the count goes out from a local, as the entries do) */
    RwcFrameEntry entry;

    if (!_rwStreamWriteVersionedChunkHeader(stream, RWC_ID_FRAMELIST, size, RWC_STREAM_VERSION, RWC_STREAM_BUILD))
        return 0;
    if (!_rwStreamWriteVersionedChunkHeader(stream, RWC_ID_STRUCT, (RwUInt32)(4 + RWC_ENTRY_BYTES * frameList->numFrames), RWC_STREAM_VERSION, RWC_STREAM_BUILD))
        return 0;
    if (!RwStreamWrite(stream, &count, 4))
        return 0;
    for (i = 0; i < frameList->numFrames; i++) {
        const RwcFrame *f = frameList->frames[i];

        entry.right = f->modelling.right;
        entry.up = f->modelling.up;
        entry.at = f->modelling.at;
        entry.pos = f->modelling.pos;
        entry.parent = -1;
        for (j = 0; j < frameList->numFrames; j++)
            if (frameList->frames[j] == f->object.parent) {
                entry.parent = j;
                break;
            }
        entry.flags = f->modelling.flags;
        if (!RwStreamWrite(stream, &entry, RWC_ENTRY_BYTES))
            return 0;
    }
    for (i = 0; i < frameList->numFrames; i++)
        if (!_rwPluginRegistryWriteDataChunks(RWC_FRAME_REGISTRY, stream, frameList->frames[i]))
            return 0;
    return (RwcFrameList *)frameList;
}

// FUN_003E5DF0
RwcFrameList *_rwFrameListStreamRead(void *stream, RwcFrameList *frameList)
{
    RwUInt32 length, version;
    RwInt32 numFrames, i;
    RwcFrameEntry entry;

    if (!RwStreamFindChunk(stream, RWC_ID_STRUCT, &length, &version))
        return 0;
    if (RwStreamRead(stream, &numFrames, 4) != 4)
        return 0;
    frameList->numFrames = numFrames;
    frameList->frames = (RwcFrame **)RWC_ALLOC_MALLOC((RwUInt32)numFrames * 4u, RWC_FRAMELIST_READ_HINT);
    if (!frameList->frames)
        return 0;
    for (i = 0; i < numFrames; i++) {
        RwcFrame *frame;
        RwMatrix *m;

        if (RwStreamRead(stream, &entry, RWC_ENTRY_BYTES) != RWC_ENTRY_BYTES) {      /* a short entry: the array goes back, the frames made so far stay */
            RWC_ALLOC_FREE(frameList->frames);
            return 0;
        }
        frame = RwFrameCreate();
        frameList->frames[i] = frame;
        if (!frame) {
            RWC_ALLOC_FREE(frameList->frames);
            return 0;
        }
        m = &frame->modelling;
        m->right = entry.right;
        m->up = entry.up;
        m->at = entry.at;
        m->pos = entry.pos;
        if (_rwMatrixNormalError(m) < RWC_ROW_TOLERANCE && _rwMatrixOrthogonalError(m) < RWC_ROW_TOLERANCE && _rwMatrixDeterminant(m) >= RWC_DET_MIN)
            m->flags = RWC_MATRIX_ORTHONORMAL;
        else
            m->flags = 0;
        if (entry.parent >= 0)
            RwFrameAddChild(frameList->frames[entry.parent], frame);
    }
    for (i = 0; i < numFrames; i++) {
        RwcFrame *frame = frameList->frames[i];

        if (!_rwPluginRegistryReadDataChunks(RWC_FRAME_REGISTRY, stream, frame)) {      /* the first frame's hierarchy and the array are given back (another tree of the list stays) */
            RwFrameDestroyHierarchy(frameList->frames[0]);
            RWC_ALLOC_FREE(frameList->frames);
            return 0;
        }
        if (frame->root == frame)
            RwFrameUpdateObjects(frame);
    }
    return frameList;
}
