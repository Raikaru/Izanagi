#ifndef P4GL_RT_EXIT_H
#define P4GL_RT_EXIT_H

/* The render thread at the end of the process (p4gl_context.c's exit and crash handlers). */
#include "p4gl_gl.h"

/* For a crash handler, from any thread: asks the thread to finish what was handed over to it (not the record the game thread was writing) and waits for that, at most
 * timeoutMs. Returns 1 when it has finished. The process must end after this: nothing is put back. */
int p4gl_rt_stop_nowait(unsigned timeoutMs);
/* glFinish of the current context (p4gl_context.c resolves it): the thread calls it before it lets the context go, so nothing it queued is still pending. */
void p4gl_rt_set_finish(void (P4GL_APIENTRY *finish)(void));

#endif
