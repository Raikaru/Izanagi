/* SPDX-License-Identifier: MIT */
/* Izanagi RenderWare clean layer: frame and object layouts shared by the core units (docs/rw_clean.md, core-frame).
 *
 * A frame is a node of a hierarchy of coordinate systems. Its modelling matrix places it in its parent; its LTM (local transformation
 * matrix) places it in the root's space and is recomputed lazily: a change marks the frame's subtree, the root's hierarchy and puts the root in the
 * engine's list of dirty frames, and the next read of an LTM (or a pass over the dirty list) brings it up to date. Objects that belong to a frame (a camera,
 * an atomic, a light) hang on its object list through their own link and are told when the frame has moved (their sync callback).
 * Layouts are interoperability facts: the game reads these structures at fixed offsets. */
#ifndef RWC_FRAME_H
#define RWC_FRAME_H
#define RWC_PLCORE 1
#include "rwc.h"

typedef struct RwcLink {
    struct RwcLink *next, *prev;
} RwcLink;

/* The header every object shares: its type, sub-type, public flags, private flags and the owner (a frame for an object that has one). */
typedef struct RwcObject {
    RwUInt8 type;
    RwUInt8 subType;
    RwUInt8 flags;
    RwUInt8 privateFlags;
    void *parent;
} RwcObject;

typedef struct RwcFrame RwcFrame;
struct RwcFrame {
    RwcObject object;
    RwcLink inDirtyList;      /* a link of the engine's dirty list while the frame is a root that needs a sync */
    RwMatrix modelling;
    RwMatrix ltm;
    RwcLink objectList;       /* the links (RwcObjectHasFrame.lFrame) of the objects on this frame */
    RwcFrame *child;          /* the first child; the others follow by `next` */
    RwcFrame *next;
    RwcFrame *root;
};

typedef struct RwcObjectHasFrame RwcObjectHasFrame;
typedef RwcObjectHasFrame *(*RwcObjectSyncFn)(RwcObjectHasFrame *object);
struct RwcObjectHasFrame {
    RwcObject object;
    RwcLink lFrame;
    RwcObjectSyncFn sync;
};

_Static_assert(sizeof(RwcObject) == 8, "an object header is 8 bytes");
_Static_assert(sizeof(RwcFrame) == 0xb0, "a frame is 0xb0 bytes");
_Static_assert(__builtin_offsetof(RwcFrame, modelling) == 0x10, "a frame's modelling matrix is at 0x10");
_Static_assert(__builtin_offsetof(RwcFrame, ltm) == 0x50, "a frame's LTM is at 0x50");
_Static_assert(__builtin_offsetof(RwcFrame, objectList) == 0x90, "a frame's object list is at 0x90");
_Static_assert(__builtin_offsetof(RwcFrame, root) == 0xa0, "a frame's root is at 0xa0");
_Static_assert(sizeof(RwcObjectHasFrame) == 0x14, "an object that has a frame is 0x14 bytes");

/* The private flags a frame carries (what must be brought up to date): the hierarchy's LTMs and objects (kept on the root), the subtree's (kept on a changed frame). */
#define RWC_FRAME_HIER_LTM 0x01u
#define RWC_FRAME_HIER_OBJ 0x02u
#define RWC_FRAME_SUB_LTM 0x04u
#define RWC_FRAME_SUB_OBJ 0x08u

RwcFrame *RwFrameCreate(void);
RwBool RwFrameDestroy(RwcFrame *frame);
RwMatrix *RwFrameGetLTM(RwcFrame *frame);
#endif
