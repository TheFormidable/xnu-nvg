/* nvg_note.h - the facade's notes (NVG_*_REFUSED and the like) where they can be read.

   The bridges print their refusals on stderr. In WindowServer stderr goes nowhere, so the K1 24H241 boots of
   2026-12-10 lost the one line that said which bridge check turned the ICD's vkAllocateMemory into -2 (the kernel and RM
   had refused nothing). Included after <stdio.h> by a bridge source, this turns its fprintf into one that still writes
   the stream and, on macOS, also sends a stderr line that reports a refusal (REFUSED, UNCERTAIN, FULL, UNTRACKED,
   PINNED, FAILED, SPILLED, a nonzero rc= or status=) to the unified log: the first 256 of each source file, then one in 256. */
#ifndef NVG_NOTE_H
#define NVG_NOTE_H
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdatomic.h>
#ifdef __APPLE__
#include <syslog.h>
#endif

/* whether a key=value field such as " rc=" or " status=0x" holds something other than zero */
static inline int nvg_note_nonzero_field(const char *s, const char *key)
{
    for (const char *p = strstr(s, key); p; p = strstr(p + 1, key)) {
        const char *v = p + strlen(key), *e = v;
        while (*e && *e != ' ' && *e != '\n' && *e != ',' && *e != ';') e++;
        for (const char *c = v; c < e; c++) if (*c != '0') return 1;
    }
    return 0;
}
static inline int nvg_note_worth(const char *s)
{
    static const char *const words[] = { "REFUSED", "UNCERTAIN", "_FULL", "UNTRACKED", "PINNED", "FAILED", "SPILLED" };
    for (unsigned i = 0; i < sizeof words / sizeof *words; i++) if (strstr(s, words[i])) return 1;
    return nvg_note_nonzero_field(s, " rc=") || nvg_note_nonzero_field(s, " status=0x");
}

static int nvg_note_fprintf(FILE *f, const char *fmt, ...) __attribute__((format(printf, 2, 3), unused));
static int nvg_note_fprintf(FILE *f, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int w = vfprintf(f, fmt, ap);
    va_end(ap);
#ifdef __APPLE__
    if (f == stderr) {
        char line[1024];
        va_start(ap, fmt);
        vsnprintf(line, sizeof line, fmt, ap);
        va_end(ap);
        if (nvg_note_worth(line)) {
            static _Atomic unsigned seen;
            unsigned k = atomic_fetch_add(&seen, 1);
            if (k < 256 || (k % 256) == 0) syslog(LOG_NOTICE, "NVGMetal facade #%u: %s", k + 1, line);
        }
    }
#endif
    return w;
}
#define fprintf nvg_note_fprintf
#endif
