/* nvg_stderr.h - whether what the runtime says of itself goes to stderr.

   The runtime runs inside somebody else's program, and what it writes there comes out as that program's: a build
   system that runs one and reads its answer (CMake asks for the card's architecture that way) reads our lines too. So
   none is written unless they are asked for: NVG_STDERR=1 asks for all of them, and so does any switch that asks for a
   trace. A refusal or a failure is never lost: it goes to the system's log (nvg_note.h). Settled once per library, at
   the first line, and not at each: some come from inside every allocation. */
#ifndef NVG_STDERR_H
#define NVG_STDERR_H
#include <stdatomic.h>
#include <stdlib.h>
__attribute__((weak, visibility("hidden"))) _Atomic int nvg_stderr_settled = -1;
static inline int nvg_stderr_on(void)
{
    int on = atomic_load_explicit(&nvg_stderr_settled, memory_order_relaxed);
    if (on < 0) {
        static const char *const traces[] = { "NVG_IO_TRACE", "NVG_VM_TRACE", "NVG_FD_TRACE", "NVG_EVENT_TRACE", "NVG_LINK_TRACE",
                                              "NVG_OPTIONAL_TRACE", "NVG_CONTROL_DUMP", "NVG_SLOW_US" };
        const char *e = getenv("NVG_STDERR");
        on = e && *e == '1';
        for (unsigned i = 0; !e && !on && i < sizeof traces / sizeof *traces; i++) { const char *t = getenv(traces[i]); on = t && *t && *t != '0'; }
        atomic_store_explicit(&nvg_stderr_settled, on, memory_order_relaxed);
    }
    return on;
}
#endif
