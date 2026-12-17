/* SPDX-License-Identifier: LicenseRef-reconstructed */
/* The delta-time stash (src/platform/dt.c p4dt_stash): the bytes of a field that a sub-tick update is about to overwrite with the tween shown between the ticks, put back at the
 * start of the next update. The camera's entries point into memory that a battle, a floor change or the end of an event frees (the camera task, its block, the player's frame, the
 * matrices the follow smoothing keeps), so an entry names its owner and is put back only while the owner is what it was when the entry was made. Pure logic over a guest-word
 * reader: tests/dt_test.c drives it with a fake world (src/platform/dt_core.c). Kept apart from dt.h, which every converted game unit includes. */
#ifndef P4PC_DT_STASH_H
#define P4PC_DT_STASH_H

#include <stdint.h>

#define P4DT_STASH_BYTES 8

typedef enum {
    P4DT_STASH_ANY = 0,   /* no owner: the field belongs to a record that outlives the update (the tween engine's sprite records) */
    P4DT_STASH_CAMFRAME,  /* the engine camera's parent frame: the current camera is still `a` and its parent frame (the word at a + 4) is still `b` */
    P4DT_STASH_CAMTASK    /* a frame or matrix of the field camera task's block: the task node `a` is alive with the work block `b`, and the word at `c` is still `d` */
} P4DtStashKind;

typedef struct {
    P4DtStashKind kind;
    uint32_t a, b, c, d;
} P4DtStashOwner;

typedef struct {
    uint8_t *ptr;
    uint32_t len;
    P4DtStashOwner owner;
    uint8_t bytes[P4DT_STASH_BYTES];
} P4DtStashEntry;

typedef struct {
    uint32_t (*word)(void *user, uint32_t guest);                          /* the guest word at an address */
    int (*camera_task_alive)(void *user, uint32_t node, uint32_t work);    /* the field camera task `node` is on a task list with the work block `work` */
    uint32_t camera_pointer;                                               /* the guest address of the current-camera pointer */
    void *user;
} P4DtStashWorld;

/* 1 when the owner is what it was when the entry was made. */
int p4dt_stash_owner_holds(const P4DtStashOwner *owner, const P4DtStashWorld *world);

/* Puts the n entries back, newest first (a field stashed twice ends with its first bytes). An entry whose owner is gone is skipped when `check` is set and written anyway when it is
 * not (P4PC_DT_STASHCHECK=0: the old behaviour, the gate's negative control). *dropped is the number of entries whose owner was gone; the result is the number written. */
int p4dt_stash_restore(P4DtStashEntry *entries, int n, const P4DtStashWorld *world, int check, int *dropped);

#endif
