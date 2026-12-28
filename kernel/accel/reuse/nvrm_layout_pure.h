/*
 * SPDX-License-Identifier: GPL-3.0-only
 * Reused from the reference driver kexts/NVRM/nvrm_layout.h (reference-driver 7ae653db), written in this project (b89174fd and
 * the layout-guard commits 567555d4, 291404e9, 77177198, b99af8af, c7907415); the reference driver's copy carries the repository's
 * boilerplate header. Only the pure part is taken, unchanged: NVGAccelerator's kernel part is kext/nvga_layout.cpp, which
 * reads the classes and vtables of its own generated layer (2508c38b:docs/historico/diseno/NVGA-A6-publicacion.md).
 */

/* nvrm_layout.h - is the running macOS the one this kext was compiled for, as far as the Apple classes it subclasses go?
 *
 * The driver's own classes sit on top of Apple classes whose headers are public (IOFramebuffer) or were reconstructed
 * by hand (the accelerator family, AppleGraphicsDeviceControl). If Apple changes the size of one of those bases, the
 * driver's fields land on Apple's fields; if a virtual function is added or removed, every later vtable slot of the
 * driver's class is one off. Both used to show as a panic or a dead display some time after an update. This header
 * compares, when a kext starts, what the kext was compiled with against what the running kernel registered, and lets
 * the kext step aside with a line that names the class instead.
 *
 * What is compared, and what a difference means:
 *   class size          OSMetaClass of the name, getClassSize(), against sizeof() of the header   a difference REFUSES
 *   class not registered                                                                           counted, not fatal
 *   superclass name     getSuperClass()->getClassName() against the header's base                  counted, not fatal
 *   vtable length       the kernel's vtable against the slot count the compiler laid out           a difference REFUSES
 *   pure slots left     counted by the caller that can see its own vtable                          counted, not fatal
 * A vtable is compared only when the same comparison on IOService comes out equal on this kernel ("calibration"). It
 * relies on two facts: a vtable built with -fapple-kext ends in a null entry, and on x86_64 a pointer to a virtual
 * member function is 1 + 8 * slot. If either does not hold here, IOService shows it and no vtable is compared; sizes
 * still decide. The macOS build is written into the text and is never a reason to refuse.
 *
 * Verdict: any refusing difference -> refused, or overridden when the boot-arg nvlayout=0 is present; no class could
 * be compared -> unknown; otherwise ok. Only "refused" changes what a kext does.
 *
 * Two parts. The first has no include and no kernel call, so a host test compiles and runs it
 * (tools/test_layout_pure.cpp). The second, under KERNEL, asks the kernel and fills in the first.
 * NVRM, NVRMFB and NVRMAGDC each carry this file; the three copies are identical, and the test compares them. */
#ifndef NVRM_LAYOUT_H
#define NVRM_LAYOUT_H

/* ---- pure part ---- */

enum NvLayoutState { kNvLayoutNotRun = 0, kNvLayoutOk = 1, kNvLayoutRefused = 2, kNvLayoutOverridden = 3, kNvLayoutUnknown = 4 };
/* NvLayoutTally.firstKind: what the first refusing difference was */
enum { kNvLayoutDiffNone = 0, kNvLayoutDiffSize = 1, kNvLayoutDiffVtShort = 2, kNvLayoutDiffVtLong = 3 };
enum { kNvLayoutMaxSlots = 4096 };      /* no class has this many virtual functions: a larger count is a decoding mistake */

struct NvLayoutRow  { const char *name, *super; unsigned size; };            /* what this build was compiled for */
struct NvLayoutSeen { bool present; unsigned size; const char *super; };     /* what the running kernel registered */
struct NvLayoutVt   { const char *name; const void *const *slots; int built; };  /* slots: the kernel vtable after its 2 header words */
struct NvLayoutTally {
    unsigned classes, absent, sizeBad, superDiff;     /* rows compared / not registered / size differs / superclass name differs */
    unsigned vtables, vtBad, calibrated, pureLeft;    /* vtables compared / length differs / IOService came out equal / see nvLayoutPureLeft */
    const char *firstName; unsigned firstBuilt, firstSeen; int firstKind;    /* first refusing difference, for the text */
};

static inline bool nvLayoutStrEq(const char *a, const char *b)
{
    if (!a || !b) return a == b;
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
static inline void nvLayoutTallyInit(NvLayoutTally *t)
{
    t->classes = t->absent = t->sizeBad = t->superDiff = 0;
    t->vtables = t->vtBad = t->calibrated = t->pureLeft = 0;
    t->firstName = nullptr; t->firstBuilt = t->firstSeen = 0; t->firstKind = kNvLayoutDiffNone;
}
static inline void nvLayoutFirst(NvLayoutTally *t, const char *name, unsigned built, unsigned seen, int kind)
{
    if (t->firstKind != kNvLayoutDiffNone) return;
    t->firstName = name; t->firstBuilt = built; t->firstSeen = seen; t->firstKind = kind;
}

/* One class: the row this build was compiled with against what the kernel registered under that name. */
static inline void nvLayoutRow(const NvLayoutRow *row, const NvLayoutSeen *seen, NvLayoutTally *t)
{
    if (!seen->present) { t->absent++; return; }
    t->classes++;
    if (seen->size != row->size) { t->sizeBad++; nvLayoutFirst(t, row->name, row->size, seen->size, kNvLayoutDiffSize); }
    if (!nvLayoutStrEq(row->super, seen->super)) t->superDiff++;
}

/* The length of a kernel vtable against the number of slots this build laid out for the same class.
 * 0 same length, -1 the running vtable ends early, 1 it has more entries, 2 not comparable (no table, or a slot count
 * that cannot be right). Reads slots[0 .. built] only, and stops at the first null entry, so it never reads past the
 * end of the kernel's table. *endsAt: the number of entries found before the null, or built + 1 when the entry after
 * the last expected one is not null. */
static inline int nvLayoutVtCmp(const void *const *slots, int built, int *endsAt)
{
    if (endsAt) *endsAt = 0;
    if (!slots || built <= 0 || built > kNvLayoutMaxSlots) return 2;
    for (int i = 0; i < built; i++)
        if (!slots[i]) { if (endsAt) *endsAt = i; return -1; }
    if (slots[built]) { if (endsAt) *endsAt = built + 1; return 1; }
    if (endsAt) *endsAt = built;
    return 0;
}
/* One vtable into the tally. A table that cannot be compared is not counted and refuses nothing. */
static inline void nvLayoutVtRow(const NvLayoutVt *vt, NvLayoutTally *t)
{
    int endsAt = 0;
    const int r = nvLayoutVtCmp(vt->slots, vt->built, &endsAt);
    if (r == 2) return;
    t->vtables++;
    if (r != 0) { t->vtBad++; nvLayoutFirst(t, vt->name, (unsigned)vt->built, (unsigned)endsAt, r < 0 ? kNvLayoutDiffVtShort : kNvLayoutDiffVtLong); }
}
/* How many of the first n slots are the pure-virtual trap in BOTH tables: a function the base declares and the
 * driver's class does not implement. Counted only; expected 0. */
static inline unsigned nvLayoutPureLeft(const void *const *own, const void *const *base, int n, const void *pure)
{
    unsigned left = 0;
    if (!own || !base || !pure || n <= 0 || n > kNvLayoutMaxSlots) return 0;
    for (int i = 0; i < n; i++) if (own[i] == pure && base[i] == pure) left++;
    return left;
}
/* The vtable slot a pointer to a virtual member function names, from its two words. x86_64 (Itanium ABI): the first
 * word is 1 + 8 * slot for a virtual function and the second, the this-adjustment, is 0 here. -1: not such a pointer. */
static inline int nvLayoutPmfSlot(unsigned long long ptr, unsigned long long adj)
{
    if (adj != 0 || (ptr & 7) != 1) return -1;
    const unsigned long long slot = (ptr - 1) / 8;
    return slot <= (unsigned long long)kNvLayoutMaxSlots ? (int)slot : -1;
}
static inline NvLayoutState nvLayoutVerdict(const NvLayoutTally *t, bool optOut)
{
    if (t->sizeBad || t->vtBad) return optOut ? kNvLayoutOverridden : kNvLayoutRefused;
    if (!t->classes) return kNvLayoutUnknown;
    return kNvLayoutOk;
}

/* The verdict as one line: the log line, and the registry property another kext reads. It starts with the state word. */
struct NvLayoutOut { char *p; unsigned cap, at; };
static inline void nvLayoutPutS(NvLayoutOut *o, const char *s)
{
    if (!s || !o->cap) return;
    while (*s && o->at + 1 < o->cap) o->p[o->at++] = *s++;
    o->p[o->at] = 0;
}
static inline void nvLayoutPutN(NvLayoutOut *o, unsigned v, unsigned base)
{
    char d[12]; int n = 0;
    do { d[n++] = "0123456789abcdef"[v % base]; v /= base; } while (v);
    if (base == 16) nvLayoutPutS(o, "0x");
    while (n) { const char c[2] = { d[--n], 0 }; nvLayoutPutS(o, c); }
}
static inline void nvLayoutPutCount(NvLayoutOut *o, unsigned v, const char *one, const char *many)
{
    nvLayoutPutN(o, v, 10); nvLayoutPutS(o, v == 1 ? one : many);
}
static inline void nvLayoutText(char *out, unsigned cap, NvLayoutState state, const NvLayoutTally *t, const char *osBuild, const char *osRelease)
{
    NvLayoutOut o = { out, cap, 0 };
    if (!out || !cap) return;
    out[0] = 0;
    if (state == kNvLayoutNotRun) { nvLayoutPutS(&o, "not run"); return; }
    if (state == kNvLayoutUnknown) nvLayoutPutS(&o, "unknown: no class could be compared");
    else if (state == kNvLayoutOk) {
        nvLayoutPutS(&o, "ok: "); nvLayoutPutCount(&o, t->classes, " class", " classes");
        if (t->calibrated) { nvLayoutPutS(&o, ", "); nvLayoutPutCount(&o, t->vtables, " vtable", " vtables"); }
        else nvLayoutPutS(&o, ", vtables not compared");
    } else {
        nvLayoutPutS(&o, state == kNvLayoutRefused ? "refused: " : "overridden (nvlayout=0): ");
        nvLayoutPutS(&o, t->firstName ? t->firstName : "?");
        if (t->firstKind == kNvLayoutDiffSize) {
            nvLayoutPutS(&o, " is "); nvLayoutPutN(&o, t->firstSeen, 16); nvLayoutPutS(&o, " bytes in this macOS, ");
            nvLayoutPutN(&o, t->firstBuilt, 16); nvLayoutPutS(&o, " in the driver");
        } else {
            nvLayoutPutS(&o, t->firstKind == kNvLayoutDiffVtLong ? " has more than " : " has ");
            nvLayoutPutN(&o, t->firstKind == kNvLayoutDiffVtLong ? t->firstBuilt : t->firstSeen, 10);
            nvLayoutPutS(&o, " virtual functions in this macOS, "); nvLayoutPutN(&o, t->firstBuilt, 10); nvLayoutPutS(&o, " in the driver");
        }
        nvLayoutPutS(&o, " ("); nvLayoutPutCount(&o, t->sizeBad, " size", " sizes"); nvLayoutPutS(&o, ", ");
        nvLayoutPutCount(&o, t->vtBad, " vtable", " vtables"); nvLayoutPutS(&o, " differ of ");
        nvLayoutPutN(&o, t->classes, 10); nvLayoutPutS(&o, ", "); nvLayoutPutN(&o, t->vtables, 10); nvLayoutPutS(&o, ")");
    }
    if (state != kNvLayoutUnknown) {
        if (t->absent) { nvLayoutPutS(&o, ", "); nvLayoutPutN(&o, t->absent, 10); nvLayoutPutS(&o, " not registered"); }
        if (t->superDiff) { nvLayoutPutS(&o, ", "); nvLayoutPutCount(&o, t->superDiff, " base name differs", " base names differ"); }
        if (t->pureLeft) { nvLayoutPutS(&o, ", "); nvLayoutPutCount(&o, t->pureLeft, " pure slot", " pure slots"); }
    }
    if ((osBuild && osBuild[0]) || (osRelease && osRelease[0])) {
        nvLayoutPutS(&o, "; macOS "); nvLayoutPutS(&o, osBuild && osBuild[0] ? osBuild : "?");
        if (osRelease && osRelease[0]) { nvLayoutPutS(&o, " (Darwin "); nvLayoutPutS(&o, osRelease); nvLayoutPutS(&o, ")"); }
    }
}
/* The state a text of nvLayoutText says: what a kext reads back from another kext's property. Anything that is not
 * one of the four texts, a missing property included, is kNvLayoutNotRun. */
static inline bool nvLayoutTextStarts(const char *text, const char *word)
{
    if (!text) return false;
    while (*word) if (*text++ != *word++) return false;
    return *text == ':' || *text == ' ';
}
static inline NvLayoutState nvLayoutTextState(const char *text)
{
    if (nvLayoutTextStarts(text, "ok")) return kNvLayoutOk;
    if (nvLayoutTextStarts(text, "refused")) return kNvLayoutRefused;
    if (nvLayoutTextStarts(text, "overridden")) return kNvLayoutOverridden;
    if (nvLayoutTextStarts(text, "unknown")) return kNvLayoutUnknown;
    return kNvLayoutNotRun;
}
static inline bool nvLayoutTextRefused(const char *text) { return nvLayoutTextState(text) == kNvLayoutRefused; }

#endif
