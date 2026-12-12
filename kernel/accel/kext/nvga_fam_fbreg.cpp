// SPDX-License-Identifier: Apache-2.0
// Provenance: NVGA A8 (docs/NVGA-A8-sala-limpia.md §11), written from the clean-room specification (spec 08 §1-§3,
// 01 §3 step 7.13) and NVGA's own code only.
//
// NVGA A8: late registration of NVGFramebuffer's framebuffers in the family's display machine, the arming after it,
// and the accelerator's enable (spec 08 §1-§3), the kext's side. The head table, the walk with its stops, giving the
// count back and the arming decision are nvga_fam_fbreg_core.c's (host-tested); this file gives them IOKit and the
// family. Mac SDK only, like nvga_gate.cpp: it uses IOKit beyond the family layer.
//
//  - Notification: first publication of NVGFramebuffer (its IOClass, NVGFramebuffer.cpp and its Info.plist), the
//    equivalent of the reference driver's framebuffer class (spec 01 §3 step 7.13). The head is IOFramebuffer's own
//    kIOFBDependentIndex property, 0 when absent (spec 08 §1.1): NVGFramebuffer F1 drives one head and publishes no
//    head property of its own, so today its framebuffer is head 0, the primary.
//  - Arming: root's {"nvga-present": ...} of A5/P8 (nvga_present.cpp), no sysctl (spec 08 §2 levels, NVGA's mapping):
//        level 1   {"nvga-present": {"fbreg": 1}}
//        level 2   {"nvga-present": {"fbreg": 2}}
//        level 3   {"nvga-present": true} (and {"armed": true}, `nvga_ctl present on`): NVGA's arming is its scan-out
//                  gate, persistent since P8; once armed, the hook runs level 3. {"fbreg": 3} arms the same way.
//        level 4   {"nvga-present": {"fbreg": 4}}: as 3. NVGA has no aperture gate to open (D-A4, spec 04 §2: the
//                  aperture is refused by design).
//    MetalPluginName and IOGLBundleName (spec 08 §2 steps 3-4) stay A6's: root publishes them (`nvga_ctl metal on`,
//    nvga_gate.cpp); NVGA keeps no MetalPluginName from its personality, so arming has nothing saved to put back.
//  - enableAccelerator (spec 08 §3): at start (origin "start") and in every displayModeDidChange of NVGA's display
//    machine (origin "displayModeDidChange"); "nvga-enabled-from" and "nvga-enable-count" on the accelerator.
//  - Locks. The registration lock is NVGA's outermost: it is held across found_framebuffer, the family's sweep and the
//    mode change, which take the family's lock themselves (display_mode_will_change, NVGA-A5 §4), so it is never
//    taken with the family's lock held, nor from a family callback (the notification takes it only around the table).
//    Order: registration lock -> family lock -> kapi_lock -> lock. Nothing here calls NVGFramebuffer.
//  - The family's fields. The display machine's framebuffer count and pipe table, and the framebuffer of a pipe, are
//    data members of IOAcceleratorFamily2, which has no dSYM. tools/iofam_fields_asm.py recovers them from the
//    family's code in the build's KDK (the table's family_fields, A8 §11 H7) and kext/gen/iofam2_<build>_fields.h
//    gives them as the macros below. Without them (a build whose table has none), the count reads as unknown,
//    found_framebuffer is never called and nothing is written: registration stops at "count-unknown" (level 3 still
//    delivers the mode change, which touches no table of NVGA's).
#include "nvga_agdc.h"
#include "NVGAccelerator.h"
#include "nvga_fam.h"
#include NVGA_IOFAM_FIELDS_HEADER   // the build of nvga_env.h's NVGA_IOFAM_HEADER (checked below)
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <kern/thread_call.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include "nvga_bootarg.h"
#include <libkern/c++/OSString.h>

#pragma clang diagnostic ignored "-Wdeprecated-declarations"   // IOPCIDevice, as nvga_gate.cpp and NVGRM use it

extern "C" {
#include "nvga_fam_fbreg_core.h"
#include "nvga_core.h"
}

static_assert(NVGA_FBREG_HEADS == NVGA_MAX_HEADS, "one head table for the core and the registration");
static_assert(NVGA_IOR_SUCCESS == kIOReturnSuccess && NVGA_IOR_BAD_ARGUMENT == (uint32_t) kIOReturnBadArgument,
              "IOReturn");

// IOGraphicsAccelerator2::enableAccelerator() [spec 08 §3, I]: sets the accelerator's "enabled" bit, without which
// the family's transactions answer kIOReturnNotReady. Not virtual (not in the slot table), so by its symbol, as
// nvga_surf.cpp reaches lock_busy. The spec names no arguments; its result is not used. build_kext.sh's kmutil
// check proves the symbol on the Mac [H until then].
void nvga_fam_enable_accelerator(void *accel) __asm__("__ZN22IOGraphicsAccelerator217enableAcceleratorEv");

#define NVGA_FBREG_FB_CLASS "NVGFramebuffer"       // NVGFramebuffer's IOClass
#define NVGA_FBREG_INDEX_KEY "IOFBDependentIndex"   // IOFramebuffer.h kIOFBDependentIndexKey

static constexpr bool fr_same(const char *x, const char *y) { return *x == *y && (!*x || fr_same(x + 1, y + 1)); }
static_assert(fr_same(NVGA_IOFAM_FIELDS_BUILD, NVGA_IOFAM_BUILD), "the fields header is the family layer's build");

// Spec 08 §1: the family's fields, from the table (iofam_fields_asm.py), never guessed. Each one with the type the
// reader uses:
//   NVGA_IOFAM_DM_FB_COUNT_OFF   uint32_t, the display machine's framebuffer count (what getFramebufferCount gives)
//   NVGA_IOFAM_DM_PIPES_OFF      IOAccelDisplayPipe *[NVGA_IOFAM_DM_PIPES_N], the machine's pipe table, by position
//   NVGA_IOFAM_PIPE_FB_OFF       IOFramebuffer *, the framebuffer a pipe drives
// All four or none: with the count alone, a NULL pipe could not be seen.
#if defined(NVGA_IOFAM_DM_FB_COUNT_OFF) && defined(NVGA_IOFAM_DM_PIPES_OFF) && defined(NVGA_IOFAM_DM_PIPES_N) && \
    defined(NVGA_IOFAM_PIPE_FB_OFF)
#define NVGA_FBREG_FIELDS 1
static_assert(NVGA_IOFAM_DM_FB_COUNT_OFF % 4 == 0 &&
              NVGA_IOFAM_DM_FB_COUNT_OFF + 4 <= sizeof(IOAccelLegacyDisplayMachine), "count inside the machine");
static_assert(NVGA_IOFAM_DM_PIPES_OFF % 8 == 0 && NVGA_IOFAM_DM_PIPES_N > 0 &&
              NVGA_IOFAM_DM_PIPES_OFF + 8 * NVGA_IOFAM_DM_PIPES_N <= sizeof(IOAccelLegacyDisplayMachine),
              "pipe table inside the machine");
static_assert(NVGA_IOFAM_PIPE_FB_OFF % 8 == 0 && NVGA_IOFAM_PIPE_FB_OFF + 8 <= sizeof(IOAccelLegacyDisplayPipe),
              "framebuffer inside the pipe");
// the table's classes (iofam_fields_asm.py): IOAccelDisplayMachine's and IOAccelDisplayPipe's own parts, no overlap
static_assert(NVGA_IOFAM_DM_FB_COUNT_OFF >= sizeof(IOService) && NVGA_IOFAM_DM_PIPES_OFF >= sizeof(IOService) &&
              NVGA_IOFAM_DM_FB_COUNT_OFF + 4 <= sizeof(IOAccelDisplayMachine) &&
              NVGA_IOFAM_DM_PIPES_OFF + 8 * NVGA_IOFAM_DM_PIPES_N <= sizeof(IOAccelDisplayMachine),
              "count and pipe table in IOAccelDisplayMachine's own part");
static_assert(NVGA_IOFAM_DM_PIPES_OFF + 8 * NVGA_IOFAM_DM_PIPES_N <= NVGA_IOFAM_DM_FB_COUNT_OFF ||
              NVGA_IOFAM_DM_FB_COUNT_OFF + 4 <= NVGA_IOFAM_DM_PIPES_OFF, "the count is not in the pipe table");
static_assert(NVGA_IOFAM_PIPE_FB_OFF >= sizeof(IOService) && NVGA_IOFAM_PIPE_FB_OFF + 8 <= sizeof(IOAccelDisplayPipe),
              "framebuffer in IOAccelDisplayPipe's own part");
#else
#define NVGA_FBREG_FIELDS 0
#endif

static struct {
    IOLock *lock;                    // registration lock (spec 08 §1.2); made once, kept for the kext's life
    NVGAccelerator *a;               // between fbreg_start and fbreg_stop
    IOAccelDisplayMachine *machine;  // the family's display machine (retained), from newDisplayMachine
    IONotifier *notifier;
    bool stopping;
    uint32_t pending_level;          // {"fbreg": 3|4} on its way through NVGA's arming
    struct nvga_fbreg r;             // under lock
} g_fr;
static volatile uint32_t g_enable_count;

static IOLock *fr_lock(void)
{
    IOLock *l = __atomic_load_n(&g_fr.lock, __ATOMIC_ACQUIRE);
    if (l)
        return l;
    IOLock *n = IOLockAlloc();
    if (n && !__atomic_compare_exchange_n(&g_fr.lock, &l, n, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        IOLockFree(n);
        return l;
    }
    return n;
}

// ---- the family, for the core (under the registration lock) ----

static IOAccelDisplayMachine *fr_machine(void *ctx) { return (IOAccelDisplayMachine *) ctx; }

static int op_count(void *ctx, uint32_t *n)
{
#if NVGA_FBREG_FIELDS
    *n = *(volatile uint32_t *) ((uint8_t *) fr_machine(ctx) + NVGA_IOFAM_DM_FB_COUNT_OFF);
    return 0;
#else
    (void) ctx, (void) n;
    return -1;   // TODO(spec 08 §1): no known field
#endif
}

static int op_set_count(void *ctx, uint32_t n)
{
#if NVGA_FBREG_FIELDS
    *(volatile uint32_t *) ((uint8_t *) fr_machine(ctx) + NVGA_IOFAM_DM_FB_COUNT_OFF) = n;
    return 0;
#else
    (void) ctx, (void) n;
    return -1;   // TODO(spec 08 §1): never written blind
#endif
}

static void op_found(void *ctx, void *fb)
{
    fr_machine(ctx)->found_framebuffer((IOFramebuffer *) fb);   // slot 283
}

static int op_pipe_at(void *ctx, uint32_t i, void **pipe)
{
#if NVGA_FBREG_FIELDS
    if (i >= NVGA_IOFAM_DM_PIPES_N)
        return -1;
    *pipe = ((void *volatile *) ((uint8_t *) fr_machine(ctx) + NVGA_IOFAM_DM_PIPES_OFF))[i];
    return 0;
#else
    (void) ctx, (void) i, (void) pipe;
    return -1;   // TODO(spec 08 §1)
#endif
}

static int op_pipe_fb(void *ctx, void *pipe, void **fb)
{
#if NVGA_FBREG_FIELDS
    (void) ctx;
    *fb = *(void *volatile *) ((uint8_t *) pipe + NVGA_IOFAM_PIPE_FB_OFF);
    return 0;
#else
    (void) ctx, (void) pipe, (void) fb;
    return -1;   // TODO(spec 08 §1)
#endif
}

static void op_rescan(void *ctx)
{
    NVGAccelerator *a = g_fr.a;
    IOPCIDevice *pci = a ? OSDynamicCast(IOPCIDevice, a->getProvider()) : nullptr;
    if (pci)
        fr_machine(ctx)->start(pci);   // slot 267: the family's own sweep
    else
        IOLog("NVGA: A8 fbreg: sin IOPCIDevice; el barrido de la familia no se repite\n");
}

// Under the registration lock. IOFramebuffer::getWorkLoop() is NULL until IOFramebuffer::open() made its controller,
// and the family's displayModeDidChange asks the framebuffer for an attribute through that controller: K1 24H241
// 2026-12-11 01:20, nvgfbearly=1 + nvgahold=1 armed before anyone had opened it, page fault at 0x120 in
// IOFramebuffer::getAttributeExt.
static volatile uint32_t g_fr_mc_deferred;   // a mode change waits for the framebuffers to be opened

static bool fr_fbs_open(void)
{
    for (uint32_t h = 0; h < NVGA_FBREG_HEADS; h++) {
        IOService *fb = (IOService *) g_fr.r.slot[h].fb;
        if (fb && (g_fr.r.piped & (1u << h)) && !fb->getWorkLoop())
            return false;
    }
    return true;
}

static void op_mode_change(void *ctx)
{
    if (!fr_fbs_open()) {
        __atomic_store_n(&g_fr_mc_deferred, 1u, __ATOMIC_RELEASE);
        IOLog("NVGA: A8 fbreg: framebuffer sin abrir; el cambio de modo espera a que lo abran\n");
        return;
    }
    __atomic_store_n(&g_fr_mc_deferred, 0u, __ATOMIC_RELEASE);
    fr_machine(ctx)->display_mode_will_change(0);   // slot 281
    fr_machine(ctx)->display_mode_did_change(0);    // slot 282: the new pipes come alive
}

// ---- ioreg ----

static void fr_put(OSDictionary *d, const char *k, uint64_t v)
{
    if (OSNumber *n = OSNumber::withNumber(v, 64)) {
        d->setObject(k, n);
        n->release();
    }
}

static void fr_str(OSDictionary *d, const char *k, const char *v)
{
    if (OSString *s = OSString::withCStringNoCopy(v)) {
        d->setObject(k, s);
        s->release();
    }
}

// "nvga-fbreg": the heads' bits (spec 08 acceptance 1-3: published, registered, piped), the last walk and the counters
static void fr_publish(NVGAccelerator *a, const struct nvga_fbreg *r, bool machine, uint32_t before, uint32_t after)
{
    OSDictionary *d = OSDictionary::withCapacity(32);
    if (!d)
        return;
    uint32_t registered = 0;
    for (uint32_t h = 0; h < NVGA_FBREG_HEADS; h++)
        if (r->slot[h].registered)
            registered |= 1u << h;
    fr_put(d, "heads-published", r->published);
    fr_put(d, "heads-registered", registered);
    fr_put(d, "heads-piped", r->piped);
    fr_put(d, "count-before", before);
    fr_put(d, "count-after", after);
    fr_put(d, "level", r->last_level);
    fr_str(d, "status", nvga_fbreg_status_name(r->last_status));
    d->setObject("armed", r->armed ? kOSBooleanTrue : kOSBooleanFalse);
    d->setObject("poisoned", r->poisoned ? kOSBooleanTrue : kOSBooleanFalse);
    d->setObject("machine", machine ? kOSBooleanTrue : kOSBooleanFalse);
    fr_str(d, "family-fields", NVGA_FBREG_FIELDS ? "known" : "unknown (TODO spec 08 §1)");
    const struct nvga_fbreg_stats *s = &r->st;
    struct { const char *k; uint64_t v; } n[] = {
        { "publications", s->published }, { "out-of-range", s->out_of_range }, { "duplicates", s->duplicates },
        { "again", s->again }, { "walks", s->walks }, { "found-calls", s->found_calls },
        { "registered", s->registered }, { "piped", s->piped }, { "stuck", s->stuck }, { "jumps", s->jumps },
        { "pipe-null", s->pipe_null }, { "rollbacks", s->rollbacks }, { "rollback-refused", s->rollback_refused },
        { "other-fb", s->other_fb }, { "unknown", s->unknown }, { "levels", s->levels },
        { "bad-levels", s->bad_levels }, { "rescans", s->rescans }, { "arms", s->arms },
        { "redeliveries", s->redeliveries },
    };
    for (auto &e : n)
        fr_put(d, e.k, e.v);
    a->setProperty("nvga-fbreg", d);
    d->release();
}

// ---- 0.6.4: boot-arg nvgadesk=1 ----
// WindowServer builds its GPU once, at its own start, and CoreDisplay maps each IOFramebuffer to its display pipe only
// then (23.º K1: "Unable to find display pipe for IOFB service" for a pipe made at `present on`, after WindowServer's
// start; a relogin does not restart it). With nvgadesk=1, NVGFramebuffer's first stored publication arms the display
// and Metal from the kernel, on a thread call (not in the notification), once per boot.

extern "C" boolean_t PE_parse_boot_argn(const char *arg_string, void *arg_ptr, int max_arg);
static volatile uint32_t g_desk_once;

// 0.6.9, as the reference driver's NVRM boot hold (adjustBusy until the display is armed, released by a capped timer otherwise):
// the accelerator stays busy from the first publication until the arm ends, so WindowServer's IOKitWaitQuiet returns
// only then and WindowServer never builds its GPU while the kernel arms it underneath. Released once, by whichever
// comes first: the arm's end on every path, or the cap (nvgaholdcap=<s>, 40..600, default 75: the 60 s wait for
// NVGFramebuffer plus the arm).
static volatile uint32_t g_hold;          // 1 while busy
static NVGAccelerator *g_hold_a;          // retained while held

static void fr_hold_release(const char *why)
{
    uint32_t one = 1;
    if (!__atomic_compare_exchange_n(&g_hold, &one, 0u, false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
        return;
    NVGAccelerator *a = g_hold_a;
    g_hold_a = nullptr;
    if (!a)
        return;
    a->setProperty("nvga-boot-hold", why);
    a->adjustBusy(-1);
    IOLog("NVGA: 0.6.9 boot hold liberado (%s); WindowServer puede arrancar\n", why);
    a->release();
}

static void fr_hold_cap(thread_call_param_t, thread_call_param_t)
{
    fr_hold_release("cap: arming did not end in time");
}

static IOReturn fr_level(NVGAccelerator *a, uint32_t level);

// The mode change an arm left for later (op_mode_change), delivered once the framebuffers are open: asked every 100 ms
// for up to 60 s, then 2 s more, for the controller is there before enableController returns.
static void fr_deliver_deferred(NVGAccelerator *a)
{
    for (unsigned t = 0; t < 600 && !g_fr.stopping && __atomic_load_n(&g_fr_mc_deferred, __ATOMIC_ACQUIRE); t++) {
        IOSleep(100);
        IOLockLock(g_fr.lock);
        const bool open = fr_fbs_open();
        IOLockUnlock(g_fr.lock);
        if (!open)
            continue;
        IOSleep(2000);
        const IOReturn r = fr_level(a, 3);
        IOLog("NVGA: A8 fbreg: cambio de modo aplazado, entregado (%#x)\n", r);
        return;
    }
}

static void fr_desk_call(thread_call_param_t, thread_call_param_t)
{
    NVGAccelerator *a = nullptr;
    IOService *fb = nullptr;
    IOLockLock(g_fr.lock);
    if (!g_fr.stopping && g_fr.a) {
        a = g_fr.a;
        a->retain();
        for (uint32_t h = 0; !fb && h < NVGA_FBREG_HEADS; h++)
            if ((fb = (IOService *) g_fr.r.slot[h].fb))
                fb->retain();
    }
    IOLockUnlock(g_fr.lock);
    if (!a || !fb) {
        if (fb)
            fb->release();
        if (a)
            a->release();
        fr_hold_release("nothing to arm");
        return;
    }
    // 0.6.5 (24.º K1: hard hang ~37 s into the boot with 0.6.4): nothing is armed, no rescan and no mode change reach
    // the family's display machine, until NVGFramebuffer has finished opening its device (its export table answers
    // with it); asked every 100 ms for up to 60 s, then 1 s more. Without it, nvgadesk gives up and arms nothing.
    unsigned t = 0;
    while (t < 600 && !g_fr.stopping &&
           (fb->getProperty("NVGFBScanoutReady") != kOSBooleanTrue || !nvgak::present_table_ready(a, fb))) {
        IOSleep(100);
        t++;
    }
    if (t >= 600 || g_fr.stopping) {
        fb->release();
        IOLog("NVGA: 0.6.5 nvgadesk: NVGFramebuffer sin dispositivo tras 60 s; no se arma nada\n");
        a->setProperty("nvga-desk", "gave up: no NVGFramebuffer device in 60 s");
        a->release();
        fr_hold_release("no NVGFramebuffer device");
        return;
    }
    IOLog("NVGA: K1 nvgadesk: scanout ready after %u ms; register display before Metal\n", t * 100);
    const IOReturn arm = nvgak::present_arm_kernel(a);
    IOLockLock(g_fr.lock);
    const bool ready = !g_fr.stopping && g_fr.a == a && !g_fr.r.poisoned && g_fr.r.armed && g_fr.r.piped != 0;
    IOLockUnlock(g_fr.lock);
    if (arm == kIOReturnSuccess && ready) {
        // As in the working display-backed path: this accelerator is not headless.
        a->removeProperty("NVAccelHeadless");
        nvgak::metal_arm_kernel(a);
        nvga_agdc_publish(fb);   // before the hold's release: IOPresentment asks for it when WindowServer starts
        a->setProperty("nvga-desk", "display registered before Metal (nvgadesk=1)");
    } else {
        IOLog("NVGA: K1 nvgadesk: display registration incomplete (%#x); Metal withheld\n", arm);
        a->setProperty("nvga-desk", "display registration incomplete; Metal withheld");
    }
    fb->release();
    fr_hold_release(arm == kIOReturnSuccess && ready ? "display and Metal armed" : "arming incomplete");
    if (arm == kIOReturnSuccess && ready)
        fr_deliver_deferred(a);   // after the release: only then does anyone open the framebuffer
    a->release();
}

static void fr_desk_maybe(void)
{
    if (!nvga_default_on("nvgadesk"))   // on by default since 11-dic (K1 26th: validated); nvgadesk=0 is the emergency switch
        return;
    uint32_t no = 0;
    if (!__atomic_compare_exchange_n(&g_desk_once, &no, 1u, false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
        return;
    // thread_call_enter returns TRUE when the call was already pending: a fresh call answers FALSE (the 24H241 K1 log
    // said "ya en cola" for the call that then armed the display)
    // Opt-in (nvgahold=1) since its first boot (K1 24H241, 2026-12-10): NVGFramebuffer opens its device only once
    // the registry is quiet (IOFramebuffer::open, "power driver" right after the release), so the hold waited the
    // whole 60 s for a device it was itself keeping closed, and nvgadesk gave up. Kept for a framebuffer that opens
    // inside its own start, as the reference driver's NVRMFB does.
    if (nvga_default_on("nvgahold")) {   // on by default (K1 11-dic: nvgfbearly + nvgahold gave the desktop); nvgahold=0 turns it off
        IOLockLock(g_fr.lock);
        NVGAccelerator *a = g_fr.stopping ? nullptr : g_fr.a;
        if (a)
            a->retain();
        IOLockUnlock(g_fr.lock);
        if (a) {
            uint32_t cap = 75;
            if (PE_parse_boot_argn("nvgaholdcap", &cap, sizeof cap) && (cap < 40 || cap > 600))
                cap = 75;
            if (thread_call_t capc = thread_call_allocate(fr_hold_cap, nullptr)) {
                g_hold_a = a;
                a->adjustBusy(1);
                a->setProperty("nvga-boot-hold", "holding");
                __atomic_store_n(&g_hold, 1u, __ATOMIC_RELEASE);
                uint64_t dl;
                clock_interval_to_deadline(cap, kSecondScale, &dl);
                thread_call_enter_delayed(capc, dl);   // fires once; releases nothing once the arm has
                IOLog("NVGA: 0.6.9 boot hold: WindowServer espera al armado (tope %u s)\n", cap);
            } else {
                a->release();
            }
        }
    }
    thread_call_t c = thread_call_allocate(fr_desk_call, nullptr);
    if (!c) {
        IOLog("NVGA: 0.6.4 nvgadesk: sin memoria para el thread call\n");
        fr_hold_release("no thread call");
    }
    else if (thread_call_enter(c))
        IOLog("NVGA: 0.6.4 nvgadesk: ya en cola\n");
    else
        IOLog("NVGA: 0.6.4 nvgadesk: armando pantalla y Metal desde el kernel\n");
}

// ---- spec 08 §1.1: first publication of an NVGFramebuffer ----

static bool fr_published(void *target, void *ref, IOService *fb, IONotifier *notifier)
{
    if (!fb || !fb->metaCast("IOFramebuffer"))
        return true;
    uint64_t index = 0;
    if (OSNumber *n = OSDynamicCast(OSNumber, fb->getProperty(NVGA_FBREG_INDEX_KEY)))
        index = n->unsigned64BitValue();
    fb->retain();
    struct nvga_fbreg snap;
    bool machine = false;
    uint32_t res = NVGA_FBREG_PUB_NULL;
    NVGAccelerator *a = nullptr;
    IOLockLock(g_fr.lock);
    if (!g_fr.stopping && g_fr.a) {
        res = nvga_fbreg_publish(&g_fr.r, fb, index);
        a = g_fr.a;
        a->retain();
        machine = g_fr.machine != nullptr;
    }
    snap = g_fr.r;
    IOLockUnlock(g_fr.lock);
    if (res != NVGA_FBREG_PUB_STORED)
        fb->release();
    else
        fr_desk_maybe();
    static const char *const what[] = { "guardado", "sin pipe (índice fuera de rango)", "repetido (se queda el primero)",
                                        "ya estaba", "ignorado (parando)" };
    IOLog("NVGA: A8 fbreg: framebuffer %s publicado, cabeza %llu: %s; cabezas publicadas 0x%x\n", fb->getName(),
          index, what[res < 5 ? res : 4], snap.published);
    if (a) {
        fr_publish(a, &snap, machine, 0, 0);
        a->release();
    }
    return true;
}

// ---- spec 08 §1.2 and §2: one level ----

static IOReturn fr_level(NVGAccelerator *a, uint32_t level)
{
    IOLock *l = __atomic_load_n(&g_fr.lock, __ATOMIC_ACQUIRE);
    if (!a || !l)
        return kIOReturnNotReady;
    IOLockLock(l);
    if (g_fr.stopping || g_fr.a != a) {
        IOLockUnlock(l);
        return kIOReturnNotAttached;   // spec 08 §2: without the accelerator, nothing
    }
    struct nvga_fbreg_ops ops = { g_fr.machine, op_count, op_set_count, op_found, op_pipe_at, op_pipe_fb, op_rescan,
                                  op_mode_change };
    const struct nvga_fbreg_result res = nvga_fbreg_level(&g_fr.r, &ops, level, g_fr.machine != nullptr);
    const struct nvga_fbreg snap = g_fr.r;
    const bool machine = g_fr.machine != nullptr;
    IOLockUnlock(l);
    IOLog("NVGA: A8 fbreg: nivel %u: %s, cuenta %u -> %u, cabezas publicadas 0x%x con pipe 0x%x%s%s%s%s%s\n", level,
          nvga_fbreg_status_name(res.status), res.before, res.after, snap.published, snap.piped,
          res.did & NVGA_FBREG_DID_RESCAN ? ", barrido de la familia" : "",
          res.did & NVGA_FBREG_DID_ARM ? ", armado (cambio de modo entregado)" : "",
          res.did & NVGA_FBREG_DID_REDELIVER ? ", cambio de modo entregado otra vez" : "",
          snap.poisoned ? ", ENVENENADO: un pipe NULL quedó en la tabla de la familia" : "",
          res.ior != NVGA_IOR_SUCCESS ? " (nivel fuera de 1..4)" : "");
    fr_publish(a, &snap, machine, res.before, res.after);
    return (IOReturn) res.ior;
}

// ---- entry points (nvga_fam.h) ----

void nvgak::fbreg_machine(NVGAccelerator *a, IOAccelDisplayMachine *machine)
{
    IOLock *l = fr_lock();
    if (!l)
        return;   // no lock, no machine: registration answers no-machine
    if (machine)
        machine->retain();
    IOLockLock(l);
    IOAccelDisplayMachine *old = g_fr.machine;
    g_fr.machine = machine;
    IOLockUnlock(l);
    if (old)
        old->release();
}

void nvgak::fbreg_enable(const char *from)
{
    NVGAccelerator *a = __atomic_load_n(&g_fr.a, __ATOMIC_ACQUIRE);
    if (!a)
        return;   // before fbreg_start (the family's own start) or after fbreg_stop
    nvga_fam_enable_accelerator(a);
    const uint32_t n = __atomic_add_fetch(&g_enable_count, 1u, __ATOMIC_RELAXED);
    a->setProperty("nvga-enabled-from", from);
    a->setProperty("nvga-enable-count", (unsigned long long) n, 32);
}

void nvgak::fbreg_start(NVGAccelerator *a)
{
    IOLock *l = fr_lock();
    if (!l) {
        IOLog("NVGA: A8 fbreg: sin memoria para el lock de registro; sin registro tardío\n");
        return;
    }
    IOLockLock(l);
    for (uint32_t h = 0; h < NVGA_FBREG_HEADS; h++)   // a previous start's leftovers (fbreg_stop let them go)
        if (g_fr.r.slot[h].fb)
            ((IOService *) g_fr.r.slot[h].fb)->release();
    bzero(&g_fr.r, sizeof(g_fr.r));
    g_fr.stopping = false;
    g_fr.pending_level = 0;
    __atomic_store_n(&g_fr.a, a, __ATOMIC_RELEASE);
    const bool machine = g_fr.machine != nullptr;
    const struct nvga_fbreg snap = g_fr.r;
    IOLockUnlock(l);
    nvgak::fbreg_enable("start");   // spec 01 §3 step 7.10
    fr_publish(a, &snap, machine, 0, 0);
    // spec 01 §3 step 7.13: already published framebuffers come at once, through the same handler
    OSDictionary *m = IOService::serviceMatching(NVGA_FBREG_FB_CLASS);
    IONotifier *n = m ? IOService::addMatchingNotification(gIOFirstPublishNotification, m, fr_published, nullptr) : nullptr;
    if (m)
        m->release();
    IOLockLock(l);
    g_fr.notifier = n;
    IOLockUnlock(l);
    IOLog("NVGA: A8 fbreg: %s (máquina de pantalla %s, campos de la familia %s)\n",
          n ? "esperando la publicación de NVGFramebuffer" : "sin notificación: no habrá registro tardío",
          machine ? "sí" : "no", NVGA_FBREG_FIELDS ? "conocidos" : "desconocidos, TODO spec 08 §1");
}

void nvgak::fbreg_stop(NVGAccelerator *a)
{
    IOLock *l = __atomic_load_n(&g_fr.lock, __ATOMIC_ACQUIRE);
    if (!l)
        return;
    IOLockLock(l);
    g_fr.stopping = true;
    IONotifier *n = g_fr.notifier;
    g_fr.notifier = nullptr;
    IOLockUnlock(l);
    fr_hold_release("accelerator stopping");
    if (n) {
        n->disable();   // waits for a handler in flight
        n->remove();
    }
    IOLockLock(l);
    __atomic_store_n(&g_fr.a, (NVGAccelerator *) nullptr, __ATOMIC_RELEASE);
    void *fbs[NVGA_FBREG_HEADS];
    for (uint32_t h = 0; h < NVGA_FBREG_HEADS; h++) {
        fbs[h] = g_fr.r.slot[h].fb;
        g_fr.r.slot[h].fb = nullptr;
    }
    IOAccelDisplayMachine *machine = g_fr.machine;
    g_fr.machine = nullptr;
    IOLockUnlock(l);
    for (uint32_t h = 0; h < NVGA_FBREG_HEADS; h++)
        if (fbs[h])
            ((IOService *) fbs[h])->release();
    if (machine)
        machine->release();
    (void) a;
}

// After NVGA's arming ({"nvga-present": true}, nvga_present.cpp): its scan-out gate is open, so level 3 (or the 4 that
// asked for it)
void nvgak::fbreg_present_armed(NVGAccelerator *a)
{
    IOLock *l = __atomic_load_n(&g_fr.lock, __ATOMIC_ACQUIRE);
    uint32_t level = 3;
    if (l) {
        IOLockLock(l);
        if (g_fr.pending_level)
            level = g_fr.pending_level;
        g_fr.pending_level = 0;
        IOLockUnlock(l);
    }
    (void) fr_level(a, level);
}

// {"nvga-present": {"fbreg": n}} (root, checked by present_set_property before its dictionary is read)
IOReturn nvgak::fbreg_set_property(NVGAccelerator *a, OSObject *value)
{
    OSNumber *n = OSDynamicCast(OSNumber, value);
    if (!n)
        return kIOReturnBadArgument;
    const uint64_t level = n->unsigned64BitValue();
    if (level < 1 || level > 4)
        return kIOReturnBadArgument;
    if (level <= 2)
        return fr_level(a, (uint32_t) level);
    IOLock *l = __atomic_load_n(&g_fr.lock, __ATOMIC_ACQUIRE);
    if (!l)
        return kIOReturnNotReady;
    IOLockLock(l);
    g_fr.pending_level = (uint32_t) level;
    IOLockUnlock(l);
    const IOReturn r = nvgak::present_set_property(a, kOSBooleanTrue);   // arms, and its hook runs this level
    IOLockLock(l);
    g_fr.pending_level = 0;   // the hook took it, or arming failed before it
    IOLockUnlock(l);
    return r;
}
