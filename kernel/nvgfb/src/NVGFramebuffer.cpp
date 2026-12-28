/*
 * NVGFramebuffer: IOFramebuffer over NVIDIA's NVKMS (official nvkms-kapi.h from the selected OGKM release). Phase: one display, its
 * native mode, a CPU-visible scanout buffer in VRAM, hotplug, DPMS, EDID to
 * IODisplay, hardware vblank, gamma (output LUT) and hardware cursor (nvgfb_gc). No acceleration (NVGAccelerator).
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Every nvgfb_* call runs on the framebuffer's work loop (fGate). KAPI callbacks only count and schedule:
 *  - eventCallback: NVKMS worker thread, process context, NVKMS lock NOT held (NVGDisplay, 2026-12-04);
 *  - vblank callback: same thread WITH the NVKMS lock held: never call KAPI from it.
 * Nothing here runs in an interrupt filter.
 */
#include <IOKit/graphics/IOFramebuffer.h>
#include <IOKit/i2c/IOI2CInterface.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOCommandGate.h>
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOPlatformExpert.h>
#include <kern/thread_call.h>
#include <kern/clock.h>
#include <libkern/OSAtomic.h>
#include <libkern/c++/OSBoolean.h>
#include <pexpert/pexpert.h>
#include <sys/sysctl.h>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wsign-conversion"
#pragma clang diagnostic ignored "-Wshorten-64-to-32"
#include "nvgfb_core.h"
#include "nvgfb_gc.h"
#include "nvgfb_hdr.h"
#include "nvgfb_provider.h"
#include "nvgfb_export.h"
#include "nvgau_core.h"
#include "nvrm_audio_match.h"
#include "../../audio/nmhda/nmhda_topology.h"
#include "nvgfb_dtrot.h"
#include "nvgfb_once.h"
#include "../../xnu/include/nvg_ddc.h"
#include <libkern/OSByteOrder.h>
/* IOGraphicsTypesPrivate.h: a detailed timing carries its mode id in its first word (detailedTimingModeID, named
 * __reservedA[0] in the public header); read by offset so either spelling of the SDK builds */
static_assert(offsetof(IODetailedTimingInformationV2, horizontalScaledInset) == 12, "IODetailedTimingInformationV2 layout");
static inline UInt32 dtModeId(const IODetailedTimingInformationV2 &t) { return reinterpret_cast<const UInt32 *>(&t)[0]; }
#pragma clang diagnostic pop

/* IOGraphics' attribute selectors for the per-channel gamma scale (IOGraphicsTypes.h, IOGRAPHICSTYPES_REV 54) */
#define kIORedGammaScaleAttribute_NVGFB   kIOFBRedGammaScaleAttribute
#define kIOGreenGammaScaleAttribute_NVGFB kIOFBGreenGammaScaleAttribute
#define kIOBlueGammaScaleAttribute_NVGFB  kIOFBBlueGammaScaleAttribute

#define FBLOG(fmt, ...) IOLog("NVGFB: " fmt "\n", ##__VA_ARGS__)

static bool nvgfbArgIs1(const char *name)
{
    int v = 0;
    return PE_parse_boot_argn(name, &v, sizeof v) && v == 1;
}
/* validated in K1: on unless the boot-arg is 0 */
static bool nvgfbArgNot0(const char *name)
{
    int v = 1;
    return !(PE_parse_boot_argn(name, &v, sizeof v) && v == 0);
}
/* nvgfbhz: 0 (default) the EDID's preferred mode at boot; 1 the fastest rate NVKMS validated at the native raster;
 * N (2..1000) the fastest at most N Hz there (nvgfb_start_mode) */
static NvU32 nvgfbHz()
{
    /* like the reference: the fastest validated rate at the native raster by default; nvgfbhz=0 native mode as the EDID
     * prefers it, nvgfbhz=N the fastest at or below N Hz */
    int v = 1;
    if (PE_parse_boot_argn("nvgfbhz", &v, sizeof v) && (v < 0 || v > 1000)) v = 1;
    return (NvU32)v;
}
/* a behaviour a K1 has validated: on unless the boot-arg is 0 (the emergency switch) */
static bool nvgfbDefaultOn(const char *name)
{
    int v = 1;
    return !PE_parse_boot_argn(name, &v, sizeof v) || v != 0;
}

/* boot-arg nvgfb=N, a bit mask (boot-args are cut at 255 characters: the 6th K1 boot lost nvgfb that way):
 *   1 start (required), 2 wait for debug.nvgfb_open=1, 4 test pattern. nvgfb=7 = nvgfb=1 nvgfbwait=1 nvgfbpattern=1,
 *   which stay accepted. Any value without bit 0, or above 7, keeps NVGFramebuffer off. */
enum { NVGFB_ARG_ON = 1, NVGFB_ARG_WAIT = 2, NVGFB_ARG_PATTERN = 4 };
static unsigned nvgfbArgs()
{
    int v = 0, k1 = 0;
    /* K1 mode (xnvg >= 1) is enough to turn NVGFramebuffer on; nvgfb=N still selects the debug bits, nvgfb=0 is the emergency switch */
    if (!PE_parse_boot_argn("nvgfb", &v, sizeof v)) v = (PE_parse_boot_argn("xnvg", &k1, sizeof k1) && k1 >= 1) ? NVGFB_ARG_ON : 0;
    if (v < 1 || v > 7 || !(v & NVGFB_ARG_ON)) return 0;
    unsigned f = (unsigned)v;
    if (nvgfbArgIs1("nvgfbwait")) f |= NVGFB_ARG_WAIT;
    if (nvgfbArgIs1("nvgfbpattern")) f |= NVGFB_ARG_PATTERN;
    return f;
}

#define NVGFB_GPU_ID_KEY "nvg-gpu-id"

class NVGFramebuffer : public IOFramebuffer {
    OSDeclareDefaultStructors(NVGFramebuffer)

    struct nvgfb_dev *fD = nullptr;                 /* IOMallocZero, never on a stack */
    struct nvgfb_display *fPending = nullptr;       /* separately allocated once */
    struct NvKmsKapiFunctionsTable fTable = {};
    IOCommandGate *fGate = nullptr;
    thread_call_t fHotplugCall = nullptr, fFlipCall = nullptr, fVblCall = nullptr, fSemCall = nullptr;
    thread_call_t fPollCall = nullptr;              /* K1 boot 15: per-vblank look at the pending flip's notifier */
    volatile SInt64 fSemCallbacks = 0;              /* producer callbacks (RM semaphore surface waiters) received */
    nvgfb_notif_fn fNotif = nullptr;                /* NVGDisplay's notifier reader, NULL with an older NVGDisplay */
    thread_call_t fDiagCall = nullptr;              /* K1 boot 10 (lit, HDMI 800x600 on the OSD, all black): scanout probe */
    SInt64 fDiagVbl0 = 0;
    volatile bool fStopping = false;
    /* thread_call_cancel_wait is not a public KPI (the auxiliary collection refuses it): each scheduled call holds
     * a retain instead, dropped when it runs or when thread_call_cancel removes it, so the object outlives every
     * call; once fStopping is set the calls return without touching KAPI or IOFramebuffer. */
    void kick(thread_call_t c) { if (fStopping || !c) return; retain(); if (thread_call_enter(c)) release(); }
    void uncall(thread_call_t c) { if (c && thread_call_cancel(c)) release(); }
    /* C-144: the cursor, flip-done and semaphore calls, one scheduled or running at a time (nvgfb_once.h). A request
     * while one runs makes it run once more when it ends, so the last position, flip or semaphore is never lost; a
     * source faster than the gate drains never parks more than one thread of the group. */
    volatile uint32_t fCurOnce = 0, fFlipOnce = 0, fSemOnce = 0;
    void kickOnce(thread_call_t c, volatile uint32_t *s) { if (nvgfb_once_arm(s)) kick(c); }
    void againOnce(thread_call_t c, volatile uint32_t *s) { if (nvgfb_once_end(s)) kick(c); }
    volatile UInt32 fSemPending = 0;                /* bit i: display semaphore i to release (F3) */
    volatile SInt32 fFlipEvents = 0;                /* FLIP_OCCURRED on our head's primary layer, not yet consumed */
    volatile SInt32 fHead = -1;                     /* head being driven, read by the callbacks */
    volatile SInt64 fVblCount = 0;
    /* K1 24H241 21:51 (0.6.27 + fb 0.1.10): 'thread_call group high reached max thread cap (500): blocked: 499' 65 s into the boot. A
     * thread call that is already running is queued again by thread_call_enter and runs on another thread, so with vblFire or pollFire
     * blocked behind a gate someone else holds, every vblank (60 a second) parked one more thread until the kernel panicked. One of each
     * at a time: a vblank that finds the last one still running is dropped (the next one is 16 ms away). */
    volatile UInt32 fVblBusy = 0, fPollBusy = 0;
    volatile SInt64 fVblDropped = 0, fPollDropped = 0;
    volatile bool fVblReg = false;   /* a handler is registered (fVblProc set); read without the lock by the vblank callback */
    volatile SInt64 fVblDelivered = 0, fVblRegs = 0, fVblStates = 0;   /* ioreg: did the vblank reach IOFramebuffer's client (K1 24H241 14:59: apps stopped refreshing) */
    volatile UInt64 fVblStampNs = 0;
    struct NvKmsKapiVblankIntrCallback *fVblCb = nullptr;
    bool fOpened = false, fLit = false;
    unsigned fPixelRejectLogs = 0;
    unsigned fDtLogs = 0;
    uint64_t fHotplugDeadline = 0;  /* first observation, never renewed by an uncertain probe */
    struct nvgfb_hp fHP = {};       /* gate only */
    IOLock *fConnLock = nullptr;
    IOLock *fMemLock = nullptr;   /* nvgfb_memory_rm vs. the device closing: not the gate (see nvgfb_memory_rm) */
    bool fConnOwed = false;
    unsigned fNotReadyLogs = 0;                     /* K1 boot 23: answers with no display, logged a few times */
    void logNotReady(const char *who);
    unsigned long fPowerState = 2;   /* last kIOPowerAttribute value (IOFramebuffer starts usable) */
    bool fSysSlept = false;         /* handleEvent(WillSleep) sent: the next leave of state 0 owes DidWake */
    bool fPMWoken = false;   /* IOFramebuffer has reached wake (2) once: doze before that is boot, not display sleep */
    bool fWait = false;                        /* nvgfb&2: no framebuffer (and no GPU open) until debug.nvgfb_open=1 */
    volatile bool fOpenWanted = false;
    bool fFbStarted = false;                   /* IOFramebuffer::start ran: we are registered with IOGraphics */
    IOLock *fStartLock = nullptr;              /* the deferred IOFramebuffer::start (wait mode) vs. stop */
    void publishDeferred();
    struct nvgau_ports *fAudio = nullptr;           /* display audio per connector (kernel/audio), allocated on first use */
    void publishAudio();                            /* after every enumeration: ELD per HDMI/DP connector, registry line */
    void publishEdid();                             /* after every enumeration: the active display's EDID as NVKMS read it */
    UInt32 fEdidRereads = 0;                        /* re-reads asked for while that EDID is malformed */
    thread_call_t fAudCall = nullptr;               /* nvgfb_audio.inc */
    uint8_t fAudCodec[4] = {};
    bool fAudValid = false, fAudExact = false;
    unsigned fAudTries = 0;
    void audioRetry(uint32_t ms);
    bool associateAudio(OSData *topology);
    static void audioFire(thread_call_param_t p, thread_call_param_t);
    /* gamma and hardware cursor (nvgfb_gc.h). fGc is allocated once and attached after every nvgfb_open. The cursor
     * position is recorded under fCurLock from any context and sent from fCurCall on the work loop, never from the
     * caller's thread: a move must not wait for the gate or for NVKMS. */
    struct nvgfb_gc *fGc = nullptr;
    IOSimpleLock *fCurLock = nullptr;
    thread_call_t fCurCall = nullptr;
    SInt32 fCurX = 0, fCurY = 0;
    bool fCurVis = false, fCurSent = false;
    bool fNoGamma = true, fNoCursor = true;         /* gamma: boot-arg nvgfbgamma=1; cursor: on unless nvgfbcursor=0 */
    bool fVrrArg = false;                           /* boot-arg nvgfbvrr=1: variable refresh is offered to IOGraphics */
    int fHidpiArg = 0;   /* boot-arg nvgfbhidpi (with nvgfbxform): 1 HiDPI desktops, 0 none, -1 by the panel */
    bool hidpiOn(const struct nvgfb_display *p) const
    {
        if (fHidpiArg >= 0) return fHidpiArg == 1;
        if (!p || p->native >= p->nmodes) return false;
        const struct nvgfb_mode *m = &p->modes[p->native];
        return nvgfb_hidpi_wanted(m->width, (uint32_t)m->kmode.timings.widthMM) != 0;
    }
    bool fXformArg = false;                         /* boot-arg nvgfbxform=1: rotation composited by WindowServer (nvgfb_dtrot.h) */
    /* rotated detailed timings CoreDisplay proposed and this driver took (setDetailedTimings). The head scans the
     * raster mode they are built on, unrotated; WindowServer turns the desktop into it. The base mode is matched again
     * at each use (nvgfb_dtrot_verdict), so a hotplug that changes the mode list cannot leave a stale index. */
    /* 512 as in the reference: with nvgfbhidpi=1 macOS offers 36 timings; 32 left four modes listed in
     * kIOFBDetailedTimingsKey that getPixelInformation then refused (System Settings > Displays never loaded) */
    enum { kNVGFBMaxDt = 512 };
    IODetailedTimingInformationV2 fDt[kNVGFBMaxDt];
    NvU32 fNDt = 0;
    IODisplayModeID fCurDtId = 0;                   /* the rotated timing on the head, 0: a plain mode */
    int dtSlot(IODisplayModeID id) const;
    /* HDR10 modes: one per native-raster mode, id NVGFB_HDR_ID + its index, same timing with dynamicRange HDR10.
     * CoreDisplay offers HDR when such a second mode exists. */
    bool hdrListed(const struct nvgfb_display *p, NvU32 i) const;
    NvU32 hdrModeBase(IODisplayModeID id) const;    /* its index, NVGFB_NO_INDEX for any other id */
    UInt32 fXform = 0;                              /* IOFBTransform's rotation bits as IOGraphics last stored them */
    bool fFamilyTurns = false;                      /* stored in the low nibble: IOFramebuffer turns the cursor */
    bool fRotSizesOurs = false;                     /* the display's scale-resolutions were put there by us */
    bool publishRotatedSizes();                     /* false: the display (AppleDisplay) is not there yet */
    thread_call_t fRotCall = nullptr;               /* retries the publication while IOGraphics rebuilds the display */
    thread_call_t fWakeCall = nullptr;              /* F2: the head again after a wake the display stack refused */
    UInt32 fWakeTries = 0;
    UInt32 fBootLooks = 0;                          /* F3: rescans after an enable that found no display */
    bool fEverLit = false;
    void bootLookAgain() {
        if (fBootLooks >= 6 || !fHotplugCall || fStopping) return;
        fBootLooks++;
        uint64_t dl; clock_interval_to_deadline(3000, kMillisecondScale, &dl);
        retain(); if (thread_call_enter_delayed(fHotplugCall, dl)) release();
    }
    static void wakeFire(thread_call_param_t p, thread_call_param_t);
    static IOReturn gWakeRetry(OSObject *o, void *, void *, void *, void *);
    void wakeRetryArm();
    unsigned fRotTries = 0;
    bool fRotProbed = true;                         /* the re-probe after a publication was asked (once per change) */
    static void rotFire(thread_call_param_t p, thread_call_param_t);
    NvU32 dtBase(const IODetailedTimingInformationV2 &t, const char **why) const;
    bool fHdrArg = false;                           /* boot-arg nvgfbhdr=1: HDR10 metadata (kIOFBHDRMetaDataAttribute) lights ST 2084 */
    static IOReturn gHdr(OSObject *o, void *md, void *, void *, void *);
    bool fHdrSink = false, fHdrByMode = false;      /* the sink takes PQ; HDR came on with an HDR10 timing */
    void hdrFromMode(bool on);
    UInt32 fGammaScale[3] = { 0x10000, 0x10000, 0x10000 };   /* red, green, blue gamma scale (16.16), 1.0 until WindowServer sets one */
    static IOReturn gVrr(OSObject *o, void *on, void *, void *, void *);
    static void curFire(thread_call_param_t p, thread_call_param_t);
    static IOReturn gCursor(OSObject *o, void *, void *, void *, void *);
    static IOReturn gGamma(OSObject *o, void *args, void *, void *, void *);
    static IOReturn gCursorImage(OSObject *o, void *args, void *, void *, void *);
    IOReturn applyGamma(UInt32 channels, UInt32 count, UInt32 width, void *data);
    bool cursorCapable() const;
    IODeviceMemory *fAperture = nullptr;            /* BAR1 range of the front buffer */
    struct NvKmsKapiMemory *fApertureMem = nullptr; /* holds one fDisp.mem_bar1 reference until releaseAperture */

    IOFBInterruptProc fVblProc = nullptr;  OSObject *fVblTarget = nullptr;  void *fVblRef = nullptr;  bool fVblOn = false;
    IOFBInterruptProc fConnProc = nullptr; OSObject *fConnTarget = nullptr; void *fConnRef = nullptr; bool fConnOn = false;

    struct nvgfb_display_ptrs fDisp = {};          /* NVGDisplay's entry points, from the nub */

    /* callbacks (C linkage targets) */
    static void kapiEvent(const struct NvKmsKapiEvent *e);
    static void kapiVblank(NvU64 data, NvU64 timestamp);
    static void hotplugFire(thread_call_param_t p, thread_call_param_t);
    static void flipFire(thread_call_param_t p, thread_call_param_t);
    static void vblFire(thread_call_param_t p, thread_call_param_t);
    static void semFire(thread_call_param_t p, thread_call_param_t);
    static void semDefer(void *ctx, NvU32 sem_index);
    static void pollFire(thread_call_param_t p, thread_call_param_t);
    static IOReturn gPoll(OSObject *o, void *, void *, void *, void *);
    void publishFlipStats();
    static IOReturn gSem(OSObject *o, void *, void *, void *, void *);
    void closeDevice();

public:   /* F3 exports (nvgfb_export.h) run these on the gate */
    static IOReturn gFlipExt(OSObject *o, void *args, void *, void *, void *);
    static IOReturn gForget(OSObject *o, void *mem, void *, void *, void *);
    static IOReturn gCancel(OSObject *o, void *head, void *, void *, void *);
    static IOReturn gMemRM(OSObject *o, void *args, void *, void *, void *);
    static IOReturn gHeadInfo(OSObject *o, void *args, void *, void *, void *);
    /* The head's size for NVGAccelerator, read without the gate: its present thread must never wait on the controller
     * work loop, which WindowServer holds across a mode change while it waits for that very thread (K1 24H241 13:35:
     * WindowServer hung changing the refresh rate, NVGAccelerator's ps_refresh_head blocked in nvgfb_head_info). The
     * gate's side writes it (snapHead, a sequence lock); the reader takes the last complete one. */
    struct HeadSnap { volatile uint32_t gen; uint32_t head, w, h, pitch_align; uint64_t formats; int result; };
    HeadSnap fSnap = {};
    void snapHead();
    struct SnapOnExit { NVGFramebuffer *f; ~SnapOnExit() { f->snapHead(); } };
    /* NVGFB_EXPORT_PTRS_FN: the export table for a client that does not link against us (nvgfb_export.h) */
    IOReturn callPlatformFunction(const OSSymbol *functionName, bool waitForFunction,
                                  void *p1, void *p2, void *p3, void *p4) APPLE_KEXT_OVERRIDE;
    IOCommandGate *gate() const { return fGate; }
    struct nvgfb_dev *core() const { return fD; }
    const struct NvKmsKapiFunctionsTable *table() const { return &fTable; }
    bool opened() const { return fOpened; }
    IOLock *memLock() const { return fMemLock; }
    static int sysctlOpen(struct sysctl_oid *oidp, void *arg1, int arg2, struct sysctl_req *req);
private:

    /* gated bodies */
    static IOReturn gEnable(OSObject *o, void *, void *, void *, void *);
    static IOReturn gHotplug(OSObject *o, void *, void *, void *, void *);
    static IOReturn gFlipDone(OSObject *o, void *, void *, void *, void *);
    static IOReturn gSetMode(OSObject *o, void *mode, void *, void *, void *);
    static IOReturn gPower(OSObject *o, void *st, void *, void *, void *);
    static IOReturn gSysSleep(OSObject *o, void *wake, void *ok, void *, void *);
    static IOReturn gEdid(OSObject *o, void *args, void *, void *, void *);
    static IOReturn gDiag(OSObject *o, void *, void *, void *, void *);
    static void diagFire(thread_call_param_t p, thread_call_param_t);
    void scanoutProbe(const char *when);
    bool fPMInit = false;
    void initForPM();

    bool getTable(IOService *provider);
    bool ensureGate();
    void notifyConnection(bool changed);
    template<class F> IOReturn readGated(F fn) {
        if (!fGate || fStopping) return kIOReturnNotReady;
        return fGate->runAction([](OSObject *, void *p, void *, void *, void *) -> IOReturn {
            return (*static_cast<F *>(p))();
        }, &fn);
    }
    IOReturn lightMode(NvU32 di, NvU32 mi);
    bool publishAperture();
    void releaseAperture();
    void clearFront();
    bool paintBootScreen(void *va, NvU32 pitch, NvU32 w, NvU32 h, NvU32 rows);
    void vblankRegister();
    void vblankUnregister();
    const struct nvgfb_display *activeDisplay() const;
    NvU32 modeIndex(IODisplayModeID id) const;

public:
    using IOFramebuffer::setProperty;
    /* IOGraphics stores the rotation the user picked in IOFBTransform (setTransform) before it probes again: that is when
     * CoreDisplay must find the turned sizes, or it lays a portrait desktop unturned in the middle of the raster
     * (K1 13-dic: two side bars, desktop upright in the centre) */
    bool setProperty(const OSSymbol *key, OSObject *value) override {
        if (fXformArg && key && key->isEqualTo("IOFBTransform")) {
            OSNumber *n = OSDynamicCast(OSNumber, value);
            const UInt64 v = n ? n->unsigned64BitValue() : 0;
            const UInt32 t = (UInt32)((v & 0xf) | ((v >> 4) & 0xf));
            fFamilyTurns = (v & 0xf) != 0;
            /* CoreDisplay builds rotated timings (scaled sizes swapped, scaler flags set) only when IOFBTransform holds
             * the scaler's rotation bits (kIOScaleRotateFlags, 0xf0), as IONDRVFramebuffer publishes them; IOGraphics
             * stores the user's choice in the low nibble (kIOFBRotateFlags), which CoreDisplay takes as "rotate in
             * software" (K1 14-dic: every timing it proposed while rotated had flags 0x0 and the desktop came out
             * upright in the middle). The family keeps its own copy (cursor transform) in the low nibble. */
            if (v & 0xf) {
                OSNumber *s = OSNumber::withNumber((v & ~0xffull) | ((UInt64)(v & 0xf) << 4), 64);
                bool r = s ? IOFramebuffer::setProperty(key, s) : IOFramebuffer::setProperty(key, value);
                if (s) s->release();
                xformChanged(t);
                return r;
            }
            const bool r = IOFramebuffer::setProperty(key, value);
            xformChanged(t);
            return r;
        }
        return IOFramebuffer::setProperty(key, value);
    }
    IOReturn requestProbe(IOOptionBits options) override {
        return IOFramebuffer::requestProbe(fXformArg ? (IOOptionBits)nvgfb_probe_options((uint32_t)options) : options);
    }
    void xformChanged(UInt32 t) {
        {
            if (t != fXform && fRotCall) {
                /* stored while IOGraphics handles the connection change, when display0/AppleDisplay are being
                 * replaced (K1 14-dic: "no entry with IODisplayAttributes"): publish once the new display is there */
                fXform = t; fRotTries = 0; fRotProbed = false;
                /* timings of the other orientation are gone with it, as in the reference (fNDT = 0): CoreDisplay kept
                 * the rotated timing on the head after a turn back to 0 (K1 14-dic 0646: still 1080x1920 until a
                 * second request) because getDisplayModes still listed it */
                readGated([&]() -> IOReturn {
                    NvU32 k = 0;
                    for (NvU32 i = 0; i < fNDt; i++)
                        if ((fDt[i].scalerFlags & kIOScaleRotateFlags) == (t << 4)) fDt[k++] = fDt[i];
                    fNDt = k;
                    if (fCurDtId && dtSlot(fCurDtId) < 0 && hdrModeBase(fCurDtId) == NVGFB_NO_INDEX) fCurDtId = 0;
                    return kIOReturnSuccess;
                });
                uint64_t dl; clock_interval_to_deadline(250, kMillisecondScale, &dl);
                retain(); if (thread_call_enter_delayed(fRotCall, dl)) release();
            }
        }
    }
    IOReturn validateDetailedTiming(void *description, IOByteCount size) override;
    IOReturn setDetailedTimings(OSArray *array) override;
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    void free() override;

    IOReturn enableController() override;
    unsigned long maxCapabilityForDomainState(IOPMPowerFlags domainState) override;
    unsigned long initialPowerStateForDomainState(IOPMPowerFlags domainState) override;
    unsigned long powerStateForDomainState(IOPMPowerFlags domainState) override;
    bool isConsoleDevice() override { return false; }
    const char *getPixelFormats() override;
    IOItemCount getDisplayModeCount() override;
    IOReturn getDisplayModes(IODisplayModeID *all) override;
    IOReturn getInformationForDisplayMode(IODisplayModeID mode, IODisplayModeInformation *info) override;
    UInt64 getPixelFormatsForDisplayMode(IODisplayModeID, IOIndex) override { return 0; }
    IOReturn getPixelInformation(IODisplayModeID mode, IOIndex depth, IOPixelAperture ap, IOPixelInformation *pi) override;
    IOReturn getCurrentDisplayMode(IODisplayModeID *mode, IOIndex *depth) override;
    IOReturn getStartupDisplayMode(IODisplayModeID *mode, IOIndex *depth) override;
    IOReturn setDisplayMode(IODisplayModeID mode, IOIndex depth) override;
    IOReturn getTimingInfoForDisplayMode(IODisplayModeID mode, IOTimingInformation *info) override;
    IODeviceMemory *getApertureRange(IOPixelAperture ap) override;
    IODeviceMemory *getVRAMRange() override;
    IOItemCount getConnectionCount() override { return 1; }
    IOReturn getAttribute(IOSelect a, uintptr_t *v) override;
    IOReturn message(UInt32 type, IOService *provider, void *argument) override;
    IOReturn setAttribute(IOSelect a, uintptr_t v) override;
    IOReturn setGammaTable(UInt32 ch, UInt32 n, UInt32 w, void *d) override { return applyGamma(ch, n, w, d); }
    IOReturn setGammaTable(UInt32 ch, UInt32 n, UInt32 w, void *d, bool) override { return applyGamma(ch, n, w, d); }
    IOReturn setCursorImage(void *cursorImage) override;
    IOReturn setCursorState(SInt32 x, SInt32 y, bool visible) override;
    IOReturn getAttributeForConnection(IOIndex c, IOSelect a, uintptr_t *v) override;
    IOReturn setAttributeForConnection(IOIndex c, IOSelect a, uintptr_t v) override;
    IOReturn getAppleSense(IOIndex, UInt32 *, UInt32 *, UInt32 *, UInt32 *) override { return kIOReturnUnsupported; }
    bool hasDDCConnect(IOIndex c) override;
    IOReturn getDDCBlock(IOIndex c, UInt32 block, IOSelect type, IOOptionBits opt, UInt8 *data, IOByteCount *len) override;
    /* DDC/CI (audit PB13): one I2C bus per framebuffer, transfers done by the RM through XnuNvgRM (nvg_ddc.h) */
    IOReturn doI2CRequest(UInt32 bus, struct IOI2CBusTiming *timing, struct IOI2CRequest *request) override;
    bool fDdc = false;
    void publishDdcBus();
    IOReturn ddcTransfer(unsigned op, unsigned addr7, UInt8 *data, unsigned len);
    static IOReturn gDdcTarget(OSObject *o, void *gpu, void *display, void *, void *);
    IOReturn registerForInterruptType(IOSelect type, IOFBInterruptProc proc, OSObject *target, void *ref, void **iref) override;
    IOReturn unregisterInterrupt(void *iref) override;
    IOReturn setInterruptState(void *iref, UInt32 state) override;
};

OSDefineMetaClassAndStructors(NVGFramebuffer, IOFramebuffer)

// The class IOKit creates (Info.plist IOClass). CoreDisplay (24H241, GetGPUVendorForFramebufferService) reads the GPU
// vendor from the framebuffer's class name: without "Intel", "AMD", "AppleParavirt" or "NVDA" in it, it never uses
// IOPresentment and the frames stay on the legacy surface path (black screen). The reference driver's is NVRMNVDAFramebuffer.
// Matching by "NVGFramebuffer" still finds it, as its superclass.
class NVGNVDAFramebuffer : public NVGFramebuffer {
    OSDeclareDefaultStructors(NVGNVDAFramebuffer)
};
OSDefineMetaClassAndStructors(NVGNVDAFramebuffer, NVGFramebuffer)

static void nvgfbWaitRegister(NVGFramebuffer *fb);
static void nvgfbWaitUnregister(NVGFramebuffer *fb);

/*
 * NVGFramebufferClaim (target only). It participates only in the explicitly selected independent K1 profile
 * (xnvg=1, nvgfb=1), and owns the NVIDIA display function's IOFramebuffer match category before NVGFramebuffer starts.
 * This keeps firmware framebuffer publication from competing with the RM-owned BAR1 aperture. Normal boots and K1
 * boots without NVGFramebuffer selected are unaffected.
 */
static bool nvgfbK1Boot()
{
    return (nvgfbArgs() & NVGFB_ARG_ON) && nvgfbArgIs1("xnvg");
}
class NVGFramebufferClaim : public IOService {
    OSDeclareDefaultStructors(NVGFramebufferClaim)
public:
    IOService *probe(IOService *provider, SInt32 *score) override
    {
        if (!nvgfbK1Boot()) return nullptr;
        return IOService::probe(provider, score) ? this : nullptr;
    }
    bool start(IOService *provider) override
    {
        if (!IOService::start(provider)) return false;
        IOLog("NVGFB: K1 boot: holding %s's framebuffer category (NVGFramebuffer is the only framebuffer on the RM's BAR1)\n",
              provider->getName());
        return true;
    }
};
OSDefineMetaClassAndStructors(NVGFramebufferClaim, IOService)

#include "nvgfb_life.inc"   // provider and life cycle
#include "nvgfb_kapi.inc"   // KAPI callbacks
#include "nvgfb_export.inc"   // nvgfbwait=1 and the exports for NVGAccelerator
#include "nvgfb_bringup.inc"   // bring-up
#include "nvgfb_modes.inc"   // modes
#include "nvgfb_power.inc"   // memory, attributes and power
#include "nvgfb_cursor.inc"   // gamma and hardware cursor
#include "nvgfb_ddc.inc"   // DDC/CI and interrupts
