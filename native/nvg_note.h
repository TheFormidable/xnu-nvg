/* nvg_note.h - the facade's notes (NVG_*_REFUSED and the like) where they can be read.

   The bridges print their refusals on stderr. In WindowServer stderr goes nowhere, so the K1 24H241 boots of
   2026-12-10 lost the one line that said which bridge check turned the ICD's vkAllocateMemory into -2 (the kernel and RM
   had refused nothing); and in anybody else's program it is that program's output, where our lines do not belong.
   Included after <stdio.h> by a bridge source, this turns its fprintf into one that writes a stderr line only when they
   are asked for (nvg_stderr.h) and, on macOS, always sends one that reports a refusal (REFUSED, UNCERTAIN, FULL,
   UNTRACKED, PINNED, FAILED, SPILLED, a nonzero rc= or status=) to the unified log: the first 256 of each library, then
   one in 256. What did not go as it should without being a refusal goes there too, by a count of its own. */
#ifndef NVG_NOTE_H
#define NVG_NOTE_H
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdint.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#include "nvg_stderr.h"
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
/* 2: a refusal, whose causes are in the lines before it. 1: something that was not as expected, said by itself: many
 * come when a client goes away (an object whose root is gone), and would leave no room for the refusals. 0: neither */
static inline int nvg_note_worth(const char *s)
{
    static const char *const words[] = { "REFUSED", "UNCERTAIN", "_FULL", "UNTRACKED", "PINNED", "FAILED", "SPILLED" };
    static const char *const mishaps[] = { "MISMATCH", "REJECT", "UNKNOWN", "UNSUPPORTED", "UNAVAILABLE", "UNBOUND", "UNRECORDED", "UNHELD",
                                           "ROOT_GONE", "ROLLBACK", "FAIL", "_ERROR", "_NOT_", "_MOVED", "SYSLOG", "refused" };
    for (unsigned i = 0; i < sizeof words / sizeof *words; i++) if (strstr(s, words[i])) return 2;
    if (nvg_note_nonzero_field(s, " rc=") || nvg_note_nonzero_field(s, " status=0x")) return 2;
    for (unsigned i = 0; i < sizeof mishaps / sizeof *mishaps; i++) if (strstr(s, mishaps[i])) return 1;
    return 0;
}

/* The lines that report nothing wrong are kept in a ring (the last NVG_NOTE_RING of this source file), and the ring goes
 * to the log just before a refusal or when nvg_note_flush is called: the K1 24H241 boot of 16:03 had a 66 MB texture
 * refused with no refusal line at all, and the calls that came before it were what was missing. */
#define NVG_NOTE_RING 96
#define NVG_NOTE_LINE 320
#ifdef __APPLE__
/* one ring for every source file of a library (weak and hidden: the linker keeps one copy per image), so a refusal in
 * one file shows the calls the others made before it.
 * No process-wide lock on the way in (PA2, 19-dic): a slot is claimed with an atomic add on the head and held only while
 * it is written or read (seq odd), and a trail line keeps its format and numbers, formatted only when the ring is
 * flushed. A successful ioctl costs a few stores, not a vsnprintf under a process-wide mutex. */
#define NVG_NOTE_SHARED __attribute__((weak, visibility("hidden")))
#define NVG_NOTE_ARGS 8
struct nvg_note_slot { _Atomic unsigned seq; const char *fmt; unsigned long long a[NVG_NOTE_ARGS]; char text[NVG_NOTE_LINE]; };
NVG_NOTE_SHARED pthread_mutex_t nvg_note_mu = PTHREAD_MUTEX_INITIALIZER;   /* flushes and the refusal counter only */
NVG_NOTE_SHARED struct nvg_note_slot nvg_note_ring[NVG_NOTE_RING];
NVG_NOTE_SHARED _Atomic unsigned long nvg_note_head;
NVG_NOTE_SHARED unsigned long nvg_note_flushed;
NVG_NOTE_SHARED unsigned nvg_note_seen;
NVG_NOTE_SHARED _Atomic unsigned nvg_note_mishaps;
static inline void nvg_note_hold(struct nvg_note_slot *s)
{
    for (;;) {   /* even = free; another writer that lapped the ring, or the flush, holds it for a few stores */
        unsigned seq = atomic_load_explicit(&s->seq, memory_order_relaxed);
        if (!(seq & 1) && atomic_compare_exchange_weak_explicit(&s->seq, &seq, seq + 1, memory_order_acquire, memory_order_relaxed)) return;
    }
}
static inline struct nvg_note_slot *nvg_note_claim(void)
{
    struct nvg_note_slot *s = &nvg_note_ring[atomic_fetch_add_explicit(&nvg_note_head, 1, memory_order_relaxed) % NVG_NOTE_RING];
    nvg_note_hold(s);
    return s;
}
static inline void nvg_note_done(struct nvg_note_slot *s) { atomic_fetch_add_explicit(&s->seq, 1, memory_order_release); }
static inline void nvg_note_text(const char *line)
{
    struct nvg_note_slot *s = nvg_note_claim();
    s->fmt = NULL;
    size_t n = strnlen(line, NVG_NOTE_LINE - 1);
    memcpy(s->text, line, n);
    s->text[n] = 0;
    nvg_note_done(s);
}
static void nvg_note_flush_locked(const char *why)
{
    const unsigned long head = atomic_load_explicit(&nvg_note_head, memory_order_acquire);
    unsigned long first = nvg_note_flushed;
    if (head - first > NVG_NOTE_RING) first = head - NVG_NOTE_RING;
    nvg_note_flushed = head;
    if (head == first) return;
    nvg_log("NVGMetal facade: the %lu calls before (%s):", head - first, why);
    for (unsigned long i = first; i < head; i++) {
        struct nvg_note_slot *s = &nvg_note_ring[i % NVG_NOTE_RING];
        char line[NVG_NOTE_LINE];
        nvg_note_hold(s);
        const unsigned long long *a = s->a;
        if (s->fmt) snprintf(line, sizeof line, s->fmt, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]);
        else memcpy(line, s->text, sizeof line);
        nvg_note_done(s);
        line[sizeof line - 1] = 0;
        nvg_log("NVGMetal facade   %s", line);
    }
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

/* a line for the ring only (no stderr, no log until the ring is flushed): successful calls worth seeing before a failure.
 * fmt must be a string literal whose conversions all take unsigned long long (%llx, %llu; %lld for a signed value cast
 * to long long by the caller): the numbers are kept and fmt is formatted only if the ring is flushed. */
#define nvg_note_trail(...) nvg_note_trail_n(__VA_ARGS__, 0ull, 0ull, 0ull, 0ull, 0ull, 0ull, 0ull, 0ull)
#define nvg_note_trail_n(fmt, a0, a1, a2, a3, a4, a5, a6, a7, ...) \
    nvg_note_trail8(fmt, (unsigned long long)(a0), (unsigned long long)(a1), (unsigned long long)(a2), \
                    (unsigned long long)(a3), (unsigned long long)(a4), (unsigned long long)(a5), \
                    (unsigned long long)(a6), (unsigned long long)(a7))
static void nvg_note_trail8(const char *fmt, unsigned long long a0, unsigned long long a1, unsigned long long a2,
                            unsigned long long a3, unsigned long long a4, unsigned long long a5, unsigned long long a6,
                            unsigned long long a7) __attribute__((unused));
static void nvg_note_trail8(const char *fmt, unsigned long long a0, unsigned long long a1, unsigned long long a2,
                            unsigned long long a3, unsigned long long a4, unsigned long long a5, unsigned long long a6,
                            unsigned long long a7)
{
#ifdef __APPLE__
    struct nvg_note_slot *s = nvg_note_claim();
    s->fmt = fmt;
    s->a[0] = a0; s->a[1] = a1; s->a[2] = a2; s->a[3] = a3; s->a[4] = a4; s->a[5] = a5; s->a[6] = a6; s->a[7] = a7;
    nvg_note_done(s);
#else
    (void)fmt; (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
#endif
}

/* A note never blocks its caller. stderr may be a pipe that nobody reads (java runs system_profiler with its own 64 KB
 * pipe as stderr: the facade's lines filled it and nvg_frontal_open never returned, so Minecraft did not start). On a
 * pipe or socket a line is written only when there is room, at most PIPE_BUF bytes (which then fit whole), else dropped. */
__attribute__((weak, visibility("hidden"))) pthread_mutex_t nvg_note_err_mu = PTHREAD_MUTEX_INITIALIZER;
static inline void nvg_note_emit(FILE *f, const char *s, size_t n)
{
    struct stat st;
    if (f != stderr || fstat(2, &st) || st.st_mode >> 12 == 8 /* regular */ || st.st_mode >> 12 == 2 /* character */) {
        fwrite(s, 1, n, f);
        return;
    }
    if (pthread_mutex_trylock(&nvg_note_err_mu)) return;   /* another thread is writing: two could race for the room */
    struct pollfd p = { .fd = 2, .events = POLLOUT };
    if (poll(&p, 1, 0) == 1 && (p.revents & POLLOUT)) {
        ssize_t w = write(2, s, n < PIPE_BUF ? n : PIPE_BUF);
        (void)w;
    }
    pthread_mutex_unlock(&nvg_note_err_mu);
}

/* fprintf with the line formatted once: written to the stream (stderr, when asked for), and on macOS a stderr line also
 * reaches the ring or, for a refusal, the unified log */
static int nvg_note_fprintf(FILE *f, const char *fmt, ...) __attribute__((format(printf, 2, 3), unused));
static int nvg_note_fprintf(FILE *f, const char *fmt, ...)
{
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    int w = vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (w < 0) return w;
    if (f == stderr && !nvg_stderr_on()) ;
    else if ((size_t)w < sizeof line) nvg_note_emit(f, line, (size_t)w);
    else if (f != stderr) { va_start(ap, fmt); w = vfprintf(f, fmt, ap); va_end(ap); }   /* longer than the buffer: the stream gets it whole */
    else nvg_note_emit(f, line, sizeof line - 1);
#ifdef __APPLE__
    if (f == stderr) {
        size_t n = strlen(line);
        if (n && line[n - 1] == '\n') line[n - 1] = 0;
        /* NVG_NOTE_ALL=1: every line to the log as it is written, with its thread, not only the ring before a refusal
         * (No Man's Sky, final21: the pager unmaps and frees VA handles the registry never saw; the ring of 96 lines had
         * lost where they came from) */
        static _Atomic int all_once = -1;
        int all = atomic_load_explicit(&all_once, memory_order_relaxed);
        if (all < 0) { const char *e = getenv("NVG_NOTE_ALL"); all = e && e[0] == '1'; atomic_store_explicit(&all_once, all, memory_order_relaxed); }
        if (all) {
            uint64_t tid = 0;
            pthread_threadid_np(NULL, &tid);
            nvg_log("NVGMetal facade all [%llx]: %s", (unsigned long long)tid, line);
            return w;
        }
        const int worth = nvg_note_worth(line);
        if (worth == 2) {
            pthread_mutex_lock(&nvg_note_mu);
            unsigned k = nvg_note_seen++;
            if (k < 256 || (k % 256) == 0) {
                nvg_note_flush_locked("a refusal");
                nvg_log("NVGMetal facade #%u: %s", k + 1, line);
            }
            pthread_mutex_unlock(&nvg_note_mu);
        } else {
            nvg_note_text(line);
            if (worth) {
                unsigned k = atomic_fetch_add_explicit(&nvg_note_mishaps, 1, memory_order_relaxed);
                if (k < 64 || (k % 256) == 0) nvg_log("NVGMetal facade note #%u: %s", k + 1, line);
            }
        }
    }
#endif
    return w;
}
#define fprintf nvg_note_fprintf
#endif
