/* The surface health state (src/render/p4gl_surface.h): the resume event and the new window surface arrive in either order, and the context must end up bound
 * to the new surface in both, and when the surface comes much later, and when a swap fails with no event at all. */
#include <stdio.h>

#include "p4gl_surface.h"

static int bad;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            printf("surface_rebind_test: line %d: %s\n", __LINE__, #cond); \
            bad = 1; \
        } \
    } while (0)

/* A fake window system: `surface` says whether a make-current finds one; a swap presents only with a bound surface. */
typedef struct {
    P4GlSurfaceHealth h;
    int surfaceExists; /* the system's current window surface */
    int bound;         /* what the context is bound to (the surface it was bound to is dead once surfaceExists goes 0 and back) */
    int contextOk;
} Fake;

static void destroy_surface(Fake *f) { f->surfaceExists = 0; f->bound = 0; }
static void create_surface(Fake *f) { f->surfaceExists = 1; /* the context is not bound to it yet */ }

/* One frame on the render thread, as p4gl_rt.c's swap does it. */
static int frame(Fake *f)
{
    int presented;

    if (p4gl_surface_wanted(&f->h)) {
        f->bound = f->surfaceExists;
        (void)p4gl_surface_bound(&f->h, f->contextOk, f->bound);
    }
    presented = f->bound;
    p4gl_surface_swapped(&f->h, presented);
    return presented;
}

static void healthy(Fake *f)
{
    f->surfaceExists = f->bound = f->contextOk = 1;
    f->h = (P4GlSurfaceHealth){0};
}

int main(void)
{
    Fake f;
    int i, shown;

    /* a healthy run never wants a bind */
    healthy(&f);
    for (i = 0; i < 10; i++) CHECK(frame(&f));
    CHECK(!p4gl_surface_wanted(&f.h) && f.h.rebinds == 0);

    /* the surface is back before the resume event: the failed swap wanted the bind, the event only repeats it */
    healthy(&f);
    destroy_surface(&f);
    CHECK(!frame(&f));
    CHECK(p4gl_surface_wanted(&f.h));
    create_surface(&f);
    p4gl_surface_resumed(&f.h);
    CHECK(frame(&f));
    CHECK(!p4gl_surface_wanted(&f.h) && f.h.rebinds == 1);

    /* the resume event arrives first, the surface 40 frames later (the black-picture case: the old code bound once, to nothing, and never again) */
    healthy(&f);
    destroy_surface(&f);
    p4gl_surface_resumed(&f.h);
    shown = 0;
    for (i = 0; i < 40; i++) shown += frame(&f);
    CHECK(shown == 0 && p4gl_surface_wanted(&f.h) && f.h.waits >= 40);
    create_surface(&f);
    CHECK(frame(&f));
    CHECK(!p4gl_surface_wanted(&f.h) && f.h.rebinds == 1 && f.h.waits == 0 && f.h.failedSwaps == 0);
    for (i = 0; i < 5; i++) CHECK(frame(&f));

    /* the surface was replaced under a context that was bound to the old one and no event came: the next swap fails, and the bind follows it */
    healthy(&f);
    destroy_surface(&f);
    create_surface(&f);
    CHECK(!frame(&f));
    CHECK(frame(&f));

    /* a context that does not survive is told apart from a surface that is not there yet */
    healthy(&f);
    destroy_surface(&f);
    p4gl_surface_resumed(&f.h);
    CHECK(p4gl_surface_bound(&f.h, 1, 0) == P4GL_SURFACE_WAIT);
    CHECK(p4gl_surface_bound(&f.h, 0, 0) == P4GL_SURFACE_CONTEXT_FAILED);
    CHECK(p4gl_surface_wanted(&f.h));
    CHECK(p4gl_surface_bound(&f.h, 1, 1) == P4GL_SURFACE_BOUND && !p4gl_surface_wanted(&f.h));

    if (!bad) puts("surface_rebind_test: ok");
    return bad;
}
