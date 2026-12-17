#ifndef P4_GOLDEN_ARENA_H
#define P4_GOLDEN_ARENA_H
#include <stddef.h>
/* Golden mode's heap overflow arena (kernel_heap.c, guest P4PC_HEAP_OVERFLOW_GUEST..): enemy units and other guest objects live there, so the loader declares it
 * to the mod memory policy (readable and writable like any heap object; the block headers stay protected by p4pc_heap_guest_host_overlap). `bytes` is the size the arena
 * was enabled with. Golden mode only; PS2 mode never enables the arena and never calls this. */
void p4_golden_arena_declare(size_t bytes);
#endif
