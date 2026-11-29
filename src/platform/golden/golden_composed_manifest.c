#include "p4pc/golden_composed.h"
#include "p4pc/golden_debug.h"
#include "p4pc/game_table_boot.h"
#include "golden_mode_image.h"
#include "golden_image_spans_boot.h"
#include <stdio.h>
#include <string.h>
#include "golden_gate.h"
#include "golden_image_manifest.inc"

const P4GoldenDebugPolicy *p4_golden_debug_policy(void)
{
    return &golden_debug_policy;
}

static P4GoldenImageSpanCache image_spans;

typedef struct BinderExtents {
    const P4GoldenImageObject *objects;
    size_t count;
} BinderExtents;
/* Read the real compiled M6/M6b registry, never a second address list. A split
 * M2 object may be a bounded subspan of one bound Golden object. Metadata-only
 * and widened installers have no fixed destination and cannot supply a span. */
static int binder_supplies(const P4GoldenComposedObject *object, void *context, const unsigned char **bytes)
{
    *bytes = NULL;
    const BinderExtents *registry = context;
    for (size_t i = 0; i < registry->count; ++i) {
        const P4GoldenImageObject *r = registry->objects + i;
        if (!r->address || object->address < r->address) continue;
        uint32_t offset = object->address - r->address;
        if (offset <= r->retail_size && object->size <= r->retail_size - offset) return 0;
    }
    return -1;
}
/* Gated image objects (owner ruling G-D1). Two native resource owners are not implemented, and every consumer
 * of their data already refuses where it runs: the BED400 common-resource owner aborts with its named reason
 * (p4_golden_common_interception_resource) and the multi-wave BGM cue 382 is refused (pending:A5-loop-stop).
 * Their guest objects therefore count as covered by a zero reservation instead of refusing the whole boot.
 * Never a value source: no byte is written, and any consumer that appears must name its own refusal. */
static int gated_object(const P4GoldenComposedObject *object)
{
    return object->status && (!strcmp(object->status, "pending:M8f-res:battle-common-14A8-1490") ||
                              !strcmp(object->status, "pending:M8d2"));
}
static int planned_supplies(const P4GoldenComposedObject *object, void *context, const unsigned char **bytes)
{
    *bytes = NULL;
    if (gated_object(object)) return 0;
    if (p4_golden_image_spans_contains(&golden_image_span_plan, object->address, object->size)) return 0;
    return binder_supplies(object, context, bytes);
}
static int image_supplies(const P4GoldenComposedObject *object, void *context, const unsigned char **bytes)
{
    *bytes = NULL;
    if (gated_object(object)) {
        p4_golden_gate_log("native Golden asset families", object->name, "zero reservation; its native owner is not implemented");
        return 0;
    }
    if (p4_golden_image_spans_contains(&golden_image_span_plan, object->address, object->size)) {
        *bytes = p4_golden_image_spans_bytes(&image_spans, object->address, object->size);
        return *bytes ? 0 : -1;
    }
    return binder_supplies(object, context, bytes);
}
const P4GoldenComposedObject *p4_golden_composed_manifest(size_t *count)
{
    if (count) *count = sizeof golden_image_manifest / sizeof golden_image_manifest[0];
    return golden_image_manifest;
}
int p4_golden_composed_image(void *arena, uint32_t base_address, size_t size, char *reason, size_t capacity)
{
    BinderExtents registry;
    registry.objects = p4_golden_image_registry(&registry.count);
    const P4GoldenDebugPolicy *deny = p4_golden_debug_policy();
    if (p4_golden_debug_validate(deny, reason, capacity) ||
        p4_golden_debug_controls_ready(reason, capacity)) return -1;
    /* No real supplier may import a forbidden admission, including through
     * a larger bound destination. Missing rows write nothing. */
    for (size_t i = 0; i < registry.count; ++i)
        if (registry.objects[i].address && registry.objects[i].retail_size &&
            p4_golden_debug_row_access(deny, registry.objects[i].address,
                registry.objects[i].retail_size, reason, capacity)) return -1;
    for (size_t i = 0; i < sizeof golden_image_manifest / sizeof golden_image_manifest[0]; ++i) {
        const P4GoldenComposedObject *o = golden_image_manifest + i;
        const unsigned char *bytes = NULL;
        if ((o->kind != P4_COMPOSED_MISSING || planned_supplies(o, &registry, &bytes) == 0) &&
            p4_golden_debug_row_access(deny, o->address, o->size, reason, capacity)) return -1;
    }
    /* Name every unresolved dependency before opening any installation file.
     * A source plan is only preflight coverage, never verified byte readiness. */
    if (p4_golden_composed_validate(golden_image_manifest,
        sizeof golden_image_manifest / sizeof golden_image_manifest[0],
        base_address, size, planned_supplies, &registry, reason, capacity)) return -1;
    if (!image_spans.plan &&
        p4_golden_image_spans_boot(&image_spans, &golden_image_span_plan, reason, capacity)) return -1;
    /* This stages only. The loader MUST run finish after the sealed binder's
     * atomic write/readback transaction, before exposing any guest consumer. */
    return p4_golden_composed_build(golden_image_manifest,
        sizeof golden_image_manifest / sizeof golden_image_manifest[0],
        arena, base_address, size, image_supplies, &registry, reason, capacity);
}
int p4_golden_composed_finish(char *reason, size_t capacity)
{
    if (!p4_game_tables_boot_golden_ready()) {
        if (reason && capacity) snprintf(reason, capacity, "composed image requires its sealed Golden table/image cohort");
        return -1;
    }
    BinderExtents registry;
    registry.objects = p4_golden_image_registry(&registry.count);
    return p4_golden_composed_validate(golden_image_manifest,
        sizeof golden_image_manifest / sizeof golden_image_manifest[0],
        0x00100000u, 0x01f00000u, image_supplies, &registry, reason, capacity);
}
