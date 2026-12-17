/* Golden mode's heap overflow arena (src/platform/kernel_heap.c) and the mod memory policy's view of it: a block's 16-byte header is allocator metadata
 * a mod may not touch, its payload is the guest's, and the arena is claimed by nothing else. Production allocator, debug heap check off (the shipped
 * configuration); tests/heap_guest_span_test.c covers the debug heap with the retail heap only. */
#include "guest_test.h"
#include <stdio.h>

extern int p4pc_heap_overflow_enable(size_t bytes);
static int failures;
#define CHECK(value) do { if (!(value)) { \
    fprintf(stderr, "heap_overflow_arena: FAIL line %d: %s\n", __LINE__, #value); \
    ++failures; } } while (0)

int main(void)
{
#ifndef P4_GUEST64
    printf("heap_overflow_arena: SKIP (the arena is a 64-bit host feature)\n");
    return 0;
#else
    p4_os_init();
    if (p4t_guest_map(0x00700000u, 0x20000u) != 0 || p4t_guest_map(0x00938000u, 0x1000u) != 0 ||
        p4t_guest_map(0x01000000u, 0x100000u) != 0)
        return 1;
    CHECK(p4pc_heap_init(P4_G2H(0x01000000u), 0x100000u) == 0);
    P4_G32(0x00710070u) = 0x00700100u;
    CHECK(p4pc_heap_guest_host_overlap(P4PC_HEAP_OVERFLOW_GUEST, 16) == 0);           /* no arena yet: nothing there is allocator metadata */
    CHECK(p4pc_heap_overflow_enable(4u << 20) == 0);
    unsigned char *big = p4pc_heap_malloc(0x180000);   /* more than the 1 MiB retail heap holds: the arena serves it */
    CHECK(big != NULL);
    if (big != NULL) {
        const uint32_t block = P4_H2G(big);
        CHECK(block == P4PC_HEAP_OVERFLOW_GUEST + 16u);
        CHECK(p4pc_heap_guest_host_overlap(P4PC_HEAP_OVERFLOW_GUEST, 1));          /* the first header */
        CHECK(p4pc_heap_guest_host_overlap(block - 1u, 1));
        CHECK(!p4pc_heap_guest_host_overlap(block, 0x180000u));                    /* the whole payload */
        CHECK(!p4pc_heap_guest_host_overlap(block + 8u, 4));
        CHECK(p4pc_heap_guest_host_overlap(block + 0x180000u, 1));                 /* the next block's header (free tail) */
        CHECK(p4pc_heap_guest_host_overlap(block + 0x17fff0u, 0x20));              /* a span that reaches it */
        CHECK(!p4pc_heap_guest_host_overlap(block + 0x180010u, 64));               /* the free tail's payload */
        CHECK(!p4pc_heap_guest_host_overlap(P4PC_HEAP_OVERFLOW_GUEST + (4u << 20), 4)); /* past the arena */
        p4pc_heap_free(big);
    }
    printf("heap_overflow_arena: %s (block header protected, payload and free tail the guest's)\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
#endif
}
