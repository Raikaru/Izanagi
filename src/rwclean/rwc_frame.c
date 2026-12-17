/* SPDX-License-Identifier: MIT */
/* Izanagi RenderWare clean layer: frames, their synchronisation and the object-has-frame link (docs/rw_clean.md, core-frame).
 *
 * Frames come from a free list of the frame module (the entry size is the frame plugin registry's size). A hierarchy is a tree: a frame knows its
 * parent, its first child and its next sibling, and every frame of a tree points to the root. Changing a frame (its matrix, its place in the tree, the objects on
 * it) only marks it: the frame gets the subtree flags, the root the hierarchy flags and the root joins the engine's list of dirty frames. A sync then walks the
 * hierarchy: where a flag asks for it a frame's LTM becomes its modelling matrix times its parent's LTM and its objects are told (their sync callbacks). */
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

typedef struct RwcFrameGlobals {
    void *freeList;
} RwcFrameGlobals;

#define RWC_FRAME_GLOBALS RWC_MODULE_GLOBALS(RwcFrameGlobals, RWC_FRAME_MODULE)
#define RWC_FRAME_REGISTRY ((RwcPluginRegistry *)RWC_FRAME_REGISTRY_ADDR)
#define RWC_FRAME_DIRTY ((RwcLink *)RWC_FRAME_DIRTY_ADDR)
#define RWC_FRAME_HINT 0x0004000Eu          /* the list's blocks */
#define RWC_FRAME_ENTRY_HINT 0x0003000Eu    /* one frame */
#define RWC_FRAME_PER_BLOCK 50
#define RWC_FRAME_ALIGN 16

void *RwFreeListCreateAndPreallocateSpace(RwInt32 entrySize, RwInt32 entriesPerBlock, RwInt32 alignment, RwInt32 numBlocksToPreallocate,
                                          void *inPlaceSpaceForFreeListStruct, RwUInt32 hint);
RwBool RwFreeListDestroy(void *freeList);
RwcPluginRegistry *_rwPluginRegistryInitObject(RwcPluginRegistry *reg, void *object);
RwcPluginRegistry *_rwPluginRegistryDeInitObject(RwcPluginRegistry *reg, void *object);
RwcPluginRegistry *_rwPluginRegistryCopyObject(RwcPluginRegistry *reg, void *dst, const void *src);
RwMatrix *RwMatrixTranslate(RwMatrix *m, const RwV3d *t, RwInt32 combine);
RwMatrix *RwMatrixTransform(RwMatrix *m, const RwMatrix *t, RwInt32 combine);
RwMatrix *RwMatrixRotate(RwMatrix *m, const RwV3d *axis, RwReal angle, RwInt32 combine);
RwMatrix *RwMatrixMultiply(RwMatrix *dst, const RwMatrix *a, const RwMatrix *b);

/* A whole matrix, padding words included, word by word (volatile: a loop of this kind would otherwise become a call of memcpy, which the program's code does not make here). */
static void rwcMatrixCopy(RwMatrix *dst, const RwMatrix *src)
{
    volatile RwUInt32 *d = (volatile RwUInt32 *)dst;
    const volatile RwUInt32 *s = (const volatile RwUInt32 *)src;
    int i;

    for (i = 0; i < 16; i++)
        d[i] = s[i];
}

static void rwcLinkInit(RwcLink *l)
{
    l->next = l;
    l->prev = l;
}

static void rwcLinkAddHead(RwcLink *head, RwcLink *l)
{
    l->next = head->next;
    l->prev = head;
    head->next->prev = l;
    head->next = l;
}

static void rwcLinkRemove(RwcLink *l)
{
    l->prev->next = l->next;
    l->next->prev = l->prev;
}

/* The module: the frame free list, and the engine's list of dirty roots. */
// FUN_003E8DC0
void *rwcFrameModuleOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    RwcFrameGlobals *g;

    (void)size;
    RWC_FRAME_MODULE.globalsOffset = offset;
    g = RWC_FRAME_GLOBALS;
    g->freeList = RwFreeListCreateAndPreallocateSpace(RWC_FRAME_REGISTRY->sizeOfStruct, RWC_FRAME_PER_BLOCK, RWC_FRAME_ALIGN, 1, RWC_FRAME_LIST_DESC, RWC_FRAME_HINT);
    if (!g->freeList)
        return 0;
    rwcLinkInit(RWC_FRAME_DIRTY);
    RWC_FRAME_MODULE.numInstances++;
    return instance;
}

// FUN_003E8E60
void *rwcFrameModuleClose(void *instance, RwInt32 offset, RwInt32 size)
{
    RwcFrameGlobals *g = RWC_FRAME_GLOBALS;

    (void)offset;
    (void)size;
    RwFreeListDestroy(g->freeList);
    g->freeList = 0;
    RWC_FRAME_MODULE.numInstances--;
    return instance;
}

/* A frame set up: no flags or owner, the identity matrices (their padding words are left as they were), an empty object list and no relatives (it is its own root). */
static void rwcMatrixIdentity(RwMatrix *m)
{
    m->right.x = 1.0f; m->right.y = 0.0f; m->right.z = 0.0f;
    m->flags = RWC_MATRIX_IDENTITY | RWC_MATRIX_ORTHONORMAL;
    m->up.x = 0.0f; m->up.y = 1.0f; m->up.z = 0.0f;
    m->at.x = 0.0f; m->at.y = 0.0f; m->at.z = 1.0f;
    m->pos.x = 0.0f; m->pos.y = 0.0f; m->pos.z = 0.0f;
}

// FUN_003E9250
RwcPluginRegistry *rwFrameInit(RwcFrame *frame)
{
    *(RwUInt32 *)&frame->object = 0;
    frame->object.parent = 0;
    rwcMatrixIdentity(&frame->modelling);
    rwcMatrixIdentity(&frame->ltm);
    rwcLinkInit(&frame->objectList);
    frame->child = 0;
    frame->next = 0;
    frame->root = frame;
    return _rwPluginRegistryInitObject(RWC_FRAME_REGISTRY, frame);
}

// FUN_003E9320
RwcFrame *RwFrameCreate(void)
{
    RwcFrame *frame = (RwcFrame *)RWC_ALLOC_FREELIST_ALLOC(RWC_FRAME_GLOBALS->freeList, RWC_FRAME_ENTRY_HINT);

    if (!frame)
        return 0;
    rwFrameInit(frame);
    return frame;
}

/* The root of a tree gives the whole tree's frames its address. */
// FUN_003E8ED0
void rwSetHierarchyRoot(RwcFrame *frame, RwcFrame *root)
{
    RwcFrame *c;

    frame->root = root;
    for (c = frame->child; c; c = c->next)
        rwSetHierarchyRoot(c, root);
}

/* Marks a frame as changed: its subtree needs both syncs, its root's hierarchy does, and the root is on the dirty list. */
static void rwcFrameMark(RwcFrame *frame)
{
    RwcFrame *root = frame->root;
    RwUInt32 before = root->object.privateFlags;

    frame->object.privateFlags |= RWC_FRAME_SUB_LTM | RWC_FRAME_SUB_OBJ;
    root->object.privateFlags |= RWC_FRAME_HIER_LTM | RWC_FRAME_HIER_OBJ;
    if (!(before & (RWC_FRAME_HIER_LTM | RWC_FRAME_HIER_OBJ)))
        rwcLinkAddHead(RWC_FRAME_DIRTY, &root->inDirtyList);
}

// FUN_003E9680
RwcFrame *RwFrameUpdateObjects(RwcFrame *frame)
{
    rwcFrameMark(frame);
    return frame;
}

// FUN_003E9750
RwcFrame *rwcFrameGetRoot(RwcFrame *frame)
{
    return frame->root;
}

/* Takes a frame out of its parent's child list; it becomes the root of its own subtree, and changed. */
// FUN_003E99A0
RwcFrame *RwFrameRemoveChild(RwcFrame *child)
{
    RwcFrame *parent = (RwcFrame *)child->object.parent;
    RwcFrame *c;

    if (parent->child == child) {
        parent->child = child->next;
    } else {
        for (c = parent->child; c->next != child; c = c->next)
            ;
        c->next = child->next;
    }
    child->object.parent = 0;
    child->next = 0;
    rwSetHierarchyRoot(child, child);
    rwcFrameMark(child);
    return child;
}

// FUN_003E9760
RwcFrame *RwFrameAddChildNoUpdate(RwcFrame *parent, RwcFrame *child)
{
    if (child->object.parent)
        RwFrameRemoveChild(child);
    child->next = parent->child;
    parent->child = child;
    child->object.parent = parent;
    rwSetHierarchyRoot(child, parent->root);
    return parent;
}

// FUN_003E9830
RwcFrame *RwFrameAddChild(RwcFrame *parent, RwcFrame *child)
{
    RwFrameAddChildNoUpdate(parent, child);
    if (child->object.privateFlags & (RWC_FRAME_HIER_LTM | RWC_FRAME_HIER_OBJ)) {      /* it is no root any more: it leaves the dirty list, its tree's new root covers it */
        rwcLinkRemove(&child->inDirtyList);
        child->object.privateFlags &= (RwUInt8)~(RWC_FRAME_HIER_LTM | RWC_FRAME_HIER_OBJ);
    }
    rwcFrameMark(child);
    return parent;
}

// FUN_003E9390
RwBool RwFrameDestroy(RwcFrame *frame)
{
    RwcFrame *c;

    if (frame->object.parent)
        RwFrameRemoveChild(frame);
    for (c = frame->child; c; c = c->next)      /* its children keep the root they had (the frame's own address) but lose their parent */
        c->object.parent = 0;
    if (frame->object.privateFlags & (RWC_FRAME_HIER_LTM | RWC_FRAME_HIER_OBJ))
        rwcLinkRemove(&frame->inDirtyList);
    _rwPluginRegistryDeInitObject(RWC_FRAME_REGISTRY, frame);      /* the plugins' destructors, last registered first */
    ((RwcFreeListFreeFn)RWC_ALLOC_FREELIST_FREE)(RWC_FRAME_GLOBALS->freeList, frame);
    return RWC_TRUE;
}

/* A frame and everything below it given back: the children first, each told to its plugins' destructors and taken off the dirty list when it is on it; nothing else is unlinked (neither the parent's child list nor an object list). */
static void rwcFrameFree(RwcFrame *frame)
{
    if (frame->object.privateFlags & (RWC_FRAME_HIER_LTM | RWC_FRAME_HIER_OBJ))      /* a frame on the dirty list leaves it */
        rwcLinkRemove(&frame->inDirtyList);
    _rwPluginRegistryDeInitObject(RWC_FRAME_REGISTRY, frame);
    ((RwcFreeListFreeFn)RWC_ALLOC_FREELIST_FREE)(RWC_FRAME_GLOBALS->freeList, frame);
}

// FUN_003E9460
void rwFrameDestroyRecurse(RwcFrame *frame)
{
    RwcFrame *c = frame->child, *next;

    for (; c; c = next) {
        next = c->next;
        rwFrameDestroyRecurse(c);
    }
    rwcFrameFree(frame);
}

// FUN_003E95C0
RwBool RwFrameDestroyHierarchy(RwcFrame *frame)
{
    rwFrameDestroyRecurse(frame);
    return RWC_TRUE;
}

// FUN_003E9DF0
RwcFrame *RwFrameSetIdentity(RwcFrame *frame)
{
    RwMatrix *m = &frame->modelling;

    m->right.x = 1.0f; m->right.y = 0.0f; m->right.z = 0.0f;
    m->up.x = 0.0f; m->up.y = 1.0f; m->up.z = 0.0f;
    m->at.x = 0.0f; m->at.y = 0.0f; m->at.z = 1.0f;
    m->pos.x = 0.0f; m->pos.y = 0.0f; m->pos.z = 0.0f;
    m->flags |= RWC_MATRIX_IDENTITY | RWC_MATRIX_ORTHONORMAL;
    rwcFrameMark(frame);
    return frame;
}

/* Cloning a hierarchy: every frame is copied (its first word, whatever it holds, and its modelling matrix whole; its LTM is not), the copies are joined as the originals are, and each original's root word is borrowed to point at its copy
 * until the program purges the links. */
// FUN_003E8F80
RwcFrame *rwFrameCloneRecurse(RwcFrame *frame, RwcFrame *cloneParent)
{
    RwcFrame *clone = (RwcFrame *)RWC_ALLOC_FREELIST_ALLOC(RWC_FRAME_GLOBALS->freeList, RWC_FRAME_ENTRY_HINT);
    RwcFrame *c;

    if (!clone)
        return 0;
    *(RwUInt32 *)&clone->object = *(RwUInt32 *)&frame->object;      /* type, flags and private flags are the original's */
    clone->object.parent = 0;
    rwcMatrixCopy(&clone->modelling, &frame->modelling);
    rwcLinkInit(&clone->objectList);
    clone->child = 0;
    clone->next = 0;
    clone->root = clone;
    frame->root = clone;
    if (cloneParent)
        RwFrameAddChildNoUpdate(cloneParent, clone);
    for (c = frame->child; c; c = c->next)
        rwFrameCloneRecurse(c, clone);
    _rwPluginRegistryInitObject(RWC_FRAME_REGISTRY, clone);      /* the plugins' constructors and copies come after the children's (the deepest copy is finished first) */
    _rwPluginRegistryCopyObject(RWC_FRAME_REGISTRY, clone, frame);
    return clone;
}

// FUN_003E90F0
RwcFrame *_rwFrameCloneAndLinkClones(RwcFrame *root)
{
    RwcFrame *clone = rwFrameCloneRecurse(root, 0);

    if (clone) {      /* the clone's root is a dirty root whatever flags it copied: it is always put on the list */
        clone->object.privateFlags |= RWC_FRAME_HIER_LTM | RWC_FRAME_HIER_OBJ | RWC_FRAME_SUB_LTM | RWC_FRAME_SUB_OBJ;
        rwcLinkAddHead(RWC_FRAME_DIRTY, &clone->inDirtyList);
    }
    return clone;
}

// FUN_003E9140
RwcFrame *_rwFramePurgeClone(RwcFrame *root)
{
    root->root = root;
    rwSetHierarchyRoot(root, root);
    return root;
}

/* The root's hierarchy flags: what is asked of a sync of the frame's tree (non-zero when the frame's LTM or objects are out of date). */
// FUN_003E9240
RwInt32 RwFrameDirty(const RwcFrame *frame)
{
    return frame->root->object.privateFlags & (RWC_FRAME_HIER_LTM | RWC_FRAME_HIER_OBJ);
}

// FUN_003E9AF0
RwcFrame *RwFrameForAllChildren(RwcFrame *frame, RwcFrame *(*callback)(RwcFrame *, void *), void *data)
{
    RwcFrame *c;

    for (c = frame->child; c; c = c->next)
        if (!callback(c, data))
            break;
    return frame;
}

// FUN_003E9B60
RwInt32 RwFrameCount(RwcFrame *frame)
{
    RwInt32 n = 1;
    RwcFrame *c;

    for (c = frame->child; c; c = c->next)
        n += RwFrameCount(c);
    return n;
}

// FUN_003E9C10
RwcFrame *RwFrameTranslate(RwcFrame *frame, const RwV3d *translation, RwInt32 combine)
{
    RwMatrixTranslate(&frame->modelling, translation, combine);
    rwcFrameMark(frame);
    return frame;
}

// FUN_003E9CB0
RwcFrame *rwcFrameTransform(RwcFrame *frame, const RwMatrix *matrix, RwInt32 combine)
{
    RwMatrixTransform(&frame->modelling, matrix, combine);
    rwcFrameMark(frame);
    return frame;
}

// FUN_003E9D50
RwcFrame *rwcFrameRotate(RwcFrame *frame, const RwV3d *axis, RwReal angle, RwInt32 combine)
{
    RwMatrixRotate(&frame->modelling, axis, angle, combine);
    rwcFrameMark(frame);
    return frame;
}

/* Synchronisation. A walk carries the subtree flags (bits 4 and 8) of the frame's ancestors down; a frame's LTM is brought up to date when its own or an inherited flag asks for it, and the bit
 * served is cleared. Every walk that includes objects tells the objects of every frame it visits (not only of the changed ones). There are three walks: the LTMs and the objects (the usual one),
 * the LTMs only (a read of an LTM) and the objects only (a root whose hierarchy has no LTM to bring up to date). */
static void rwcSyncObjects(RwcFrame *frame)
{
    RwcLink *l;

    for (l = frame->objectList.next; l != &frame->objectList; l = l->next) {
        RwcObjectHasFrame *o = (RwcObjectHasFrame *)((RwUInt8 *)l - offsetof(RwcObjectHasFrame, lFrame));

        o->sync(o);
    }
}

static void rwcSyncLtm(RwcFrame *frame)
{
    RwMatrixMultiply(&frame->ltm, &frame->modelling, &((RwcFrame *)frame->object.parent)->ltm);
}

// FUN_003ED450
void FrameSyncHierarchyRecurse(RwcFrame *frame, RwUInt32 inherited)
{
    RwcFrame *c;
    RwUInt32 f = inherited | frame->object.privateFlags;

    if (f & RWC_FRAME_SUB_LTM)
        rwcSyncLtm(frame);
    rwcSyncObjects(frame);
    frame->object.privateFlags &= (RwUInt8)~(RWC_FRAME_SUB_LTM | RWC_FRAME_SUB_OBJ);
    for (c = frame->child; c; c = c->next)
        FrameSyncHierarchyRecurse(c, f);
}

// FUN_003ED540
void FrameSyncHierarchyRecurseNoLTM(RwcFrame *frame, RwUInt32 inherited)
{
    RwcFrame *c;
    RwUInt32 f = inherited | frame->object.privateFlags;

    rwcSyncObjects(frame);
    frame->object.privateFlags &= (RwUInt8)~RWC_FRAME_SUB_OBJ;
    for (c = frame->child; c; c = c->next)
        FrameSyncHierarchyRecurseNoLTM(c, f);
}

// FUN_003ED850
void rwFrameSyncLtmRecurse(RwcFrame *frame, RwUInt32 inherited)
{
    RwcFrame *c;
    RwUInt32 f = inherited | frame->object.privateFlags;

    if (f & RWC_FRAME_SUB_LTM)
        rwcSyncLtm(frame);
    frame->object.privateFlags &= (RwUInt8)~RWC_FRAME_SUB_LTM;
    for (c = frame->child; c; c = c->next)
        rwFrameSyncLtmRecurse(c, f);
}

/* A root's whole sync (the dirty list's): the LTMs and objects when its hierarchy has LTMs to update, else only the objects; every flag of the root is cleared. */
// FUN_003ED650
void FrameSyncHierarchy(RwcFrame *root)
{
    RwcFrame *c;
    RwUInt32 f = root->object.privateFlags;

    if (f & RWC_FRAME_HIER_LTM) {
        if (f & RWC_FRAME_SUB_LTM)
            rwcMatrixCopy(&root->ltm, &root->modelling);
        rwcSyncObjects(root);
        for (c = root->child; c; c = c->next)
            FrameSyncHierarchyRecurse(c, f);
    } else {
        rwcSyncObjects(root);
        for (c = root->child; c; c = c->next)
            FrameSyncHierarchyRecurseNoLTM(c, f);
    }
    root->object.privateFlags = 0;
}

/* The LTMs of a root's hierarchy up to date (what a read of an LTM needs); the root's LTM bits are cleared and its object bits stay. */
// FUN_003ED960
void rwcFrameSyncHierarchyLTM(RwcFrame *root)
{
    RwcFrame *c;
    RwUInt32 f = root->object.privateFlags;

    if (f & RWC_FRAME_SUB_LTM)
        rwcMatrixCopy(&root->ltm, &root->modelling);
    for (c = root->child; c; c = c->next)
        rwFrameSyncLtmRecurse(c, f);
    root->object.privateFlags &= (RwUInt8)~(RWC_FRAME_HIER_LTM | RWC_FRAME_SUB_LTM);
}

// FUN_003E9700
RwMatrix *RwFrameGetLTM(RwcFrame *frame)
{
    RwcFrame *root = frame->root;

    if (root->object.privateFlags & RWC_FRAME_HIER_LTM)
        rwcFrameSyncHierarchyLTM(root);
    return &frame->ltm;
}

/* Every root on the dirty list, newest first, is synced; the links are not touched (they stay as they were), the list is simply made empty at the end. */
// FUN_003ED7E0
RwBool _rwFrameSyncDirty(void)
{
    RwcLink *head = RWC_FRAME_DIRTY, *l;

    for (l = head->next; l != head; l = l->next)
        FrameSyncHierarchy((RwcFrame *)((RwUInt8 *)l - offsetof(RwcFrame, inDirtyList)));
    rwcLinkInit(head);
    return RWC_TRUE;
}

/* The link between an object and its frame. */
// FUN_003EFD20
void _rwObjectHasFrameSetFrame(void *object, RwcFrame *frame)
{
    RwcObjectHasFrame *o = (RwcObjectHasFrame *)object;

    if (o->object.parent)
        rwcLinkRemove(&o->lFrame);
    o->object.parent = frame;
    if (frame) {
        rwcLinkAddHead(&frame->objectList, &o->lFrame);
        rwcFrameMark(frame);
    }
}

// FUN_003EFDA0
void _rwObjectHasFrameReleaseFrame(void *object)
{
    RwcObjectHasFrame *o = (RwcObjectHasFrame *)object;

    if (o->object.parent)
        rwcLinkRemove(&o->lFrame);
}
