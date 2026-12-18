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
#include <stdlib.h>
#include <stdint.h>
#ifdef __APPLE__
#include "../include/nvg_log.h"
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

/* The lines that report nothing wrong are kept in a ring (the last NVG_NOTE_RING of this source file), and the ring goes
 * to the log just before a refusal or when nvg_note_flush is called: the K1 24H241 boot of 16:03 had a 66 MB texture
 * refused with no refusal line at all, and the calls that came before it were what was missing. */
#define NVG_NOTE_RING 96
#define NVG_NOTE_LINE 320
#ifdef __APPLE__
#include <pthread.h>
/* one ring for every source file of a library (weak and hidden: the linker keeps one copy per image), so a refusal in
 * one file shows the calls the others made before it */
#define NVG_NOTE_SHARED __attribute__((weak, visibility("hidden")))
NVG_NOTE_SHARED pthread_mutex_t nvg_note_mu = PTHREAD_MUTEX_INITIALIZER;
NVG_NOTE_SHARED char nvg_note_ring[NVG_NOTE_RING][NVG_NOTE_LINE];
NVG_NOTE_SHARED unsigned nvg_note_head, nvg_note_count, nvg_note_seen;
static void nvg_note_flush_locked(const char *why)
{
    if (!nvg_note_count) return;
    nvg_log("NVGMetal facade: the %u calls before (%s):", nvg_note_count, why);
    unsigned first = (nvg_note_head + NVG_NOTE_RING - nvg_note_count) % NVG_NOTE_RING;
    for (unsigned i = 0; i < nvg_note_count; i++) nvg_log("NVGMetal facade   %s", nvg_note_ring[(first + i) % NVG_NOTE_RING]);
    nvg_note_count = 0;
}
static void nvg_note_flush(const char *why) __attribute__((unused));
static void nvg_note_flush(const char *why)
{
    pthread_mutex_lock(&nvg_note_mu);
    nvg_note_flush_locked(why ? why : "asked");
    pthread_mutex_unlock(&nvg_note_mu);
}
#else
static void nvg_note_flush(const char *why) __attribute__((unused));
static void nvg_note_flush(const char *why) { (void)why; }
#endif

/* a line for the ring only (no stderr, no log until the ring is flushed): successful calls worth seeing before a failure */
static void nvg_note_trail(const char *fmt, ...) __attribute__((format(printf, 1, 2), unused));
static void nvg_note_trail(const char *fmt, ...)
{
#ifdef __APPLE__
    char line[NVG_NOTE_LINE];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    pthread_mutex_lock(&nvg_note_mu);
    snprintf(nvg_note_ring[nvg_note_head], NVG_NOTE_LINE, "%s", line);
    nvg_note_head = (nvg_note_head + 1) % NVG_NOTE_RING;
    if (nvg_note_count < NVG_NOTE_RING) nvg_note_count++;
    pthread_mutex_unlock(&nvg_note_mu);
#else
    (void)fmt;
#endif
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
        size_t n = strlen(line);
        if (n && line[n - 1] == '\n') line[n - 1] = 0;
        /* NVG_NOTE_ALL=1: every line to the log as it is written, with its thread, not only the ring before a refusal
         * (No Man's Sky, final21: the pager unmaps and frees VA handles the registry never saw; the ring of 96 lines had
         * lost where they came from) */
        static int all = -1;
        if (all < 0) { const char *e = getenv("NVG_NOTE_ALL"); all = e && e[0] == '1'; }
        if (all) {
            uint64_t tid = 0;
            pthread_threadid_np(NULL, &tid);
            nvg_log("NVGMetal facade all [%llx]: %s", (unsigned long long)tid, line);
            return w;
        }
        pthread_mutex_lock(&nvg_note_mu);
        if (nvg_note_worth(line)) {
            unsigned k = nvg_note_seen++;
            if (k < 256 || (k % 256) == 0) {
                nvg_note_flush_locked("a refusal");
                nvg_log("NVGMetal facade #%u: %s", k + 1, line);
            }
        } else {
            snprintf(nvg_note_ring[nvg_note_head], NVG_NOTE_LINE, "%s", line);
            nvg_note_head = (nvg_note_head + 1) % NVG_NOTE_RING;
            if (nvg_note_count < NVG_NOTE_RING) nvg_note_count++;
        }
        pthread_mutex_unlock(&nvg_note_mu);
    }
#endif
    return w;
}
#define fprintf nvg_note_fprintf
#endif
