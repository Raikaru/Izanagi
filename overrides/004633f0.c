#include "p4pc/dt.h"

/* hMaestroUpdateServicesTask: the end-of-update services. The flip is in func_003e82e0; the memory card wake, the request poll and the CRI server
 * chain are per tick (delta-time mode: not on a sub-tick update). With the mode off p4_dt_ticks is 1: retail. */
s32 hMaestroUpdateServicesTask(u8 *unusedTask)
{
    f32 timerNowF;
    f32 elapsedF;
    s32 elapsedTicks;
    s32 timerNow;

    sdkDbprtDrawGrid();
    iGpffffba8c = func_003e23e0();
    func_003e82e0(kwlnGetCamera(), 0, 0);
    /* EE TIMER0 count register; intentionally read and reset as hardware I/O. */
    timerNow = *(s32 *)0x10000000;
    iGpffffb198 = timerNow;
    elapsedTicks = timerNow - iGpffffb194;
    elapsedF = (f32)(u32)elapsedTicks;
    iGpffffbb20 = elapsedF;
    timerNowF = (f32)(u32)timerNow;
    iGpffffbb1c = timerNowF;
    iGpffffbb24 = 100.0f * ((*(f32 *)&iGpffffbb20) / 520.0f);
    *(s32 *)0x10000000 = 0;
    func_003e5510(0);
    if (p4_dt_ticks != 0) {
        memcardWakeBackendThread();
        sdkWrapPollRequests();
        func_0050cd80();
        if (p4_dt_active) {
            /* A tick update ends with the request poll that wakes the resource worker (and the CRI chain); in the PS2's own update a whole tick of waiting follows, in which they run. When the next update is a tick update too (below 60 updates a second) nothing blocks before its start services, so the worker finished after them, a tick late: every sprite load, and a scene load, took longer (docs/platform/delta_time.md, slice 20). */
            extern void p4pc_dt_yield(void);

            p4pc_dt_yield();
        }
    }
    return 0;
}
