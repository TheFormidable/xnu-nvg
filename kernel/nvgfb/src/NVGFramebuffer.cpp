/*
 * NVGFramebuffer: IOFramebuffer over NVIDIA's NVKMS (official nvkms-kapi.h from the selected OGKM release). Phase: one display, its
 * native mode, a CPU-visible scanout buffer in VRAM, hotplug, DPMS, EDID to
 * IODisplay, hardware vblank, gamma (output LUT) and hardware cursor (nvgfb_gc). No acceleration (NVGAccelerator).
 * SPDX-License-Identifier: Apache-2.0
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
    UInt32 fXform = 0;                              /* IOFBTransform's rotation bits as IOGraphics last stored them */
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
                    if (fCurDtId && dtSlot(fCurDtId) < 0) fCurDtId = 0;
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

/* ---- provider ------------------------------------------------------------------------------------------------ */

bool NVGFramebuffer::getTable(IOService *provider)
{
    OSNumber *abi = OSDynamicCast(OSNumber, provider->getProperty("nvg-display-abi"));
    if (!abi || abi->unsigned32BitValue() != NVGFB_DISPLAY_ABI) { FBLOG("NVGDisplayDevice ABI mismatch"); return false; }
    struct nvgfb_display_ptrs p = {};
    p.abi = NVGFB_DISPLAY_ABI;
    const OSSymbol *fn = OSSymbol::withCString(NVGFB_DISPLAY_PTRS_FN);
    IOReturn r = fn ? provider->callPlatformFunction(fn, false, &p, nullptr, nullptr, nullptr) : kIOReturnNoMemory;
    if (fn) fn->release();
    if (r != kIOReturnSuccess || !p.get_functions_table || !p.mem_bar1 || !p.mem_bar1_put) {
        FBLOG(NVGFB_DISPLAY_PTRS_FN " 0x%x", r); return false;
    }
    fDisp = p;
    {   /* optional (NVGDisplay with nvgDisplayFlipNotifier): the flip's completion notifier as a second witness */
        struct nvgfb_display_flip_notifier n = {};
        n.abi = NVGFB_DISPLAY_FLIP_NOTIFIER_ABI;
        const OSSymbol *nf = OSSymbol::withCString(NVGFB_DISPLAY_FLIP_NOTIFIER_FN);
        IOReturn nr = nf ? provider->callPlatformFunction(nf, false, &n, nullptr, nullptr, nullptr) : kIOReturnNoMemory;
        if (nf) nf->release();
        fNotif = (nr == kIOReturnSuccess && n.fn) ? (nvgfb_notif_fn)n.fn : nullptr;
    }
    fTable.versionString = NVGFB_KAPI_VERSION;
    if (!fDisp.get_functions_table(&fTable)) {
        FBLOG("nvKmsKapiGetFunctionsTable refused: NVGDisplay is %s, NVGFramebuffer wants " NVGFB_KAPI_VERSION,
              fTable.versionString ? fTable.versionString : "?");
        return false;
    }
    return true;
}

/* The gate lives on the controller work loop IOGraphics already serialises us on (runAction nests on it).
 * IOFramebuffer::getWorkLoop() is NULL until IOFramebuffer::open() creates the IOFBController, i.e. always during
 * start(): the gate is created lazily, from enableController (open) or from the first request that needs it. Two
 * racing creators (open vs. the sysctl's thread call) agree on one gate: the loser takes its copy off again. */
bool NVGFramebuffer::ensureGate()
{
    if (fGate) return true;
    IOWorkLoop *wl = getWorkLoop();
    if (!wl) return false;
    IOCommandGate *g = IOCommandGate::commandGate(this);
    if (!g) return false;
    if (wl->addEventSource(g) != kIOReturnSuccess) { g->release(); return false; }
    if (!OSCompareAndSwapPtr(nullptr, g, (void *volatile *)&fGate)) { wl->removeEventSource(g); g->release(); }
    return true;
}

/* ---- life cycle ---------------------------------------------------------------------------------------------- */

bool NVGFramebuffer::start(IOService *provider)
{
    const unsigned args = nvgfbArgs();
    if (!(args & NVGFB_ARG_ON)) {
        IOLog("NVGFB: boot-arg nvgfb (1|2|4) absent: not starting\n");   /* the normal boot never sets it */
        return false;
    }
    fD = (struct nvgfb_dev *)IOMallocZero(sizeof *fD);
    if (!fD) return false;
    /* DSR (nvgfb_add_dsr) is not offered: NVKMS refused both 1.5x and 2x at validation (K1 13-dic, RTX 5050); the
     * window's downscale through KAPI is not enough, real DSR scales in the head's viewport, which KAPI does not expose */
    if (nvgfbArgIs1("nvgfbdsr")) FBLOG("nvgfbdsr=1 ignored: NVKMS refuses the scaled modes through KAPI");
    fPending = (struct nvgfb_display *)IOMallocZero(sizeof *fPending * NVGFB_MAX_DISPLAYS);
    fConnLock = IOLockAlloc();
    fMemLock = IOLockAlloc();
    if (!fPending || !fConnLock || !fMemLock) return false;
    FBLOG("storage: device %llu bytes, display scratch %llu bytes",
          (unsigned long long)sizeof *fD, (unsigned long long)(sizeof *fPending * NVGFB_MAX_DISPLAYS));
    if (!getTable(provider)) return false;
    enum nvgfb_status s = nvgfb_check_table(&fTable);
    if (s != NVGFB_OK) { FBLOG("KAPI table: %s", nvgfb_status_name(s)); return false; }
    fHotplugCall = thread_call_allocate(hotplugFire, this);
    fFlipCall = thread_call_allocate(flipFire, this);
    fVblCall = thread_call_allocate(vblFire, this);
    fSemCall = thread_call_allocate(semFire, this);
    fDiagCall = thread_call_allocate(diagFire, this);
    fPollCall = thread_call_allocate(pollFire, this);
    if (!fHotplugCall || !fFlipCall || !fVblCall || !fSemCall || !fDiagCall || !fPollCall) return false;
    fStartLock = IOLockAlloc();
    if (!fStartLock) return false;
    /* gamma is opt-in until a K1 has run it: boot-arg nvgfbgamma=1. The hardware cursor is on (nvgfbcursor=0 turns it
     * off): the software cursor is drawn into the boot surface, which the screen no longer scans out once the display
     * pipe flips its own surfaces (K1 12-11 03:14: no pointer). */
    fNoGamma = !nvgfbArgNot0("nvgfbgamma");   /* on since the K1s of 15-17 dic; nvgfbgamma=0 turns it off */
    int cursorArg = 1;
    fNoCursor = PE_parse_boot_argn("nvgfbcursor", &cursorArg, sizeof cursorArg) && cursorArg == 0;
    fVrrArg = nvgfbArgIs1("nvgfbvrr");
    fXformArg = nvgfbArgNot0("nvgfbxform");
    { int v = -1; fHidpiArg = fXformArg ? (PE_parse_boot_argn("nvgfbhidpi", &v, sizeof v) ? (v == 1 ? 1 : 0) : -1) : 0; }
    fHdrArg = nvgfbArgIs1("nvgfbhdr");   /* off until it has been seen on a screen */
    fCurLock = IOSimpleLockAlloc();
    fCurCall = thread_call_allocate(curFire, this);
    fRotCall = thread_call_allocate(rotFire, this);
    fWakeCall = thread_call_allocate(wakeFire, this);
    fAudCall = thread_call_allocate(audioFire, this);
    if (!fCurLock || !fCurCall) fNoCursor = true;   /* no cursor thread: the software cursor does the work */
    fWait = (args & NVGFB_ARG_WAIT) != 0;
    FBLOG("boot-arg nvgfb=%u (wait %d, pattern %d)", args, fWait, (args & NVGFB_ARG_PATTERN) != 0);
    OSNumber *gid = OSDynamicCast(OSNumber, provider->getProperty(NVGFB_GPU_ID_KEY));
    if (fWait) {
        /* Wait mode publishes no framebuffer at all until the sysctl: a registered IOFramebuffer without an aperture
         * makes WindowServer fail MemoryMapFramebuffer (0xe00002c2) and abort in CGXMappedDisplayStart (K1 boot 9).
         * IOService::start only (IOFramebuffer::start runs later, from publishDeferred). */
        if (!IOService::start(provider)) return false;
        nvgfbWaitRegister(this);
        FBLOG("attached to %s (gpu 0x%x): no framebuffer until sysctl debug.nvgfb_open=1",
              provider->getName(), gid ? gid->unsigned32BitValue() : 0u);
        return true;
    }
    /* IOFramebuffer::start registers us and puts us on IOGraphics' started-framebuffer list, which only
     * IOFramebuffer::stop takes us off: nothing after it may fail. (K1 boot 6: a failing ensureGate here made start
     * return false after registration; IOKit detached us without stop, WindowServer then opened the provider-less
     * framebuffer and IOFramebuffer::open panicked on getProvider()->setProperty.) Everything fallible is above. */
    /* K1 boot 23 (Metal): WindowServer runs before this kext (auxKC) starts and the GPU open takes ~14 s, so CoreDisplay
     * met a registered framebuffer with no display ("Setting mode 0x0 ... displayID 0x0", "Failed to obtain mode
     * info") and never made the accelerator's display pipe. With nvgfbearly=1 the GPU is opened and the native mode
     * lit here, before registration: nothing can reach us yet (no gate exists until IOGraphics' controller opens us,
     * so thread calls and NVGAccelerator's exports drop out), and WindowServer's first look finds a lit display with
     * its modes. enableController then finds it open. 8e72a56's thread call could not do this: without a controller
     * there is no work loop, so it never ran before WindowServer's own open. */
    if (nvgfbDefaultOn("nvgfbearly")) {   /* validated (K1 11-dic: the desktop on the screen); nvgfbearly=0 turns it off */
        IOReturn r = gEnable(this, nullptr, nullptr, nullptr, nullptr);
        FBLOG("nvgfbearly: GPU opened before registering: 0x%x, lit %d", r, fLit);
    }
    publishDdcBus();   /* IOFramebuffer::open builds its I2C interface from the property: before registering */
    if (!IOFramebuffer::start(provider)) { closeDevice(); return false; }   /* registers; IOFBController opens us later */
    fFbStarted = true;
    FBLOG("started on %s (gpu 0x%x)", provider->getName(), gid ? gid->unsigned32BitValue() : 0u);
    return true;
}

/* Wait mode: the sysctl's thread call registers the framebuffer now. WindowServer then opens it through the normal
 * path (newUserClient -> open -> enableController -> gEnable), which opens the GPU and lights the native mode, so
 * the aperture exists before WindowServer maps it. The lock keeps this from racing stop(). */
void NVGFramebuffer::publishDeferred()
{
    IOLockLock(fStartLock);
    if (!fStopping && !fFbStarted) {
        IOService *prov = getProvider();
        publishDdcBus();
        fFbStarted = prov && IOFramebuffer::start(prov);
        FBLOG("framebuffer published on request: %d", fFbStarted);
    }
    IOLockUnlock(fStartLock);
}

void NVGFramebuffer::stop(IOService *provider)
{
    if (fWait) nvgfbWaitUnregister(this);
    fStopping = true;   /* from here no call is scheduled and running ones return at once */
    bool started = true;
    if (fStartLock) { IOLockLock(fStartLock); started = fFbStarted; IOLockUnlock(fStartLock); }
    if (fGate) {
        fGate->runAction([](OSObject *o, void *, void *, void *, void *) -> IOReturn {
            NVGFramebuffer *fb = (NVGFramebuffer *)o;
            fb->closeDevice();
            return kIOReturnSuccess;
        });
    }
    fHead = -1;
    uncall(fHotplugCall); uncall(fFlipCall); uncall(fVblCall); uncall(fSemCall); uncall(fDiagCall); uncall(fPollCall); uncall(fCurCall); uncall(fRotCall); uncall(fWakeCall); uncall(fAudCall);
    fDisp = {};   /* NVGDisplay's pointers are valid only while we are attached to its nub */
    if (started) IOFramebuffer::stop(provider);
    else IOService::stop(provider);   /* wait mode, never published: IOFramebuffer has nothing to undo */
}

/* Display audio, F5 of kernel/audio/docs: from the EDID NVKMS read, decide per HDMI/DP connector whether the sink takes
 * audio and which ELD the HDA pin must show, and publish it (property "nvg-audio") for the audio side and for K1
 * checks. Nothing is written to the hardware here: the RM programs the ELD itself. Needs no KAPI call. */
/* 22-dic: a plug read mid-insertion left a malformed EDID, fallback modes only and a black monitor; nothing showed
 * which bytes NVKMS had. The EDID is published as read (NVGFBEDID, NVGFBEDIDValid), and while it is malformed the
 * hotplug path asks again, 2 s apart, a bounded number of times: NVKMS reads the sink again on each query, and the
 * core takes a good EDID that replaces a malformed one and lights the head again with its native mode. */
enum { NVGFB_EDID_REREADS = 15, NVGFB_EDID_REREAD_MS = 2000 };
void NVGFramebuffer::publishEdid()
{
    const NvU32 a = fD->active_disp;
    if (a == NVGFB_NO_INDEX || a >= fD->ndisplays || !fD->disp[a].connected) {
        removeProperty("NVGFBEDID"); removeProperty("NVGFBEDIDValid"); fEdidRereads = 0;
        return;
    }
    const struct nvgfb_display *p = &fD->disp[a];
    OSData *e = OSData::withBytes(p->edid, p->edid_len);
    if (e) { setProperty("NVGFBEDID", e); e->release(); }
    const bool ok = nvgfb_edid_valid(p->edid, p->edid_len);
    setProperty("NVGFBEDIDValid", ok ? kOSBooleanTrue : kOSBooleanFalse);
    if (ok) { fEdidRereads = 0; return; }
    if (fEdidRereads >= NVGFB_EDID_REREADS || !fHotplugCall || fStopping) return;
    fEdidRereads++;
    NvU8 sum = 0;
    for (NvU32 i = 0; i < 128 && i < p->edid_len; i++) sum = (NvU8)(sum + p->edid[i]);
    FBLOG("EDID malformed (%u B, bytes %02x %02x, block 0 sum %02x, ext %u): re-read %u/%u in %u ms",
          (unsigned)p->edid_len, p->edid_len > 1 ? p->edid[0] : 0u, p->edid_len > 1 ? p->edid[1] : 0u, (unsigned)sum,
          p->edid_len >= 128 ? (unsigned)p->edid[126] : 0u, (unsigned)fEdidRereads, (unsigned)NVGFB_EDID_REREADS,
          (unsigned)NVGFB_EDID_REREAD_MS);
    uint64_t next;
    clock_interval_to_deadline(NVGFB_EDID_REREAD_MS, kMillisecondScale, &next);
    retain();
    if (thread_call_enter_delayed(fHotplugCall, next)) release();
}

void NVGFramebuffer::publishAudio()
{
    if (!fD) return;
    if (!fAudio) {
        fAudio = (struct nvgau_ports *)IOMallocZero(sizeof *fAudio);
        if (!fAudio) return;
        nvgau_ports_init(fAudio);
    }
    for (NvU32 k = 0; k < NVGAU_MAX_PORTS; k++) {   /* connectors NVKMS no longer lists */
        if (!fAudio->p[k].used) continue;
        bool still = false;
        for (NvU32 i = 0; i < fD->ndisplays; i++) if (fD->disp[i].connector == fAudio->p[k].id) still = true;
        if (!still) { nvgau_port_remove(fAudio, fAudio->p[k].id); FBLOG("audio: connector %u gone", fAudio->p[k].id); }
    }
    for (NvU32 i = 0; i < fD->ndisplays; i++) {
        const struct nvgfb_display *p = &fD->disp[i];
        enum nvgau_conn ct;
        if (p->connector_type == NVKMS_CONNECTOR_TYPE_HDMI) ct = NVGAU_CONN_HDMI;
        else if (p->connector_type == NVKMS_CONNECTOR_TYPE_DP) ct = NVGAU_CONN_DP;
        else continue;                               /* VGA, DVI, panels: no audio path */
        enum nvgau_status err = NVGAU_OK;
        unsigned ch = nvgau_port_update(fAudio, p->connector, ct, p->connected, p->connected ? p->edid : nullptr,
                                        p->edid_len, &err);
        if (ch || err) FBLOG("audio: connector %u %s connected %u changes 0x%x (%s)", p->connector,
                             ct == NVGAU_CONN_DP ? "DP" : "HDMI", p->connected, ch, nvgau_status_name(err));
    }
    {   /* what HDR the first connected sink offers (nvgfb_hdr.h); read only, the head is not touched */
        char hdr[160];
        struct nvgfb_hdr_caps hc = {};
        nvgfb_hdr_text(hdr, sizeof hdr, &hc);   /* "none" until a sink is found below */
        for (NvU32 i = 0; i < fD->ndisplays; i++) {
            const struct nvgfb_display *p = &fD->disp[i];
            if (!p->connected || !nvgfb_hdr_parse(p->edid, p->edid_len, &hc)) continue;
            nvgfb_hdr_text(hdr, sizeof hdr, &hc);
            break;
        }
        setProperty("nvg-hdr", hdr);
        fHdrSink = nvgfb_hdr_pick(&hc, "pq") != 0;
    }
    if (fXformArg) {   /* rotation by WindowServer: CoreDisplay proposes rotated timings (validateDetailedTiming) */
        IODisplayScalerInformation si = {};
        /* a turned desktop (1080x1920 on a 1920x1080 raster) is smaller on one axis and larger on the other: CoreDisplay
         * only builds it when the scaler claims both up- and down-sampling besides rotation, as the reference publishes
         * (K1 14-dic: every timing it proposed had flags 0x0). Scaled desktops without rotation stay refused in
         * validateDetailedTiming (nvgfb_dtrot_verdict), so the head scaler is never used. */
        si.scalerFeatures = kIOScaleCanUpSamplePixels | kIOScaleCanDownSamplePixels | kIOScaleCanRotate;
        const NvU32 mx = fD->caps.max_w > fD->caps.max_h ? fD->caps.max_w : fD->caps.max_h;   /* a turned raster fits too */
        si.maxHorizontalPixels = mx; si.maxVerticalPixels = mx;
        setProperty(kIOFBScalerInfoKey, &si, sizeof si);
        /* CoreDisplay only routes a rotation through IOFBSetTransform when the probe options say so (K1 14-dic: sizes
         * offered and probed, yet no rotated timing was ever validated) */
        setProperty(kIOFBProbeOptionsKey, (unsigned long long)0x400 /* kIOFBSetTransform */, 32);
    }
    {   /* C-047: the timing range, always and after every enumeration. Without one macOS checks our modes against a
         * default range and leaves the panel black above 60 Hz; it covers every mode NVKMS validated on the connected
         * displays (nvgfb_timing_limits), and CoreDisplay only generates detailed timings (the rotated ones among them)
         * for a framebuffer that publishes it. validateDetailedTiming still refuses what the head does not scan. */
        NvU64 maxClk = 0; NvU32 maxHz = 0;
        nvgfb_timing_limits(fD, &maxClk, &maxHz);
        IODisplayTimingRangeV1 r;
        bzero(&r, sizeof r);
        r.minPixelClock = 25000000ull; r.maxPixelClock = maxClk ? maxClk : 600000000ull;
        r.supportedSyncFlags = kIORangeSupportsSeparateSyncs; r.supportedSignalConfigs = kIODigitalSignal;
        r.minFrameRate = 23; r.maxFrameRate = maxHz ? maxHz : 240; r.minLineRate = 10000; r.maxLineRate = 1000000;
        r.maxHorizontalTotal = r.maxVerticalTotal = 16384;
        r.charSizeHorizontalActive = r.charSizeHorizontalBlanking = r.charSizeHorizontalSyncOffset = r.charSizeHorizontalSyncPulse = 1;
        r.charSizeVerticalActive = r.charSizeVerticalBlanking = r.charSizeVerticalSyncOffset = r.charSizeVerticalSyncPulse = 1;
        r.charSizeHorizontalBorderLeft = r.charSizeHorizontalBorderRight = r.charSizeVerticalBorderTop = r.charSizeVerticalBorderBottom = 1;
        r.charSizeHorizontalTotal = r.charSizeVerticalTotal = 1;
        r.minHorizontalActiveClocks = 320; r.maxHorizontalActiveClocks = 8192;
        r.maxHorizontalBlankingClocks = r.maxHorizontalSyncOffsetClocks = 8192;
        r.minHorizontalPulseWidthClocks = 1; r.maxHorizontalPulseWidthClocks = 8192;
        r.minVerticalActiveClocks = 200; r.maxVerticalActiveClocks = 8192;
        r.maxVerticalBlankingClocks = r.maxVerticalSyncOffsetClocks = 8192;
        r.minVerticalPulseWidthClocks = 1; r.maxVerticalPulseWidthClocks = 8192;
        r.maxNumLinks = 1; r.minLink0PixelClock = 25000; r.maxLink0PixelClock = (UInt32)(r.maxPixelClock / 1000);
        r.supportedPixelEncoding = kIORangePixelEncodingRGB444; r.supportedBitsPerColorComponent = kIORangeBitsPerColorComponent8;
        r.supportedColorimetryModes = kIORangeColorimetryNativeRGB | kIORangeColorimetrysRGB;
        r.supportedDynamicRangeModes = kIORangeDynamicRangeSDR;
        if (fHdrArg && fHdrSink) {   /* as the reference: HDR10 timings in BT.2020/BT.2100 next to the SDR ones */
            r.supportedBitsPerColorComponent |= kIORangeBitsPerColorComponent10;
            r.supportedColorimetryModes |= kIORangeColorimetryBT2020 | kIORangeColorimetryBT2100;
            r.supportedDynamicRangeModes |= kIORangeDynamicRangeHDR10;
        }
        setProperty(kIOFBTimingRangeKey, &r, sizeof r);
    }
    char line[256];
    nvgau_ports_describe(fAudio, line, sizeof line);
    setProperty("nvg-audio", line);
    setProperty("nvg-audio-ports", (unsigned long long)nvgau_ports_audio_count(fAudio), 32);
    fAudTries = 0;
    audioRetry(100);
}

#include "nvgfb_audio.inc"

void NVGFramebuffer::free()
{
    if (fAudio) { IOFree(fAudio, sizeof *fAudio); fAudio = nullptr; }
    if (fAudCall) { thread_call_free(fAudCall); fAudCall = nullptr; }
    if (fCurCall) { thread_call_free(fCurCall); fCurCall = nullptr; }
    if (fRotCall) { thread_call_free(fRotCall); fRotCall = nullptr; }
    if (fWakeCall) { thread_call_free(fWakeCall); fWakeCall = nullptr; }
    if (fGc) { IOFree(fGc, sizeof *fGc); fGc = nullptr; }
    if (fCurLock) { IOSimpleLockFree(fCurLock); fCurLock = nullptr; }
    if (fGate) { if (getWorkLoop()) getWorkLoop()->removeEventSource(fGate); fGate->release(); fGate = nullptr; }
    if (fHotplugCall) { thread_call_free(fHotplugCall); fHotplugCall = nullptr; }
    if (fFlipCall) { thread_call_free(fFlipCall); fFlipCall = nullptr; }
    if (fVblCall) { thread_call_free(fVblCall); fVblCall = nullptr; }
    if (fSemCall) { thread_call_free(fSemCall); fSemCall = nullptr; }
    if (fDiagCall) { thread_call_free(fDiagCall); fDiagCall = nullptr; }
    if (fPollCall) { thread_call_free(fPollCall); fPollCall = nullptr; }
    if (fAperture) { fAperture->release(); fAperture = nullptr; }
    if (fD) { IOFree(fD, sizeof *fD); fD = nullptr; }
    if (fPending) { IOFree(fPending, sizeof *fPending * NVGFB_MAX_DISPLAYS); fPending = nullptr; }
    if (fConnLock) { IOLockFree(fConnLock); fConnLock = nullptr; }
    if (fMemLock) { IOLockFree(fMemLock); fMemLock = nullptr; }
    if (fStartLock) { IOLockFree(fStartLock); fStartLock = nullptr; }
    IOFramebuffer::free();
}

/* ---- KAPI callbacks: count and schedule, nothing else ---------------------------------------------------------- */

void NVGFramebuffer::kapiEvent(const struct NvKmsKapiEvent *e)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)e->privateData;
    if (!fb) return;
    switch (e->type) {
    case NVKMS_EVENT_TYPE_FLIP_OCCURRED:
        if ((SInt32)e->u.flipOccurred.head == fb->fHead && e->u.flipOccurred.layer == NVKMS_KAPI_LAYER_PRIMARY_IDX) {
            OSIncrementAtomic(&fb->fFlipEvents);
            fb->kickOnce(fb->fFlipCall, &fb->fFlipOnce);
        }
        break;
    case NVKMS_EVENT_TYPE_DPY_CHANGED:
    case NVKMS_EVENT_TYPE_DYNAMIC_DPY_CONNECTED:
        fb->kick(fb->fHotplugCall);
        break;
    default:
        break;
    }
}

void NVGFramebuffer::kapiVblank(NvU64 data, NvU64 timestamp)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)(uintptr_t)data;   /* NVKMS lock held: no KAPI calls here */
    OSIncrementAtomic64(&fb->fVblCount);
    fb->fVblStampNs = timestamp;
    /* Delivered whenever a handler is registered, whatever setInterruptState said: the reference driver ignores that state too
     * (NVRMNVDAFramebuffer::setInterruptState returns success and the vblank always fires). Gating on it left the apps
     * without a display-link tick once IOGraphics had switched it off (K1 24H241 14:59: apps stopped refreshing, WindowServer
     * idle, until another event woke them). */
    if (__atomic_load_n(&fb->fVblReg, __ATOMIC_ACQUIRE)) {
        if (__atomic_exchange_n(&fb->fVblBusy, 1u, __ATOMIC_ACQUIRE)) OSIncrementAtomic64(&fb->fVblDropped);
        else fb->kick(fb->fVblCall);
    }
    if (fb->fD && fb->fD->flip.queued != NVGFB_NO_INDEX) {   /* a hint; gPoll decides */
        if (__atomic_exchange_n(&fb->fPollBusy, 1u, __ATOMIC_ACQUIRE)) OSIncrementAtomic64(&fb->fPollDropped);
        else fb->kick(fb->fPollCall);
    }
}

void NVGFramebuffer::pollFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)p;
    if (!fb->fStopping && fb->fGate) fb->fGate->runAction(gPoll);
    __atomic_store_n(&fb->fPollBusy, 0u, __ATOMIC_RELEASE);
    fb->release();
}

IOReturn NVGFramebuffer::gPoll(OSObject *o, void *, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (!fb->fOpened) return kIOReturnSuccess;
    const NvU64 by_notif = fb->fD->flip.by_notifier, hard = fb->fD->flip.hard_abandons;
    if (nvgfb_flip_vblank(fb->fD, fb->fVblStampNs)) {
        const struct nvgfb_flip *f = &fb->fD->flip;
        if (f->hard_abandons != hard)
            FBLOG("flip: cancelled flip had no witness after %u vblanks: dropped, its memory stays busy", NVGFB_CANCEL_VBLANKS);
        else if (f->by_notifier != by_notif && (f->by_notifier <= 8 || !(f->by_notifier & 63)))
            FBLOG("flip: latched by notifier (%llu by notifier, %llu by event, %llu events, %llu stale)",
                  f->by_notifier, f->by_event, f->events, f->stale_events);
        fb->publishFlipStats();
    } else if (fb->fD->flip.waited_vblanks && !(fb->fD->flip.waited_vblanks % 60)) {
        FBLOG("flip: pending for %u vblanks (queued %u, ext sem %u index %u released %u, producer callbacks %lld, cancelled %u)",
              fb->fD->flip.waited_vblanks, fb->fD->flip.queued, fb->fD->ext.sem_used, fb->fD->ext.sem_index,
              fb->fD->ext.sem_released, (long long)fb->fSemCallbacks, fb->fD->flip.cancelled);
        fb->publishFlipStats();
    }
    return kIOReturnSuccess;
}

/* ioreg "nvgfb-flips": what witnessed each flip (K1 boot 15 left one without a done). Gate only. */
void NVGFramebuffer::publishFlipStats()
{
    const struct nvgfb_flip *f = &fD->flip;
    OSDictionary *d = OSDictionary::withCapacity(16);
    if (!d) return;
    struct { const char *k; unsigned long long v; } kv[] = {
        { "submitted", f->submitted }, { "completed", f->completed }, { "events", f->events },
        { "by-event", f->by_event }, { "by-notifier", f->by_notifier }, { "stale-events", f->stale_events },
        { "event-only", f->event_only },
        { "producer-callbacks", (unsigned long long)fSemCallbacks }, { "sem-signals", f->sem_signals },
        { "sem-stale", f->sem_stale }, { "cancels", f->cancels }, { "hard-abandons", f->hard_abandons },
        { "pending", f->queued != NVGFB_NO_INDEX }, { "nocommits", f->nocommits }, { "waited-vblanks", f->waited_vblanks },
        { "notifier", fNotif != nullptr }, { "vblanks", (unsigned long long)fVblCount },
        { "vbl-delivered", (unsigned long long)fVblDelivered }, { "vbl-registers", (unsigned long long)fVblRegs }, { "vbl-dropped", (unsigned long long)fVblDropped }, { "poll-dropped", (unsigned long long)fPollDropped },
        { "vbl-state-changes", (unsigned long long)fVblStates }, { "vbl-on", __atomic_load_n(&fVblOn, __ATOMIC_ACQUIRE) ? 1ull : 0ull },
        /* gamma, hardware cursor and VRR (nvgfb_gc): what a K1 needs to see that they ran */
        { "gamma-commits", fGc ? fGc->gamma_commits : 0 }, { "gamma-fails", fGc ? fGc->gamma_fails : 0 },
        { "cursor-commits", fGc ? fGc->cursor_commits : 0 }, { "cursor-fails", fGc ? fGc->cursor_fails : 0 },
        { "vrr-on", fGc ? (unsigned long long)fGc->vrr_on : 0 },
    };
    for (unsigned i = 0; i < sizeof kv / sizeof kv[0]; i++) {
        OSNumber *n = OSNumber::withNumber(kv[i].v, 64);
        if (n) { d->setObject(kv[i].k, n); n->release(); }
    }
    setProperty("nvgfb-flips", d);
    d->release();
}

void NVGFramebuffer::vblFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)p;
    IOFBInterruptProc proc = nullptr; OSObject *target = nullptr; void *ref = nullptr;
    if (fb->fConnLock && !fb->fStopping) {
        IOLockLock(fb->fConnLock);
        if (fb->fVblProc) {
            proc = fb->fVblProc; target = fb->fVblTarget; ref = fb->fVblRef;
            if (target) target->retain();
        }
        IOLockUnlock(fb->fConnLock);
    }
    if (proc && !fb->fStopping) { OSIncrementAtomic64(&fb->fVblDelivered); proc(target, ref); }
    if (target) target->release();
    __atomic_store_n(&fb->fVblBusy, 0u, __ATOMIC_RELEASE);
    fb->release();   /* the retain kick() took */
}

void NVGFramebuffer::hotplugFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)p;
    if (fb->fWait && fb->fOpenWanted && !fb->fFbStarted) fb->publishDeferred();   /* debug.nvgfb_open=1 */
    else if (!fb->fStopping && fb->ensureGate()) {
        bool changed = false;
        fb->fGate->runAction(gHotplug, &changed);
        fb->notifyConnection(changed);  /* never under the framebuffer gate */
    }
    fb->release();
}

void NVGFramebuffer::flipFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)p;
    nvgfb_once_begin(&fb->fFlipOnce);
    if (!fb->fStopping && fb->fGate) fb->fGate->runAction(gFlipDone);
    fb->againOnce(fb->fFlipCall, &fb->fFlipOnce);
    fb->release();
}

IOReturn NVGFramebuffer::gFlipDone(OSObject *o, void *, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    SInt32 n = OSAddAtomic(0, &fb->fFlipEvents);
    while (n-- > 0) {
        OSDecrementAtomic(&fb->fFlipEvents);
        if (fb->fOpened && nvgfb_flip_event(fb->fD, fb->fVblStampNs) && fb->fD->flip.by_event <= 8)
            FBLOG("flip: latched by FLIP_OCCURRED event (%llu)", fb->fD->flip.by_event);
    }
    return kIOReturnSuccess;
}

IOReturn NVGFramebuffer::gHotplug(OSObject *o, void *notification, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    SnapOnExit snap_ = { fb };
    if (fb->fStopping) return kIOReturnNotReady;
    if (!fb->fOpened) {
        if (!fb->fOpenWanted) return kIOReturnNotReady;
        IOReturn r = gEnable(o, nullptr, nullptr, nullptr, nullptr);   /* debug.nvgfb_open=1, or early from start() */
        FBLOG("open %s: 0x%x, lit %d", fb->fWait ? "on request" : "early (start)", r, fb->fLit);
        if (notification) *static_cast<bool *>(notification) = true;
        return r;
    }
    NvU32 changed = 0;
    uint64_t now;
    clock_interval_to_deadline(0, kMillisecondScale, &now);
    const bool pending = fb->fHP.state != NVGFB_HP_READY;
    const bool confirm = fb->fHotplugDeadline && now >= fb->fHotplugDeadline;
    enum nvgfb_status s = nvgfb_enumerate_guarded(fb->fD, &changed, confirm ? NV_TRUE : NV_FALSE);
    FBLOG("hotplug: %s, changed 0x%x, displays %u", nvgfb_status_name(s), changed, fb->fD->ndisplays);
    if (s != NVGFB_OK) changed = NVGFB_CHANGED_PENDING;
    if ((changed & (NVGFB_CHANGED_PENDING | NVGFB_CHANGED_STALE)) && !fb->fHotplugDeadline)
        clock_interval_to_deadline(NVGFB_HP_DEBOUNCE_MS, kMillisecondScale, &fb->fHotplugDeadline);
    NvU32 delay = nvgfb_hp_step(&fb->fHP, changed, confirm ? NV_TRUE : NV_FALSE);
    if (changed & (NVGFB_CHANGED_PENDING | NVGFB_CHANGED_STALE)) {
        fb->setProperty("NVGFBHotplugPending", kOSBooleanTrue);
        fb->setProperty("NVGFBHotplugState", (unsigned long long)fb->fHP.state, 32);
        fb->setProperty("NVGFBHotplugRetries", (unsigned long long)fb->fHP.retries, 32);
        if (delay && fb->fHotplugCall && !fb->fStopping) {
            uint64_t next;
            if (fb->fHP.state == NVGFB_HP_DEBOUNCE) next = fb->fHotplugDeadline;
            else clock_interval_to_deadline(delay, kMillisecondScale, &next);
            fb->retain();
            if (thread_call_enter_delayed(fb->fHotplugCall, next)) fb->release();
        }
        FBLOG("hotplug: state %u retry %u delay %u ms (zero: event only)",
              (unsigned)fb->fHP.state, fb->fHP.retries, delay);
        return kIOReturnSuccess;
    }
    fb->fHotplugDeadline = 0;
    fb->setProperty("NVGFBHotplugPending", kOSBooleanFalse);
    fb->setProperty("NVGFBHotplugState", (unsigned long long)NVGFB_HP_READY, 32);
    fb->setProperty("NVGFBHotplugRetries", 0ull, 32);
    if (pending && !(changed & NVGFB_CHANGED_ACTIVE) && fb->fLit &&
        fb->fD->flip.front == 0 && fb->fD->flip.queued == NVGFB_NO_INDEX) {
        IOReturn r = fb->lightMode(fb->fD->active_disp, fb->fD->mode);
        FBLOG("hotplug: recovered, relight %#x", r);
        if (r != kIOReturnSuccess) return r;
        changed |= NVGFB_CHANGED_CONNECTION;
    }
    fb->publishAudio();
    if (changed & NVGFB_CHANGED_ACTIVE) {
        nvgfb_flip_abandon(fb->fD);              /* the head is gone: its pending flip will never latch */
        fb->setProperty("NVGFBScanoutReady", kOSBooleanFalse);
        fb->vblankUnregister(); fb->fLit = false; fb->fHead = -1;
    }
    if (!fb->fLit) {                             /* dark (unplugged, or nothing connected at enable): light what is there */
        NvU32 di = nvgfb_pick_display(fb->fD);
        if (di == NVGFB_NO_INDEX && fb->fBootLooks && !fb->fEverLit) fb->bootLookAgain();   /* F3: still nothing since boot */
        if (di != NVGFB_NO_INDEX && fb->lightMode(di, nvgfb_start_mode(&fb->fD->disp[di], nvgfbHz())) == kIOReturnSuccess) changed |= NVGFB_CHANGED_ACTIVE;
        else if (di != NVGFB_NO_INDEX && !fb->fEverLit) fb->bootLookAgain();   /* F18: the first mode set refused again */
    }
    fb->publishEdid();                           /* after a relight too: the EDID of the display now active */
    if (changed && notification) *static_cast<bool *>(notification) = true;
    return kIOReturnSuccess;
}

/* ---- nvgfbwait=1: open the GPU on request (K1 ladder) ------------------------------------------------------------
 * debug.nvgfb_open reads 0 (waiting, or published and not yet opened by WindowServer), 1 (opened, dark) or 2 (lit);
 * writing 1 publishes the framebuffer, and WindowServer's open then opens the device and lights the native mode, as
 * on a boot without wait. Registered only on a boot with nvgfb&2, writable without root so
 * the ladder needs no new sudo rule: all it can do is what the boot would have done by itself. */
static NVGFramebuffer *volatile gWaitFB = nullptr;

int NVGFramebuffer::sysctlOpen(struct sysctl_oid *oidp, void *, int, struct sysctl_req *req)
{
    NVGFramebuffer *fb = gWaitFB;
    int v = fb ? (fb->fLit ? 2 : (fb->fOpened ? 1 : 0)) : -1;   /* 0 also while published, before WindowServer opens */
    int err = sysctl_handle_int(oidp, &v, 0, req);
    if (err || !req->newptr) return err;
    if (v != 1 || !fb) return EINVAL;
    fb->fOpenWanted = true;
    fb->kick(fb->fHotplugCall);
    return 0;
}

SYSCTL_PROC(_debug, OID_AUTO, nvgfb_open, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_ANYBODY | CTLFLAG_LOCKED, nullptr, 0,
            NVGFramebuffer::sysctlOpen, "I", "NVGFramebuffer (nvgfbwait=1): 1 opens the GPU and lights the display");

static void nvgfbWaitRegister(NVGFramebuffer *fb)
{
    if (!OSCompareAndSwapPtr(nullptr, fb, (void *volatile *)&gWaitFB)) return;
    sysctl_register_oid(&sysctl__debug_nvgfb_open);
}

static void nvgfbWaitUnregister(NVGFramebuffer *fb)
{
    if (!OSCompareAndSwapPtr(fb, nullptr, (void *volatile *)&gWaitFB)) return;
    sysctl_unregister_oid(&sysctl__debug_nvgfb_open);
}

/* ---- F3: exports for NVGAccelerator ---------------------------------------------------------------------------- */
/* One framebuffer per GPU drives KAPI in F1-F3; the registry holds the first one (RTX 5050 first). */

static NVGFramebuffer *volatile gFB = nullptr;
static void (*gInvalidate)(void *, uint32_t) = nullptr;
static void *gInvalidateCtx = nullptr;

static void nvgfbRegister(NVGFramebuffer *fb) { OSCompareAndSwapPtr(nullptr, fb, (void *volatile *)&gFB); }

void NVGFramebuffer::closeDevice()
{
    SnapOnExit snap_ = { this };
    setProperty("NVGFBScanoutReady", kOSBooleanFalse);
    fHotplugDeadline = 0; fHP = {};
    setProperty("NVGFBHotplugPending", kOSBooleanFalse);
    vblankUnregister();
    if (!fOpened) return;
    if (gFB == this) {
        if (gInvalidate) gInvalidate(gInvalidateCtx, fD->gpu_id);   /* NVGAccelerator lets go of the device first */
        OSCompareAndSwapPtr(this, nullptr, (void *volatile *)&gFB);
    }
    releaseAperture();   /* the last BAR1 put comes before nvgfb_close frees the memory */
    IOLockLock(fMemLock);   /* no nvgfb_memory_rm on the device while it closes */
    nvgfb_close(fD);   /* abandons a pending external flip: done(status -1) */
    fOpened = false; fLit = false; fHead = -1;
    IOLockUnlock(fMemLock);
}

void NVGFramebuffer::semDefer(void *ctx, NvU32 sem_index)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)ctx;   /* NVKMS semaphore-surface callback context: no KAPI here */
    OSIncrementAtomic64(&fb->fSemCallbacks);
    if (sem_index < 32) OSBitOrAtomic(1u << sem_index, &fb->fSemPending);
    fb->kickOnce(fb->fSemCall, &fb->fSemOnce);
}

void NVGFramebuffer::semFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)p;
    nvgfb_once_begin(&fb->fSemOnce);
    if (!fb->fStopping && fb->fGate) fb->fGate->runAction(gSem);
    fb->againOnce(fb->fSemCall, &fb->fSemOnce);
    fb->release();
}

IOReturn NVGFramebuffer::gSem(OSObject *o, void *, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    UInt32 bits = OSBitAndAtomic(0, &fb->fSemPending);
    for (NvU32 i = 0; i < 32; i++) if ((bits & (1u << i)) && fb->fOpened) nvgfb_sem_deferred(fb->fD, i);
    return kIOReturnSuccess;
}

struct nvgfb_flip_args {
    uint32_t head; struct NvKmsKapiMemory *mem; uint32_t w, h, pitch, format, layout;
    struct NvKmsKapiSemaphoreSurface *sem; uint64_t sem_index, value; nvgfb_export_done_fn done; void *ctx;
    int result;
};

IOReturn NVGFramebuffer::gFlipExt(OSObject *o, void *args, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    struct nvgfb_flip_args *a = (struct nvgfb_flip_args *)args;
    if (!fb->fOpened || !fb->fLit || !fb->fAperture || !nvgfb_hp_can_flip(&fb->fHP)) {
        a->result = NVGFB_ERR_ARGS; return kIOReturnSuccess;
    }
    if (a->head != fb->fD->head) { a->result = NVGFB_ERR_ARGS; return kIOReturnSuccess; }
    if (!a->mem) {   /* NVGAccelerator stops presenting: back to buffer 0, in whatever mode is current now */
        a->result = (int)nvgfb_flip_home(fb->fD, a->done, a->ctx, NV_FALSE);
        return kIOReturnSuccess;
    }
    a->result = (int)nvgfb_flip_ext(fb->fD, a->mem, a->w, a->h, a->pitch, (enum NvKmsSurfaceMemoryFormat)a->format,
                                    (enum NvKmsSurfaceMemoryLayout)a->layout, a->sem, a->sem_index, a->value,
                                    a->done, a->ctx, NV_FALSE);
    static uint32_t logged;   /* K1 boot 17: external flips accepted but never latched; what was asked and answered */
    if (logged < 8 || !(logged & 63))
        FBLOG("flip_ext #%u: head %u mem %p %ux%u pitch %u format %u layout %u sem %p/%llu/%llu -> %d (%s), flipResult %u, "
              "surface %p, mode %ux%u", logged, a->head, a->mem, a->w, a->h, a->pitch, a->format, a->layout, a->sem,
              (unsigned long long)a->sem_index, (unsigned long long)a->value, a->result,
              nvgfb_status_name((enum nvgfb_status)a->result), fb->fD->flip.last_flip_result, fb->fD->ext.surf,
              fb->fD->disp[fb->fD->active_disp].modes[fb->fD->mode].width,
              fb->fD->disp[fb->fD->active_disp].modes[fb->fD->mode].height);
    logged++;
    return kIOReturnSuccess;
}

IOReturn NVGFramebuffer::gForget(OSObject *o, void *mem, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (!fb->fOpened) return kIOReturnSuccess;   /* device closed: nothing cached any more */
    return nvgfb_forget_memory(fb->fD, (struct NvKmsKapiMemory *)mem) == NVGFB_OK ? kIOReturnSuccess : kIOReturnBusy;
}

struct nvgfb_mem_rm_args { struct NvKmsKapiMemory *mem; uint32_t h_client, h_memory; int result; };

IOReturn NVGFramebuffer::gMemRM(OSObject *o, void *args, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    struct nvgfb_mem_rm_args *a = (struct nvgfb_mem_rm_args *)args;
    if (!fb->fOpened || !a->mem) { a->result = NVGFB_ERR_ARGS; return kIOReturnSuccess; }
    struct nvgfb_display_mem_rm m = {};
    m.device = fb->fD->dev; m.memory = a->mem;
    const OSSymbol *fn = OSSymbol::withCString(NVGFB_DISPLAY_MEMRM_FN);
    IOService *prov = fb->getProvider();
    IOReturn r = (fn && prov) ? prov->callPlatformFunction(fn, false, &m, nullptr, nullptr, nullptr) : kIOReturnNoMemory;
    if (fn) fn->release();
    if (r == kIOReturnSuccess && m.h_client && m.h_memory) {
        a->h_client = m.h_client; a->h_memory = m.h_memory; a->result = 0;
    } else {
        FBLOG(NVGFB_DISPLAY_MEMRM_FN " 0x%x", r);
        a->result = (r == kIOReturnBadArgument) ? NVGFB_ERR_ARGS : NVGFB_ERR_UNSUPPORTED;
    }
    return kIOReturnSuccess;
}

struct nvgfb_head_info_args { uint32_t head, w, h, pitch_align; uint64_t formats; int result; };

void NVGFramebuffer::snapHead()
{
    nvgfb_head_info_args a = {};
    gHeadInfo(this, &a, nullptr, nullptr, nullptr);
    __atomic_add_fetch(&fSnap.gen, 1, __ATOMIC_SEQ_CST);   /* odd: being written */
    fSnap.head = a.head; fSnap.w = a.w; fSnap.h = a.h; fSnap.pitch_align = a.pitch_align; fSnap.formats = a.formats;
    fSnap.result = a.result;
    __atomic_add_fetch(&fSnap.gen, 1, __ATOMIC_SEQ_CST);
}

IOReturn NVGFramebuffer::gHeadInfo(OSObject *o, void *args, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    struct nvgfb_head_info_args *a = (struct nvgfb_head_info_args *)args;
    const struct nvgfb_dev *d = fb->fD;
    if (!fb->fOpened || !fb->fLit || d->active_disp == NVGFB_NO_INDEX || d->mode == NVGFB_NO_INDEX ||
        d->mode >= d->disp[d->active_disp].nmodes) { a->result = NVGFB_ERR_ARGS; return kIOReturnSuccess; }
    const struct nvgfb_mode *m = &d->disp[d->active_disp].modes[d->mode];
    a->head = d->head; nvgfb_desk_dims(d, m, &a->w, &a->h);
    a->pitch_align = d->caps.pitch_align; a->formats = d->caps.primary_formats;
    a->result = 0;
    return kIOReturnSuccess;
}

IOReturn NVGFramebuffer::gCancel(OSObject *o, void *head, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (!fb->fOpened || (uint32_t)(uintptr_t)head != fb->fD->head) return kIOReturnBadArgument;
    const bool pending = fb->fD->flip.queued != NVGFB_NO_INDEX;
    const unsigned waited = fb->fD->flip.waited_vblanks;   /* the cancel restarts the count */
    nvgfb_flip_cancel(fb->fD);
    if (pending) {
        FBLOG("flip: cancel on head %u after %u vblanks (queued %u, ext sem %u released %u, producer callbacks %lld)",
              fb->fD->head, waited, fb->fD->flip.queued, fb->fD->ext.sem_used,
              fb->fD->ext.sem_released, (long long)fb->fSemCallbacks);
        fb->publishFlipStats();
    }
    return kIOReturnSuccess;
}

extern "C" struct NvKmsKapiDevice *nvgfb_kapi_device(uint32_t gpu_id)
{
    NVGFramebuffer *fb = gFB;
    return (fb && fb->opened() && fb->core()->gpu_id == gpu_id) ? fb->core()->dev : nullptr;
}

extern "C" const struct NvKmsKapiFunctionsTable *nvgfb_kapi_table(void)
{
    NVGFramebuffer *fb = gFB;
    return fb ? fb->table() : nullptr;
}

extern "C" int nvgfb_set_invalidate(void (*invalidate)(void *ctx, uint32_t gpu_id), void *ctx)
{
    if (gInvalidate && invalidate) return NVGFB_ERR_ARGS;   /* one client */
    gInvalidateCtx = ctx; gInvalidate = invalidate;
    return 0;
}

extern "C" int nvgfb_flip(uint32_t head, struct NvKmsKapiMemory *mem, uint32_t width, uint32_t height, uint32_t pitch,
                          uint32_t format, uint32_t layout, struct NvKmsKapiSemaphoreSurface *sem, uint64_t sem_index,
                          uint64_t value, nvgfb_export_done_fn done, void *ctx)
{
    NVGFramebuffer *fb = gFB;
    if (!fb || !fb->gate()) return NVGFB_ERR_ARGS;
    struct nvgfb_flip_args a = { head, mem, width, height, pitch, format, layout, sem, sem_index, value, done, ctx, 0 };
    fb->gate()->runAction(NVGFramebuffer::gFlipExt, &a);
    return a.result;
}

extern "C" int nvgfb_forget(struct NvKmsKapiMemory *mem)
{
    NVGFramebuffer *fb = gFB;
    if (!fb || !fb->gate()) return 0;
    return fb->gate()->runAction(NVGFramebuffer::gForget, mem) == kIOReturnSuccess ? 0 : NVGFB_ERR_SURFACE_BUSY;
}

extern "C" int nvgfb_cancel(uint32_t head)
{
    NVGFramebuffer *fb = gFB;
    if (!fb || !fb->gate()) return NVGFB_ERR_ARGS;
    return fb->gate()->runAction(NVGFramebuffer::gCancel, (void *)(uintptr_t)head) == kIOReturnSuccess ? 0 : NVGFB_ERR_ARGS;
}

extern "C" int nvgfb_memory_rm(struct NvKmsKapiMemory *mem, uint32_t *h_client, uint32_t *h_memory)
{
    /* Not on the gate. NVGAccelerator asks from ps_run, the thread that completes the display pipe's transactions; on
     * a hotplug mode change WindowServer holds the framebuffer's gate in IOGraphics and waits in
     * IOAccelDisplayPipe::displayModeWillChange for those transactions: ps_run waiting for the gate there was a deadlock
     * (22-dic 17:38, the userspace watchdog panicked the Mac). The NVKMS handles of a memory need only the device to
     * stay open, which fMemLock gives (close takes it). */
    NVGFramebuffer *fb = gFB;
    if (!fb || !fb->memLock() || !h_client || !h_memory) return NVGFB_ERR_ARGS;
    struct nvgfb_mem_rm_args a = { mem, 0, 0, NVGFB_ERR_ARGS };
    IOLockLock(fb->memLock());
    NVGFramebuffer::gMemRM(fb, &a, nullptr, nullptr, nullptr);
    IOLockUnlock(fb->memLock());
    if (a.result == 0) { *h_client = a.h_client; *h_memory = a.h_memory; }
    return a.result;
}

extern "C" int nvgfb_head_info(uint32_t *head, uint32_t *width, uint32_t *height, uint32_t *pitch_align,
                               uint64_t *primary_formats)
{
    NVGFramebuffer *fb = gFB;
    if (!fb || !fb->gate()) return NVGFB_ERR_ARGS;
    struct nvgfb_head_info_args a = {};
    a.result = NVGFB_ERR_ARGS;
    for (int tries = 0; tries < 16; tries++) {   /* the last complete snapshot: no gate */
        const uint32_t g = __atomic_load_n(&fb->fSnap.gen, __ATOMIC_SEQ_CST);
        if (g & 1) continue;
        const NVGFramebuffer::HeadSnap c = { g, fb->fSnap.head, fb->fSnap.w, fb->fSnap.h, fb->fSnap.pitch_align,
                                             fb->fSnap.formats, fb->fSnap.result };
        if (__atomic_load_n(&fb->fSnap.gen, __ATOMIC_SEQ_CST) != g) continue;
        a.head = c.head; a.w = c.w; a.h = c.h; a.pitch_align = c.pitch_align; a.formats = c.formats; a.result = c.result;
        break;
    }
    if (a.result != 0) return a.result;
    if (head) *head = a.head;
    if (width) *width = a.w;
    if (height) *height = a.h;
    if (pitch_align) *pitch_align = a.pitch_align;
    if (primary_formats) *primary_formats = a.formats;
    return 0;
}

/* The table answers only for the framebuffer the exports drive (gFB): one per system in F1-F3. */
IOReturn NVGFramebuffer::callPlatformFunction(const OSSymbol *functionName, bool waitForFunction,
                                              void *p1, void *p2, void *p3, void *p4)
{
    if (functionName && functionName->isEqualTo(NVGFB_EXPORT_PTRS_FN)) {
        struct nvgfb_export_table *t = (struct nvgfb_export_table *)p1;
        if (!t || t->abi != NVGFB_EXPORT_TABLE_ABI || (t->size != sizeof *t && t->size != NVGFB_EXPORT_TABLE_SIZE_V2))
            return kIOReturnUnsupported;
        if (gFB != this) return kIOReturnNotReady;   /* not opened yet, or another GPU's framebuffer */
        t->gpu_id = fD->gpu_id;
        t->kapi_device = nvgfb_kapi_device;
        t->kapi_table = nvgfb_kapi_table;
        t->set_invalidate = nvgfb_set_invalidate;
        t->flip = nvgfb_flip;
        t->forget = nvgfb_forget;
        t->memory_rm = nvgfb_memory_rm;
        t->head_info = nvgfb_head_info;
        if (t->size >= sizeof *t) t->cancel = nvgfb_cancel;   /* a caller built before cancel passes the shorter size */
        return kIOReturnSuccess;
    }
    return IOFramebuffer::callPlatformFunction(functionName, waitForFunction, p1, p2, p3, p4);
}

/* ---- bring-up -------------------------------------------------------------------------------------------------- */

IOReturn NVGFramebuffer::enableController()
{
    if (!ensureGate()) return kIOReturnNotReady;
    initForPM();   /* as IONDRVFramebuffer does, from enableController (inside IOFramebuffer::open) */
    if (fWait && !fOpenWanted) {   /* K1 ladder: the GPU is first opened by the ladder's own rung, with SSH up */
        FBLOG("nvgfbwait=1: GPU not opened; dark until sysctl debug.nvgfb_open=1");
        return kIOReturnSuccess;
    }
    return fGate->runAction(gEnable);
}

IOReturn NVGFramebuffer::gEnable(OSObject *o, void *, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (fb->fOpened) {   /* opened early from start(): IOFramebuffer::open finds it ready */
        FBLOG("enable: GPU already open, lit %d", fb->fLit);
        return kIOReturnSuccess;
    }
    IOService *prov = fb->getProvider();
    OSNumber *gid = OSDynamicCast(OSNumber, prov->getProperty(NVGFB_GPU_ID_KEY));
    if (!gid) { FBLOG("provider has no gpu id"); return kIOReturnNoDevice; }
    enum nvgfb_status s = nvgfb_open(fb->fD, &fb->fTable, gid->unsigned32BitValue(), fb, kapiEvent);
    if (s != NVGFB_OK) { FBLOG("open: %s at %s", nvgfb_status_name(s), fb->fD->last_step); return kIOReturnNoDevice; }
    fb->fD->pending_disp = fb->fPending; /* nvgfb_open zeroes the core */
    {   /* F13, as the reference's nvfbbpc/format/vib; range needs a patched KAPI and is not offered */
        uint32_t v = 0;
        if (PE_parse_boot_argn("nvgfbbpc", &v, sizeof v) && (v == 6 || v == 8 || v == 10 || v == 12)) fb->fD->color_bpc = (NvU8)v;
        if (PE_parse_boot_argn("nvgfbformat", &v, sizeof v) && v <= 2) fb->fD->color_format = (NvU8)(v + 1);
        if (PE_parse_boot_argn("nvgfbvib", &v, sizeof v) && v <= 200) fb->fD->vibrance = (int)v - 100;
    }
    if (!fb->fNoGamma || !fb->fNoCursor) {
        if (!fb->fGc) fb->fGc = (struct nvgfb_gc *)IOMallocZero(sizeof *fb->fGc);
        if (fb->fGc) nvgfb_gc_attach(fb->fD, fb->fGc);   /* the LUT and the cursor now survive every modeset */
        else FBLOG("gamma/cursor: no memory, both stay off");
    }
    fb->fD->no_kernel_map = NV_TRUE;
    fb->fOpened = true;
    fb->fD->defer = semDefer; fb->fD->defer_ctx = fb;
    fb->fD->notif = fb->fNotif; fb->fD->notif_ctx = nullptr;
    FBLOG("flip witnesses: FLIP_OCCURRED events%s", fb->fNotif ? " + completion notifier (NVGDisplay)" : " only (NVGDisplay has no notifier reader)");
    nvgfbRegister(fb);
    const struct nvgfb_caps *c = &fb->fD->caps;
    FBLOG("device: heads %u connectors %u pitch %u max %ux%u vidmem %u primary formats 0x%llx vtfb 0x%llx+%llu",
          c->num_heads, c->num_connectors, c->pitch_align, c->max_w, c->max_h, c->has_vidmem,
          c->primary_formats, c->vtfb_base, c->vtfb_size);
    NvU32 changed = 0;
    s = nvgfb_enumerate(fb->fD, &changed);
    if (s != NVGFB_OK) { FBLOG("enumerate: %s", nvgfb_status_name(s)); return kIOReturnNoDevice; }
    for (NvU32 i = 0; i < fb->fD->ndisplays; i++) {
        const struct nvgfb_display *p = &fb->fD->disp[i];
        FBLOG("dpy %u handle 0x%x connected %u connector %u type %u signal %u phys %u heads 0x%x edid %u B modes %u native %d",
              i, p->handle, p->connected, p->connector, p->connector_type, p->signal, p->physical_index,
              p->head_mask, p->edid_len, p->nmodes, p->native == NVGFB_NO_INDEX ? -1 : (int)p->native);
        for (NvU32 k = 0; k < p->nmodes; k++) {   /* the IOKit mode list (ID = k + 1) as WindowServer will see it */
            const struct nvgfb_mode *md = &p->modes[k];
            const struct NvKmsKapiDisplayModeTimings *t = &md->kmode.timings;
            FBLOG("dpy %u mode id %u: %ux%u @ %u.%03u Hz, clock %u kHz, htotal %u vtotal %u, flags hs%c vs%c%s%s%s",
                  i, k + 1, md->width, md->height, md->refresh_mhz / 1000, md->refresh_mhz % 1000,
                  (unsigned)(t->pixelClockHz / 1000), t->hTotal, t->vTotal,
                  t->flags.hSyncPos ? '+' : '-', t->flags.vSyncPos ? '+' : '-',
                  t->flags.interlaced ? " interlaced" : "", md->preferred ? " EDID-preferred" : "",
                  md->native ? " native(default)" : "");
        }
    }
    fb->publishAudio();
    NvU32 di = nvgfb_pick_display(fb->fD);
    if (di == NVGFB_NO_INDEX) {
        /* F3: a monitor NVKMS had not finished identifying at enable sends no hotplug event of its own: look again
         * 6 times, 3 s apart (the hotplug path lights whatever is there once it shows up) */
        fb->bootLookAgain();
        FBLOG("no connected display with a mode: staying dark, looking again in 3 s (%u of 6) and on hotplug", fb->fBootLooks);
        return kIOReturnSuccess;
    }
    /* F18: a refused first mode set leaves the framebuffer up and dark, not failed: the rescans and the hotplug path
     * light it later (IOFramebuffer would otherwise never open, and nothing relights a framebuffer that failed) */
    IOReturn r = fb->lightMode(di, nvgfb_start_mode(&fb->fD->disp[di], nvgfbHz()));
    if (r != kIOReturnSuccess) {
        FBLOG("first mode set refused (0x%x): dark for now, trying again in 3 s", r);
        fb->bootLookAgain();
    }
    fb->publishEdid();
    return kIOReturnSuccess;
}

/* As the reference driver's NVRMFB before it allocates the first scanout: the kernel console stops drawing before NVKMS takes
 * the screen (a verbose boot would keep writing into the firmware console, whose VRAM stays reserved: C-161). Once per boot, on the first light of any head. Given back when that light fails, unless the
 * RM had already silenced the console for its BAR1 move (xnvgbar1: D-K41). */
static volatile UInt32 g_console_quiet;

static bool console_quiet_first(IOService *s)
{
    if (!OSCompareAndSwap(0, 1, &g_console_quiet) || !s->getPlatform())
        return false;
    s->getPlatform()->setConsoleInfo(nullptr, kPEDisableScreen);
    IOLog("NVGFramebuffer: kernel console silenced before the first scanout\n");
    return true;
}

static void console_quiet_undo(IOService *s)
{
    UInt64 bar1 = 0;
    if (PE_parse_boot_argn("xnvgbar1", &bar1, sizeof bar1) && bar1 != 0)
        return;   /* the RM's silence (BAR1 moved), not ours to undo */
    if (OSCompareAndSwap(1, 0, &g_console_quiet) && s->getPlatform()) {
        s->getPlatform()->setConsoleInfo(nullptr, kPEEnableScreen);
        IOLog("NVGFramebuffer: first scanout failed; kernel console given back\n");
    }
}

IOReturn NVGFramebuffer::lightMode(NvU32 di, NvU32 mi)
{
    SnapOnExit snap_ = { this };
    const bool wasLit = fLit;
    const bool hadAperture = fAperture != nullptr;
    /* A flip still on its way (WindowServer presents at the display's rate) completes BEFORE the mode changes, as in
     * nvidia-drm, where a modeset commit first waits for the previous commit's flip_done. Done here while the vblank
     * callback is still registered: a FLIP_OCCURRED that arrives before the first vblank poll after its commit is only
     * a hint (nvgfb_flip_event) and the next vblank completes it (nvgfb_flip_vblank). The gate is held, so WindowServer
     * cannot queue another flip meanwhile; the KAPI callbacks run outside it and are taken here as gFlipDone and gPoll
     * would. K1 reinicio8 (18-dic): the former wait ran after vblankUnregister, saw only events, never a vblank, and
     * every Hz change was refused with "flip pending at light". Up to ~500 ms (30 vblanks at 60 Hz). */
    if (fOpened && nvgfb_flip_pending(fD)) {
        SInt64 seen = OSAddAtomic64(0, &fVblCount);
        int t = 0;
        for (; nvgfb_flip_pending(fD) && t < 250 && !fStopping; t++) {
            IOSleep(2);
            for (SInt32 n = OSAddAtomic(0, &fFlipEvents); n > 0; n--) {
                OSDecrementAtomic(&fFlipEvents);
                nvgfb_flip_event(fD, fVblStampNs);
            }
            const SInt64 v = OSAddAtomic64(0, &fVblCount);
            if (v != seen) { seen = v; nvgfb_flip_vblank(fD, fVblStampNs); }
        }
        FBLOG("light: waited %d ms for the pending flip (%s)", t * 2, nvgfb_flip_pending(fD) ? "still pending" : "done");
        publishFlipStats();
    }
    setProperty("NVGFBScanoutReady", kOSBooleanFalse);
    vblankUnregister();
    fLit = false;
    /* Same buffer (relight after a hotplug bounce, same size): keep the BAR1 range WindowServer already mapped and
     * its contents. A new size reallocates: nvgfb_light frees the old memory, so its BAR1 mapping goes first. */
    const bool realloc = nvgfb_light_reallocates(fD, di, mi) || fD->flip.front != 0;
    if (realloc) releaseAperture();
    const bool quieted = !wasLit && console_quiet_first(this);
    enum nvgfb_status s = nvgfb_light(fD, di, mi);
    if (s != NVGFB_OK) {
        if (quieted) console_quiet_undo(this);
        FBLOG("light dpy %u mode %u: %s at %s", di, mi, nvgfb_status_name(s), fD->last_step);
        /* The core retained the former allocation and the head kept its configuration on failure: put back exactly
         * what was there. The aperture is always the home buffer's BAR1 range (also while WindowServer flips its own
         * surfaces), so it is republished whatever the front is; and the vblank goes back in any case while the head
         * is on, or WindowServer waits for vblanks that never come (K1 13-dic: a refused DSR mode left the screen black
         * until a hotplug relit it). */
        if (wasLit && fD->head_on) {
            vblankRegister();
            if (!hadAperture || fAperture || publishAperture()) {
                fLit = true;
                setProperty("NVGFBScanoutReady", kOSBooleanTrue);
            }
            FBLOG("light refused: former mode %u kept (lit %d, aperture %d)", fD->mode, fLit, fAperture != nullptr);
        }
        return kIOReturnError;
    }
    const struct nvgfb_mode *m = &fD->disp[di].modes[mi];
    fEverLit = true;
    FBLOG("lit: dpy %u head %u %ux%u @ %u.%03u Hz, pitch %u, %llu bytes",
          di, fD->head, m->width, m->height, m->refresh_mhz / 1000, m->refresh_mhz % 1000, fD->buf[0].pitch, fD->buf[0].size);
    if (PE_parse_boot_argn("nvgfbbpc", nullptr, 0) || fD->color_bpc || fD->color_format || fD->vibrance)   /* all 0 = refused */
        FBLOG("color: asked and accepted bpc %u format %u vibrance %d", fD->color_bpc, fD->color_format, fD->vibrance);
    fHead = (SInt32)fD->head;
    {
        NvBool pending = NV_FALSE;
        const NvBool ok = fTable.getFlipPendingStatus ?
            fTable.getFlipPendingStatus(fD->dev, fD->head, NVKMS_KAPI_LAYER_PRIMARY_IDX, &pending) : NV_FALSE;
        FBLOG("modeset reply: flipResult %d, primary surface %p (%ux%u in a %ux%u buffer, pitch %u), flip pending %d (query %d)",
              (int)fD->reply.flipResult, fD->buf[0].surf, m->width, m->height, fD->buf[0].width, fD->buf[0].height,
              fD->buf[0].pitch, (int)pending, (int)ok);
    }
    fDiagVbl0 = fVblCount;
    if (!fAperture && !publishAperture()) { fLit = false; FBLOG("no BAR1 range for the scanout: WindowServer cannot draw"); return kIOReturnNoResources; }
    fLit = true;
    if (realloc) clearFront();   /* new memory only: through the KAPI kernel mapping (bridge) or the aperture (target) */
    else FBLOG("same scanout buffer: aperture and contents kept");
    /* C-161: the firmware console's VRAM stays reserved (no framebufferConsoleDisabled). Given back, the RM hands it to
     * the next allocation while the platform console can still write through its old address (black, only the cursor);
     * nvidia-drm gives it back only when its fbdev has removed the firmware framebuffer, which macOS never does. */
    vblankRegister();
    /* Device exports exist before EDID enumeration/modeset. Only signal
     * readiness after a successful mode and the real BAR1 aperture exist. */
    setProperty("NVGFBScanoutReady", kOSBooleanTrue);
    if (fDiagCall && !fStopping) {   /* the same probe again 500 ms later: vblanks counted, flip state, readback */
        uint64_t dl;
        clock_interval_to_deadline(500, kMillisecondScale, &dl);
        retain();
        if (thread_call_enter_delayed(fDiagCall, dl)) release();
    }
    return kIOReturnSuccess;
}

/* The first scanout of the boot shows the firmware's picture (the Apple logo and its progress bar as they were when the
 * RM started), centred on its background colour, instead of black: XnuNvgRM copied it before it booted the GPU
 * ("nvgBootScreen"). Once per boot; a picture of one flat value (an unreadable window) is not shown. */
bool NVGFramebuffer::paintBootScreen(void *va, NvU32 pitch, NvU32 w, NvU32 h, NvU32 rows)
{
    static volatile UInt32 once;
    if (!OSCompareAndSwap(0, 1, &once)) return false;
    IOService *rm = getProvider();
    while (rm && strcmp(rm->getMetaClass()->getClassName(), "XnuNvgRM") != 0) rm = rm->getProvider();
    if (!rm) return false;
    const OSSymbol *take = OSSymbol::withCString("nvgBootScreen"), *done = OSSymbol::withCString("nvgBootScreenDone");
    void *img = nullptr; UInt32 dims[3] = { 0, 0, 0 };
    const IOReturn r = take ? rm->callPlatformFunction(take, false, &img, dims, nullptr, nullptr) : kIOReturnNoMemory;
    bool painted = false;
    if (r == kIOReturnSuccess && img && dims[0] && dims[1] && dims[2] >= dims[0] * 4 && rows >= h && pitch >= w * 4) {
        const UInt32 *im = (const UInt32 *)img, pp = dims[2] / 4, iw = dims[0], ih = dims[1], v0 = im[0];
        const bool flat = im[(size_t)(ih / 2) * pp + iw / 2] == v0 && im[(size_t)(ih / 3) * pp + iw / 3] == v0 &&
                          im[(size_t)(2 * ih / 3) * pp + 2 * iw / 3] == v0 && im[(size_t)(ih - 1) * pp + iw - 1] == v0;
        if (!flat) {
            const UInt32 cw = iw < w ? iw : w, ch = ih < h ? ih : h;
            const UInt32 dx = (w - cw) / 2, dy = (h - ch) / 2, sx = (iw - cw) / 2, sy = (ih - ch) / 2, ppx = pitch / 4;
            for (UInt32 y = 0; y < rows; y++) {
                UInt32 *row = (UInt32 *)((uint8_t *)va + (size_t)y * pitch);
                if (y < dy || y >= dy + ch) { for (UInt32 x = 0; x < ppx; x++) row[x] = v0; continue; }
                const UInt32 *src = im + (size_t)(sy + y - dy) * pp + sx;
                for (UInt32 x = 0; x < dx; x++) row[x] = v0;
                bcopy(src, row + dx, (size_t)cw * 4);
                for (UInt32 x = dx + cw; x < ppx; x++) row[x] = v0;
            }
            painted = true;
            FBLOG("boot screen: the firmware's %ux%u picture shown on the first scanout (%ux%u)", iw, ih, w, h);
        } else FBLOG("boot screen: the copy is one flat value 0x%08x, black instead", v0);
    } else FBLOG("boot screen: none from the RM (0x%x)", r);
    if (done) rm->callPlatformFunction(done, false, nullptr, nullptr, nullptr, nullptr);
    if (take) take->release();
    if (done) done->release();
    return painted;
}

void NVGFramebuffer::clearFront()
{
    if (fD->flip.front >= NVGFB_NUM_BUFFERS) return;
    struct nvgfb_buffer *b = &fD->buf[fD->flip.front];
    void *va = b->kva;
    IOMemoryMap *map = nullptr;
    if (!va && fAperture) {   /* target: a CPU mapping of the BAR1 range already published, no second BAR1 mapping */
        map = fAperture->createMappingInTask(kernel_task, 0, kIOMapAnywhere | kIOMapWriteCombineCache);
        va = map ? (void *)map->getVirtualAddress() : nullptr;
    }
    if (!va || !nvgfb_scanout_span(b->pitch, b->width, b->height, b->size,
                                   map ? map->getLength() : b->size)) {
        if (map) map->release();
        FBLOG("scanout not cleared: missing or invalid CPU mapping");
        return;
    }
    int pattern = 0;
    pattern = (nvgfbArgs() & NVGFB_ARG_PATTERN) != 0;
    const struct nvgfb_display *p = activeDisplay();
    NvU32 vw = 0, vh = 0;
    if (p && fD->mode < p->nmodes) nvgfb_desk_dims(fD, &p->modes[fD->mode], &vw, &vh);
    const bool modeOk = vw && vw <= b->width && vh <= b->height;
    if (pattern && modeOk) {
        bzero(va, (size_t)b->pitch * b->height);
        nvgfb_pattern(va, b->pitch, vw, vh);   /* the visible rectangle */
        FBLOG("test pattern drawn on the scanout (nvgfbpattern=1)");
    } else if (!(modeOk && paintBootScreen(va, b->pitch, vw, vh, b->height))) {
        bzero(va, (size_t)b->pitch * b->height);
    }
    if (map) map->release();
    scanoutProbe("after draw");
}

/* Read-only diagnostic: never modify a live compositor surface. */
void NVGFramebuffer::scanoutProbe(const char *when)
{
    struct nvgfb_buffer *b = &fD->buf[0];
    const struct nvgfb_display *p = activeDisplay();
    if (!fAperture || !p || fD->mode >= p->nmodes || fD->flip.front != 0 ||
        fD->flip.queued != NVGFB_NO_INDEX) { FBLOG("probe %s: no stable local scanout", when); return; }
    IOMemoryMap *map = fAperture->createMappingInTask(kernel_task, 0, kIOMapAnywhere | kIOMapWriteCombineCache);
    if (!map) { FBLOG("probe %s: no CPU mapping of the aperture", when); return; }
    volatile UInt32 *va = (volatile UInt32 *)map->getVirtualAddress();
    const NvU32 w = p->modes[fD->mode].width, h = p->modes[fD->mode].height;
    if (!va || w > b->width || h > b->height || !nvgfb_scanout_span(b->pitch, w, h, b->size, map->getLength())) {
        map->release(); FBLOG("probe %s: invalid scanout span", when); return;
    }
    const bool pat = (nvgfbArgs() & NVGFB_ARG_PATTERN) != 0;
    const NvU32 px[3][2] = { { w / 16, h / 6 }, { w / 2, h / 3 }, { w / 2, (h * 5) / 6 } };
    UInt32 got[3], want[3];
    for (int i = 0; i < 3; i++) {
        got[i] = va[((NvU64)px[i][1] * b->pitch) / 4 + px[i][0]];
        want[i] = pat ? nvgfb_pattern_pixel(px[i][0], px[i][1], w, h) : 0;
    }
    FBLOG("probe %s: vblanks +%lld, (%u,%u) 0x%08x/0x%08x, (%u,%u) 0x%08x/0x%08x, (%u,%u) 0x%08x/0x%08x",
          when, (long long)(fVblCount - fDiagVbl0),
          px[0][0], px[0][1], got[0], want[0], px[1][0], px[1][1], got[1], want[1], px[2][0], px[2][1], got[2], want[2]);
    map->release();
}

void NVGFramebuffer::diagFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)p;
    if (!fb->fStopping && fb->fGate) fb->fGate->runAction(gDiag);
    fb->release();
}

IOReturn NVGFramebuffer::gDiag(OSObject *o, void *, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (fb->fStopping || !fb->fLit) return kIOReturnSuccess;
    NvBool pending = NV_FALSE;
    const NvBool ok = fb->fTable.getFlipPendingStatus ?
        fb->fTable.getFlipPendingStatus(fb->fD->dev, fb->fD->head, NVKMS_KAPI_LAYER_PRIMARY_IDX, &pending) : NV_FALSE;
    FBLOG("500 ms after modeset: head %u flip pending %d (query %d), flips completed %llu", fb->fD->head, (int)pending,
          (int)ok, (unsigned long long)fb->fD->flip.completed);
    fb->scanoutProbe("+500 ms");
    fb->publishFlipStats();   /* ioreg nvgfb-flips exists from the first modeset on */
    return kIOReturnSuccess;
}

bool NVGFramebuffer::publishAperture()
{
    /* The aperture is always a home buffer: while WindowServer flips its own surfaces (front == NVGFB_EXT_BUF) that is
     * buf[0], as nvgfb_head_power wakes on (K1 13-dic: a refused DSR mode could not put the aperture back, lit 0, black) */
    const NvU32 bi = fD->flip.front == NVGFB_EXT_BUF ? 0 : fD->flip.front;
    if (bi >= NVGFB_NUM_BUFFERS) return false;
    struct nvgfb_buffer *b = &fD->buf[bi];
    if (!b->mem || !b->size || !nvgfb_scanout_span(b->pitch, b->width, b->height, b->size, b->size)) return false;
    NvU64 phys = 0;
    NvU64 len = 0;
    /* NVGDisplay maps the memory through BAR1 (mapMemory USER, GC6 held) until the matching put. */
    if (!fDisp.mem_bar1(fD->dev, b->mem, &phys, &len)) return false;
    fApertureMem = b->mem;
    if (len < b->size) { FBLOG("BAR1 range %llu < scanout %llu", len, b->size); releaseAperture(); return false; }
    if (!phys || b->size - 1 > ~(NvU64)0 - phys) { releaseAperture(); return false; }
    fAperture = IODeviceMemory::withRange((IOPhysicalAddress)phys, (IOPhysicalLength)b->size);
    if (!fAperture) { releaseAperture(); return false; }
    FBLOG("aperture: BAR1 0x%llx + %llu", phys, b->size);
    return true;
}

/* Gate or stop path only. WindowServer's mapping of the old range dies with it; IOFramebuffer re-reads the
 * aperture after the mode change it is told about. */
void NVGFramebuffer::releaseAperture()
{
    if (fAperture) { fAperture->release(); fAperture = nullptr; }
    if (fApertureMem) {
        if (fD && fOpened) fDisp.mem_bar1_put(fD->dev, fApertureMem);
        fApertureMem = nullptr;
    }
}

void NVGFramebuffer::vblankRegister()
{
    if (!fTable.registerVblankIntrCallback || fHead < 0) { FBLOG("no hardware vblank callback in this KAPI"); return; }
    fVblCb = fTable.registerVblankIntrCallback(fD->dev, (NvU32)fHead, kapiVblank, (NvU64)(uintptr_t)this);
    FBLOG("vblank callback on head %d: %s", fHead, fVblCb ? "registered" : "REFUSED");
}

void NVGFramebuffer::vblankUnregister()
{
    if (fVblCb && fTable.unregisterVblankIntrCallback && fHead >= 0)
        fTable.unregisterVblankIntrCallback(fD->dev, (NvU32)fHead, fVblCb);
    fVblCb = nullptr;
}

/* ---- modes ----------------------------------------------------------------------------------------------------- */
/* Mode IDs are 1 + index in the active display's list (sorted; stable for a given EDID). */

const struct nvgfb_display *NVGFramebuffer::activeDisplay() const
{
    if (!fD || !fOpened || fD->active_disp >= fD->ndisplays || fD->active_disp >= NVGFB_MAX_DISPLAYS) return nullptr;
    return &fD->disp[fD->active_disp];
}

NvU32 NVGFramebuffer::modeIndex(IODisplayModeID id) const
{
    const struct nvgfb_display *p = activeDisplay();
    if (!p) return NVGFB_NO_INDEX;
    if (id >= 1 && (NvU32)id <= p->nmodes) return (NvU32)id - 1;
    const int s = dtSlot(id);
    return s < 0 ? NVGFB_NO_INDEX : dtBase(fDt[s], nullptr);
}

int NVGFramebuffer::dtSlot(IODisplayModeID id) const
{
    if (!fXformArg) return -1;
    for (NvU32 i = 0; i < fNDt; i++) if ((IODisplayModeID)dtModeId(fDt[i]) == id) return (int)i;
    return -1;
}

static void dtReq(const IODetailedTimingInformationV2 &t, struct nvgfb_dtrot_req *r)
{
    r->pixel_clock = t.pixelClock; r->h_active = t.horizontalActive; r->v_active = t.verticalActive;
    r->h_scaled = t.horizontalScaled; r->v_scaled = t.verticalScaled; r->scaler_flags = t.scalerFlags;
    r->h_inset = t.horizontalScaledInset; r->v_inset = t.verticalScaledInset;
    r->borders = t.horizontalBorderLeft | t.horizontalBorderRight | t.verticalBorderTop | t.verticalBorderBottom;
}

NvU32 NVGFramebuffer::dtBase(const IODetailedTimingInformationV2 &t, const char **why) const
{
    const struct nvgfb_display *p = activeDisplay();
    if (why) *why = "no display";
    if (!p) return NVGFB_NO_INDEX;
    struct nvgfb_dtrot_raster ras[NVGFB_MAX_MODES];
    NvU32 map[NVGFB_MAX_MODES], n = 0;
    for (NvU32 i = 0; i < p->nmodes && n < NVGFB_MAX_MODES; i++) {
        if (p->modes[i].scaled) continue;
        ras[n].w = p->modes[i].width; ras[n].h = p->modes[i].height; ras[n].pixel_clock = p->modes[i].kmode.timings.pixelClockHz;
        map[n++] = i;
    }
    struct nvgfb_dtrot_req r;
    dtReq(t, &r);
    const bool hi = hidpiOn(p) && p->native < p->nmodes;
    const int k = nvgfb_dtrot_verdict(&r, ras, n, hi ? p->modes[p->native].width : 0, hi ? p->modes[p->native].height : 0, why);
    return k < 0 ? NVGFB_NO_INDEX : map[k];
}

/* CoreDisplay asks about each timing it builds; with kIOScaleCanRotate those include the rotated ones. */
/* The native (EDID preferred) mode's timing; all zero without one. */
static struct nvgfb_dt_totals dtNativeTotals(const struct nvgfb_display *p)
{
    for (NvU32 m = 0; p && m < p->nmodes; m++) {
        if (!p->modes[m].native) continue;
        const auto &k = p->modes[m].kmode.timings;
        return { k.pixelClockHz, p->modes[m].width, p->modes[m].height, k.hTotal, k.vTotal };
    }
    return {};
}

IOReturn NVGFramebuffer::validateDetailedTiming(void *description, IOByteCount size)
{
    IODetailedTimingInformationV2 *t = nullptr;
    if (size == sizeof(IOFBDisplayModeDescription)) t = &((IOFBDisplayModeDescription *)description)->timingInfo.detailedInfo.v2;
    else if (size == sizeof(IODetailedTimingInformationV2)) t = (IODetailedTimingInformationV2 *)description;
    if (!fXformArg || !t) return kIOReturnUnsupported;
    const char *why = nullptr;
    NvU32 base = NVGFB_NO_INDEX;
    struct nvgfb_dt_totals nat = {};
    readGated([&]() -> IOReturn { base = dtBase(*t, &why); nat = dtNativeTotals(activeDisplay()); return kIOReturnSuccess; });
    if (fDtLogs < 24 || base != NVGFB_NO_INDEX) {
        fDtLogs++;
        FBLOG("validateDetailedTiming %ux%u desktop %ux%u flags 0x%x dr 0x%x pclk %llu -> %s", (unsigned)t->horizontalActive,
              (unsigned)t->verticalActive, (unsigned)t->horizontalScaled, (unsigned)t->verticalScaled, (unsigned)t->scalerFlags,
              (unsigned)t->dynamicRange, (unsigned long long)t->pixelClock, base != NVGFB_NO_INDEX ? "OK" : why);
    }
    if (base == NVGFB_NO_INDEX) return kIOReturnUnsupportedMode;
    struct nvgfb_dtrot_req r;
    dtReq(*t, &r);
    if (nvgfb_dt_refuse_hdr_twin(t->dynamicRange == kIODynamicRangeHDR10, &r, t->horizontalActive + t->horizontalBlanking,
                                 t->verticalActive + t->verticalBlanking, &nat)) {
        FBLOG("validateDetailedTiming: HDR10 copy of the native mode refused (IOKit would make it the default mode)");
        return kIOReturnUnsupportedMode;
    }
    if (!t->minPixelClock) t->minPixelClock = t->pixelClock;
    if (!t->maxPixelClock) t->maxPixelClock = t->pixelClock;
    if (size == sizeof(IOFBDisplayModeDescription)) {
        IODisplayModeInformation *info = &((IOFBDisplayModeDescription *)description)->info;
        const UInt64 tot = (UInt64)(t->horizontalActive + t->horizontalBlanking) * (t->verticalActive + t->verticalBlanking);
        info->nominalWidth = t->horizontalScaled ? t->horizontalScaled : t->horizontalActive;
        info->nominalHeight = t->verticalScaled ? t->verticalScaled : t->verticalActive;
        info->refreshRate = tot ? (IOFixed1616)((t->pixelClock << 16) / tot) : 0;
        info->maxDepthIndex = 0;
        info->flags |= kDisplayModeAcceleratorBackedFlag;
    }
    return kIOReturnSuccess;
}

IOReturn NVGFramebuffer::setDetailedTimings(OSArray *array)
{
    if (!fXformArg) return kIOReturnUnsupported;
    if (!array) {
        readGated([&]() -> IOReturn { fNDt = 0; return kIOReturnSuccess; });
        removeProperty(kIOFBDetailedTimingsKey);
        return kIOReturnSuccess;
    }
    NvU32 kept = 0, offered = array->getCount();
    readGated([&]() -> IOReturn {
        const struct nvgfb_display *p = activeDisplay();
        fNDt = 0;
        for (NvU32 i = 0; i < offered && fNDt < kNVGFBMaxDt; i++) {
            OSData *od = OSDynamicCast(OSData, array->getObject(i));
            if (!od || od->getLength() < sizeof(IODetailedTimingInformationV2)) continue;
            IODetailedTimingInformationV2 t;
            bcopy(od->getBytesNoCopy(), &t, sizeof t);
            const IODisplayModeID id = (IODisplayModeID)dtModeId(t);
            if (p && id >= 1 && (NvU32)id <= p->nmodes) continue;   /* would shadow a plain mode id */
            if (dtBase(t, nullptr) == NVGFB_NO_INDEX) continue;      /* not one of our rasters */
            struct nvgfb_dtrot_req r;
            dtReq(t, &r);
            const struct nvgfb_dt_totals nat = dtNativeTotals(p);
            if (nvgfb_dt_twins_native(&r, t.horizontalActive + t.horizontalBlanking,   /* it would take the default */
                                      t.verticalActive + t.verticalBlanking, &nat)) continue;
            FBLOG("setDetailedTimings: kept 0x%x raster %ux%u desktop %ux%u flags 0x%x dr 0x%x pclk %llu", (unsigned)id,
                  (unsigned)t.horizontalActive, (unsigned)t.verticalActive, (unsigned)t.horizontalScaled, (unsigned)t.verticalScaled,
                  (unsigned)t.scalerFlags, (unsigned)t.dynamicRange, (unsigned long long)t.pixelClock);
            fDt[fNDt++] = t;
        }
        kept = fNDt;
        if (fCurDtId && dtSlot(fCurDtId) < 0) fCurDtId = 0;
        return kIOReturnSuccess;
    });
    setProperty(kIOFBDetailedTimingsKey, array);
    if (fXform & 1u) publishRotatedSizes();   /* WindowServer may have replaced the display's attributes since */
    FBLOG("setDetailedTimings: %u timings from macOS, %u kept", (unsigned)offered, (unsigned)kept);
    return kIOReturnSuccess;
}

/* CoreDisplay only builds rotated timings for the desktop sizes the display offers: with the axes swapped, give the
 * display nub (IODisplayConnect's child) the native raster as a scale resolution, which CoreDisplay turns; take back
 * only what this driver put there, so a display override's own HiDPI sizes stay. */
void NVGFramebuffer::rotFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *me = (NVGFramebuffer *)p;
    if (!me->fStopping) {
        if (me->publishRotatedSizes()) {
            /* CoreDisplay built the mode list before the sizes were there: ask it to look again, once per rotation,
             * then look once more after 1 s in case WindowServer replaced the attributes. Not a connection change:
             * K1 14-dic (0642) WindowServer stopped presenting (black) after one, until the rotation was undone. */
            if (!me->fRotProbed && me->fRotSizesOurs) {
                me->fRotProbed = true;
                const IOReturn r = me->requestProbe(kIOFBUserRequestProbe);
                FBLOG("rotation 0x%x: sizes in place after %u tries, probe 0x%x", (unsigned)me->fXform, me->fRotTries, r);
                me->fRotTries = 0;
                uint64_t dl; clock_interval_to_deadline(1000, kMillisecondScale, &dl);
                me->retain(); if (thread_call_enter_delayed(me->fRotCall, dl)) me->release();
            }
        } else if (++me->fRotTries < 40) {
            uint64_t dl; clock_interval_to_deadline(250, kMillisecondScale, &dl);
            me->retain(); if (thread_call_enter_delayed(me->fRotCall, dl)) me->release();
        } else FBLOG("rotation 0x%x: the display never came back with its attributes (10 s)", (unsigned)me->fXform);
    }
    me->release();
}

bool NVGFramebuffer::publishRotatedSizes()
{
    NvU32 w = 0, h = 0;
    readGated([&]() -> IOReturn {
        const struct nvgfb_display *p = activeDisplay();
        if (p && p->native < p->nmodes) { w = p->modes[p->native].width; h = p->modes[p->native].height; }
        return kIOReturnSuccess;
    });
    /* the entry that holds WindowServer's IODisplayAttributes: the display under IODisplayConnect, searched through the
     * whole subtree (K1 14-dic: the direct child of IODisplayConnect was not it, "no display nub") */
    IORegistryEntry *disp = nullptr;
    if (IORegistryIterator *it = IORegistryIterator::iterateOver(this, gIOServicePlane, kIORegistryIterateRecursively)) {
        while (IORegistryEntry *e = it->getNextObject()) {
            OSObject *o = e->copyProperty("IODisplayAttributes");
            const bool hit = OSDynamicCast(OSDictionary, o) != nullptr;
            if (o) o->release();
            if (hit) { disp = e; disp->retain(); break; }
        }
        it->release();
    }
    if (!disp && fRotTries + 1 >= 40) {   /* say what the subtree and the IODisplayConnects hold, to find where the attributes live */
        char line[512]; size_t n = 0; line[0] = 0;
        if (IORegistryIterator *it = IORegistryIterator::iterateOver(this, gIOServicePlane, kIORegistryIterateRecursively)) {
            while (IORegistryEntry *e = it->getNextObject())
                n += (size_t)snprintf(line + n, n < sizeof line ? sizeof line - n : 0, " %s", e->getMetaClass()->getClassName());
            it->release();
        }
        FBLOG("rotation: subtree of %s:%s", getName(), line);
        if (OSIterator *gi = IOService::getMatchingServices(IOService::serviceMatching("IODisplayConnect"))) {
            while (IOService *c = OSDynamicCast(IOService, gi->getNextObject())) {
                IOService *par = c->getProvider();
                FBLOG("rotation: IODisplayConnect under %s (%s)", par ? par->getName() : "-", par == this ? "this" : "other");
                if (disp) continue;
                /* the attributes on the connect itself or below it */
                if (IORegistryIterator *ci = IORegistryIterator::iterateOver(c, gIOServicePlane, kIORegistryIterateRecursively)) {
                    for (IORegistryEntry *e = c; e && !disp; e = ci->getNextObject()) {
                        OSObject *o = e->copyProperty("IODisplayAttributes");
                        if (OSDynamicCast(OSDictionary, o) && par == this) { disp = e; disp->retain(); }
                        if (o) o->release();
                    }
                    ci->release();
                }
            }
            gi->release();
        }
    }
    if (!disp) { if (fRotTries == 0) FBLOG("rotation 0x%x: no entry with IODisplayAttributes yet", (unsigned)fXform); return false; }
    const bool want = (fXform & 1u) && w && h;   /* kIOFBSwapAxes */
    OSObject *ao = disp->copyProperty("IODisplayAttributes");
    OSDictionary *attrs = OSDynamicCast(OSDictionary, ao);
    if (!attrs) { if (ao) ao->release(); disp->release(); return false; }
    const bool have = attrs->getObject("scale-resolutions") != nullptr;
    if (!want && (!have || !fRotSizesOurs)) { attrs->release(); disp->release(); return true; }
    OSDictionary *d = OSDictionary::withDictionary(attrs);
    attrs->release();
    if (!d) { disp->release(); return false; }
    if (!want) d->removeObject("scale-resolutions");
    else {
        /* entry: width, height, flags, 0, mode flags, big endian (the layout of a display override's scale-resolutions) */
        const UInt32 e[5] = { OSSwapHostToBigInt32(w), OSSwapHostToBigInt32(h), OSSwapHostToBigInt32(0x3), 0,
                              OSSwapHostToBigInt32(kDisplayModeValidForMirroringFlag) };
        OSData *od = OSData::withBytes(e, sizeof e);
        OSArray *a = od ? OSArray::withObjects((const OSObject **)&od, 1) : nullptr;
        if (od) od->release();
        if (!a) { d->release(); disp->release(); return false; }
        d->setObject("scale-resolutions", a);
        a->release();
    }
    fRotSizesOurs = want;
    disp->setProperty("IODisplayAttributes", d);
    d->release();
    FBLOG("rotation 0x%x: scale-resolutions %s (%ux%u) on %s", (unsigned)fXform, want ? "offered" : "withdrawn", w, h, disp->getName());
    disp->release();
    return true;
}

const char *NVGFramebuffer::getPixelFormats() { static const char f[] = IO32BitDirectPixels "\0"; return f; }

void NVGFramebuffer::logNotReady(const char *who)
{
    if (fNotReadyLogs >= 8) return;
    fNotReadyLogs++;
    FBLOG("%s: no display yet (opened %d, lit %d, active dpy %d, mode %d)", who, fOpened, fLit,
          fD ? (int)fD->active_disp : -2, fD ? (int)fD->mode : -2);
}

IOItemCount NVGFramebuffer::getDisplayModeCount()
{
    IOItemCount count = 0;
    readGated([&]() -> IOReturn {
        const struct nvgfb_display *p = activeDisplay();
        count = p ? p->nmodes + (fXformArg ? fNDt : 0) : 0; return kIOReturnSuccess;
    });
    return count;
}

IOReturn NVGFramebuffer::getDisplayModes(IODisplayModeID *all)
{
    return readGated([&]() -> IOReturn {
    const struct nvgfb_display *p = activeDisplay();
    if (!p || !all) return kIOReturnNotReady;
    for (NvU32 i = 0; i < p->nmodes; i++) all[i] = (IODisplayModeID)(i + 1);
    if (fXformArg) for (NvU32 i = 0; i < fNDt; i++) all[p->nmodes + i] = (IODisplayModeID)dtModeId(fDt[i]);
    return kIOReturnSuccess;
    });
}

IOReturn NVGFramebuffer::getInformationForDisplayMode(IODisplayModeID mode, IODisplayModeInformation *info)
{
    return readGated([&]() -> IOReturn {
    NvU32 mi = modeIndex(mode);
    if (mi == NVGFB_NO_INDEX || !info) return kIOReturnBadArgument;
    const struct nvgfb_mode *m = &activeDisplay()->modes[mi];
    bzero(info, sizeof *info);
    info->nominalWidth = m->width;
    info->nominalHeight = m->height;
    info->refreshRate = (IOFixed1616)(((UInt64)m->refresh_mhz << 16) / 1000u);
    info->maxDepthIndex = 0;
    info->flags = kDisplayModeValidFlag | kDisplayModeSafeFlag |
                  (m->native ? (kDisplayModeDefaultFlag | kDisplayModeNativeFlag) : 0);   /* native = EDID preferred */
    info->imageWidth = (UInt16)(m->kmode.timings.widthMM > 0xffff ? 0xffff : m->kmode.timings.widthMM);
    info->imageHeight = (UInt16)(m->kmode.timings.heightMM > 0xffff ? 0xffff : m->kmode.timings.heightMM);
    const int ds = dtSlot(mode);
    if (ds >= 0) {   /* a rotated or scaled timing: WindowServer draws the desktop and the head fits it into the raster */
        info->nominalWidth = fDt[ds].horizontalScaled ? fDt[ds].horizontalScaled : fDt[ds].horizontalActive;
        info->nominalHeight = fDt[ds].verticalScaled ? fDt[ds].verticalScaled : fDt[ds].verticalActive;
        info->flags = kDisplayModeValidFlag | kDisplayModeSafeFlag | kDisplayModeAcceleratorBackedFlag;
        /* a desktop of another size than the raster (turned when the axes are swapped) stays out of macOS's mode list,
         * and no HiDPI size shows, without ValidForHiRes (as the reference; K1 23-dic: 2560x1440 on 1080p validated,
         * no HiDPI mode offered) */
        const bool turned = (fDt[ds].scalerFlags & NVGFB_SCALE_SWAP_AXES) != 0;
        if (fDt[ds].horizontalScaled && fDt[ds].verticalScaled &&
            (fDt[ds].horizontalScaled != (turned ? fDt[ds].verticalActive : fDt[ds].horizontalActive) ||
             fDt[ds].verticalScaled != (turned ? fDt[ds].horizontalActive : fDt[ds].verticalActive)))
            info->flags |= kDisplayModeNotPresetFlag | kDisplayModeValidForHiResFlag;
    }
    return kIOReturnSuccess;
    });
}

IOReturn NVGFramebuffer::getPixelInformation(IODisplayModeID mode, IOIndex depth, IOPixelAperture ap, IOPixelInformation *pi)
{
    return readGated([&]() -> IOReturn {
    /* The family's initial mode-0 query means current here, but only if a
     * real mode has already been programmed. Never allow mode 0 to set one. */
    NvU32 mi = mode == 0 && activeDisplay() && fD->mode < activeDisplay()->nmodes
             ? fD->mode : modeIndex(mode);
    if (mi == NVGFB_NO_INDEX || depth != 0 || ap != kIOFBSystemAperture || !pi) {
        if (__atomic_fetch_add(&fPixelRejectLogs, 1u, __ATOMIC_RELAXED) < 16)
            FBLOG("getPixelInformation refused: mode 0x%x depth %u aperture %u info %s opened %d lit %d active %d current %d",
                  (unsigned)mode, (unsigned)depth, (unsigned)ap, pi ? "yes" : "no", fOpened, fLit,
                  fD ? (int)fD->active_disp : -2, fD ? (int)fD->mode : -2);
        return kIOReturnBadArgument;
    }
    const struct nvgfb_mode *m = &activeDisplay()->modes[mi];
    bzero(pi, sizeof *pi);
    NvU32 sw = 0;
    nvgfb_scanout_dims_rot(fD, activeDisplay(), &sw, nullptr);
    pi->bytesPerRow = nvgfb_pitch(sw, 4, fD->caps.pitch_align);   /* the shared scanout buffer's pitch (largest mode) */
    pi->bitsPerPixel = 32;
    pi->pixelType = kIORGBDirectPixels;
    pi->componentCount = 3;
    pi->bitsPerComponent = 8;
    pi->componentMasks[0] = 0x00ff0000; pi->componentMasks[1] = 0x0000ff00; pi->componentMasks[2] = 0x000000ff;
    strlcpy(pi->pixelFormat, IO32BitDirectPixels, sizeof pi->pixelFormat);
    NvU32 aw = 0, ah = 0;
    nvgfb_src_dims(fD, m, &aw, &ah);   /* the size WindowServer draws: sides swapped at 90/270 */
    if (fD->desk_w && mode && dtSlot(mode) < 0) { aw = m->width; ah = m->height; }   /* a plain mode asked while a HiDPI one is on */
    {   /* a rotated timing (mode 0 = current): the turned desktop */
        const int ds = dtSlot(mode ? mode : fCurDtId);
        if (ds >= 0 && (mode || fCurDtId)) {
            nvgfb_dtrot_desktop(m->width, m->height, fDt[ds].scalerFlags, &aw, &ah);
            const bool hi = hidpiOn(activeDisplay()) && !(fDt[ds].scalerFlags & NVGFB_SCALE_ROTATE_MASK) &&
                            fDt[ds].horizontalScaled > m->width;
            if (hi) { aw = fDt[ds].horizontalScaled; ah = fDt[ds].verticalScaled; }
            pi->bytesPerRow = nvgfb_pitch(hi && sw > aw ? sw : aw, 4, fD->caps.pitch_align);
        }
    }
    pi->activeWidth = aw;
    pi->activeHeight = ah;
    return kIOReturnSuccess;
    });
}

IOReturn NVGFramebuffer::getCurrentDisplayMode(IODisplayModeID *mode, IOIndex *depth)
{
    return readGated([&]() -> IOReturn {
    /* the last mode set, also while a hotplug relights it: CoreDisplay otherwise asks for mode 0 */
    const struct nvgfb_display *p = activeDisplay();
    if (!p || fD->mode == NVGFB_NO_INDEX || fD->mode >= p->nmodes) { logNotReady("getCurrentDisplayMode"); return kIOReturnNotReady; }
    if (mode) *mode = fCurDtId && dtSlot(fCurDtId) >= 0 && modeIndex(fCurDtId) == fD->mode ? fCurDtId : (IODisplayModeID)(fD->mode + 1);
    if (depth) *depth = 0;
    return kIOReturnSuccess;
    });
}

/* The mode IOFramebuffer starts in: the EDID-preferred timing (K1 boot 12 came up at 1920x1080 @ 84.9 Hz) */
IOReturn NVGFramebuffer::getStartupDisplayMode(IODisplayModeID *mode, IOIndex *depth)
{
    return readGated([&]() -> IOReturn {
    const struct nvgfb_display *p = activeDisplay();
    if (!p || p->native == NVGFB_NO_INDEX) return kIOReturnUnsupported;
    if (mode) *mode = (IODisplayModeID)(p->native + 1);
    if (depth) *depth = 0;
    return kIOReturnSuccess;
    });
}

IOReturn NVGFramebuffer::setDisplayMode(IODisplayModeID mode, IOIndex depth)
{
    if (depth != 0) return kIOReturnUnsupported;
    return fGate ? fGate->runAction(gSetMode, (void *)(uintptr_t)mode) : kIOReturnNotReady;
}

/* HDR10 chosen as a mode (an HDR10 timing): the sink's own luminance until IOGraphics sends content metadata. Turns off
 * only what a mode turned on. */
void NVGFramebuffer::hdrFromMode(bool on)
{
    const struct nvgfb_display *p = activeDisplay();
    struct nvgfb_hdr_caps hc = {};
    if (on && p && nvgfb_hdr_parse(p->edid, p->edid_len, &hc)) {
        struct nvgfb_hdr_meta m;
        nvgfb_hdr_meta(&hc, &m);
        struct NvKmsHDRStaticMetadata md = {};
        for (int i = 0; i < 3; i++) { md.displayPrimaries[i].x = m.prim_x[i]; md.displayPrimaries[i].y = m.prim_y[i]; }
        md.whitePoint.x = m.white_x; md.whitePoint.y = m.white_y;
        md.maxDisplayMasteringLuminance = m.max_lum; md.minDisplayMasteringLuminance = m.min_lum;
        md.maxCLL = m.max_cll; md.maxFALL = m.max_fall;
        fHdrByMode = nvgfb_set_hdr(fD, &md) == NVGFB_OK;
    } else if (!on && fHdrByMode) {
        nvgfb_set_hdr(fD, nullptr);
        fHdrByMode = false;
    }
}

IOReturn NVGFramebuffer::gSetMode(OSObject *o, void *mode, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    SnapOnExit snap_ = { fb };
    NvU32 mi = fb->modeIndex((IODisplayModeID)(uintptr_t)mode);
    if (mi == NVGFB_NO_INDEX) return kIOReturnBadArgument;
    if (!nvgfb_hp_can_flip(&fb->fHP)) return kIOReturnNotReady;
    /* the head never turns the frame: a rotated timing (nvgfb_dtrot.h) is composited by WindowServer into the raster
     * of its base mode, so the mode set is that plain mode */
    bool rotChanged = false;
    if (fb->fD->rot != NVKMS_ROTATION_0 && nvgfb_set_rotation(fb->fD, NVKMS_ROTATION_0) == NVGFB_OK) rotChanged = true;
    const IODisplayModeID want = (IODisplayModeID)(uintptr_t)mode;
    const IODisplayModeID dtId = fb->dtSlot(want) >= 0 ? want : 0;
    const NvU32 wasW = fb->fD->desk_w, wasH = fb->fD->desk_h;
    NvU32 deskW = 0, deskH = 0;
    const int slot = dtId ? fb->dtSlot(dtId) : -1;
    if (fb->hidpiOn(fb->activeDisplay()) && slot >= 0 && !(fb->fDt[slot].scalerFlags & NVGFB_SCALE_ROTATE_MASK) &&
        (fb->fDt[slot].horizontalScaled > fb->fDt[slot].horizontalActive || fb->fDt[slot].verticalScaled > fb->fDt[slot].verticalActive)) {
        deskW = fb->fDt[slot].horizontalScaled; deskH = fb->fDt[slot].verticalScaled;
    }
    const bool wasHdr = fb->fHdrByMode;
    const bool hdr = fb->fHdrArg && fb->fHdrSink && slot >= 0 && fb->fDt[slot].dynamicRange == kIODynamicRangeHDR10;
    if (fb->fLit && mi == fb->fD->mode && !rotChanged && deskW == wasW && deskH == wasH && hdr == wasHdr) { fb->fCurDtId = dtId; return kIOReturnSuccess; }
    if (fb->fHP.state == NVGFB_HP_STALE) return kIOReturnNotReady;
    fb->fD->desk_w = deskW; fb->fD->desk_h = deskH;
    if (hdr != wasHdr) fb->hdrFromMode(hdr);
    const IOReturn r = fb->lightMode(fb->fD->active_disp, mi);
    if (r == kIOReturnSuccess) fb->fCurDtId = dtId;
    else {
        fb->fD->desk_w = wasW; fb->fD->desk_h = wasH;
        if (hdr != wasHdr) fb->hdrFromMode(wasHdr);
    }
    if (dtId) FBLOG("rotated timing 0x%x on raster mode %u -> 0x%x", (unsigned)dtId, (unsigned)mi, (unsigned)r);
    return r;
}

IOReturn NVGFramebuffer::getTimingInfoForDisplayMode(IODisplayModeID mode, IOTimingInformation *info)
{
    return readGated([&]() -> IOReturn {
    NvU32 mi = modeIndex(mode);
    if (mi == NVGFB_NO_INDEX || !info) return kIOReturnBadArgument;
    struct nvgfb_dt dt;
    nvgfb_dt_from_kapi(&activeDisplay()->modes[mi].kmode.timings, &dt);
    bzero(info, sizeof *info);
    info->appleTimingID = kIOTimingIDInvalid;
    info->flags = kIODetailedTimingValid;
    IODetailedTimingInformationV2 *v = &info->detailedInfo.v2;
    v->pixelClock = dt.pixel_clock_hz; v->minPixelClock = dt.pixel_clock_hz; v->maxPixelClock = dt.pixel_clock_hz;
    v->horizontalActive = dt.h_active; v->horizontalBlanking = dt.h_blank;
    v->horizontalSyncOffset = dt.h_sync_offset; v->horizontalSyncPulseWidth = dt.h_sync_width;
    v->verticalActive = dt.v_active; v->verticalBlanking = dt.v_blank;
    v->verticalSyncOffset = dt.v_sync_offset; v->verticalSyncPulseWidth = dt.v_sync_width;
    v->horizontalSyncConfig = dt.h_sync_positive ? kIOSyncPositivePolarity : 0;
    v->verticalSyncConfig = dt.v_sync_positive ? kIOSyncPositivePolarity : 0;
    v->numLinks = 1;
    const int ds = dtSlot(mode);
    if (ds >= 0) *v = fDt[ds];   /* a rotated timing answers with itself: same raster, its desktop and flags */
    return kIOReturnSuccess;
    });
}

/* ---- memory ---------------------------------------------------------------------------------------------------- */

IODeviceMemory *NVGFramebuffer::getApertureRange(IOPixelAperture ap)
{
    IODeviceMemory *range = nullptr;
    readGated([&]() -> IOReturn {
        if (ap == kIOFBSystemAperture && fAperture) { range = fAperture; range->retain(); }
        return kIOReturnSuccess;
    });
    return range;
}

IODeviceMemory *NVGFramebuffer::getVRAMRange() { return getApertureRange(kIOFBSystemAperture); }

/* ---- attributes ---------------------------------------------------------------------------------------------- */

/* ---- power management (IONDRVFramebuffer's three states: sleep, doze, wake) ------------------------------------
 * Without a power driver IOFramebuffer never becomes usable (isUsable) and its IODisplay stays at power state 0
 * (K1 boot 10: CurrentPowerState 0, AppleDisplay 0 of 3). IOFramebuffer drives the transitions and calls
 * setAttribute(kIOPowerAttribute, state) (gPower: head on for wake, off for doze and sleep). System sleep is
 * refused in every state: the K1 RM/GSP has no suspend/resume path yet, so sleeping would lose the GPU. */
enum { kNVGFBSleep = 0, kNVGFBDoze = 1, kNVGFBWake = 2, kNVGFBPowerStates = 3 };

/* System sleep: XnuNvgRM tells its clients before its RM standby and after its RM resume; NVGDisplay passes it to us
 * (kernel/display/xnu/kpi/nvgd_service.cpp). Same values in the three kexts. */
#define kNVGMessageGPUWillSleep iokit_vendor_specific_msg(0x4e01)
#define kNVGMessageGPUDidWake   iokit_vendor_specific_msg(0x4e02)   /* argument: 1 the GPU is back, 0 lost */

void NVGFramebuffer::initForPM()
{
    if (fPMInit) return;
    fPMInit = true;
    static IOPMPowerState st[kNVGFBPowerStates] = {
        { 1, kIOPMPreventSystemSleep, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 1, kIOPMPreventSystemSleep, 0, IOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 1, IOPMDeviceUsable | kIOPMPreventSystemSleep, IOPMPowerOn, IOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0 },
    };
    /* With NVGRM's power management (on by default since the K1 of 13-dic; xnvgpm=0 turns it off) the RM saves the GPU
     * over system sleep and tells us before and after (message below): sleep is no longer refused. */
    int pm = 1;
    PE_parse_boot_argn("xnvgpm", &pm, sizeof pm);
    if (pm != 0)
        for (unsigned i = 0; i < kNVGFBPowerStates; i++) st[i].capabilityFlags &= ~kIOPMPreventSystemSleep;
    IOReturn r = registerPowerDriver(this, st, kNVGFBPowerStates);
    FBLOG("power driver: 0x%x", r);
    temporaryPowerClampOn();
    changePowerStateTo(kNVGFBDoze);
}

unsigned long NVGFramebuffer::maxCapabilityForDomainState(IOPMPowerFlags domainState)
{
    return (domainState & IOPMPowerOn) ? kNVGFBWake : kNVGFBSleep;
}

unsigned long NVGFramebuffer::initialPowerStateForDomainState(IOPMPowerFlags domainState)
{
    return (domainState & IOPMPowerOn) ? kNVGFBWake : kNVGFBSleep;
}

unsigned long NVGFramebuffer::powerStateForDomainState(IOPMPowerFlags domainState)
{
    return (domainState & IOPMPowerOn) ? getPowerState() : kNVGFBSleep;
}

IOReturn NVGFramebuffer::getAttribute(IOSelect a, uintptr_t *v)
{
    switch (a) {
    case kIOHardwareCursorAttribute: {   /* 1 only when the device can show a premultiplied A8R8G8B8 cursor */
        bool cap = false;
        readGated([&]() -> IOReturn { cap = cursorCapable(); return kIOReturnSuccess; });
        if (v) *v = cap ? 1 : 0;
        return kIOReturnSuccess;
    }
    case kIORedGammaScaleAttribute_NVGFB:
    case kIOGreenGammaScaleAttribute_NVGFB:
    case kIOBlueGammaScaleAttribute_NVGFB:
        /* CoreDisplay asks for the per-channel scale at the login window and, unanswered, skips the display's calibration
         * profile until a session sets one. 1.0 in 16.16 fixed point unless WindowServer set another. */
        if (v) *v = fGammaScale[a == kIOGreenGammaScaleAttribute_NVGFB ? 1 : a == kIOBlueGammaScaleAttribute_NVGFB ? 2 : 0];
        return kIOReturnSuccess;
    case kIOFBVariableRefreshRate: {
        IOReturn r = kIOReturnUnsupported;
        if (!fVrrArg) return r;
        readGated([&]() -> IOReturn {
            const struct nvgfb_display *p = activeDisplay();
            if (p && p->vrr && fGc && fD->gc == fGc) { if (v) *v = fGc->vrr_on ? 1 : 0; r = kIOReturnSuccess; }
            return kIOReturnSuccess;
        });
        return r;
    }
    case kIOPowerAttribute:
        if (v) { *v = 0; readGated([&]() -> IOReturn { *v = (fLit && fD->head_on) ? 2 : 0; return kIOReturnSuccess; }); }
        return kIOReturnSuccess;
    default: return IOFramebuffer::getAttribute(a, v);
    }
}

/* ---- gamma and hardware cursor (nvgfb_gc) --------------------------------------------------------------------- */

bool NVGFramebuffer::cursorCapable() const   /* gate held, or from readGated */
{
    return !fNoCursor && fGc && fD && fD->gc == fGc && fOpened && nvgfb_cursor_dim(fD->caps.max_cursor) &&
           (fD->caps.cursor_comp_modes & (1u << NVKMS_COMPOSITION_BLENDING_MODE_PREMULT_ALPHA)) &&
           (fD->caps.cursor_formats & (1ull << NvKmsSurfaceMemoryFormatA8R8G8B8));
}

struct nvgfb_gamma_args { UInt32 channels, count, width; const void *data; bool applied; IOReturn rc; };

/* WindowServer's CLUT, committed on its own: no mode change, no flip wait, so Night Shift's gradual changes cannot
 * blank or stall the screen. A table that does not commit keeps the previous LUT in hardware. */
IOReturn NVGFramebuffer::gGamma(OSObject *o, void *args, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    struct nvgfb_gamma_args *a = (struct nvgfb_gamma_args *)args;
    static UInt32 logs;
    if (!fb->fOpened || !fb->fGc || fb->fD->gc != fb->fGc) { a->rc = kIOReturnSuccess; return a->rc; }
    NvU32 applied = 0;
    enum nvgfb_status s = nvgfb_gc_set_gamma(fb->fD, a->channels, a->count, a->width, a->data, &applied);
    a->applied = applied != 0;
    if (s == NVGFB_ERR_ARGS) { FBLOG("gamma: refused a table (%u channels, %u entries, %u bits)", a->channels, a->count, a->width); a->rc = kIOReturnBadArgument; }
    else {
        if (s != NVGFB_OK && logs++ < 8) FBLOG("gamma: %s at %s; previous LUT kept", nvgfb_status_name(s), fb->fD->last_step);
        else if (applied && logs++ < 3) FBLOG("gamma: %u-channel %u x %u-bit table applied", a->channels, a->count, a->width);
        a->rc = kIOReturnSuccess;
    }
    return a->rc;
}

IOReturn NVGFramebuffer::applyGamma(UInt32 channels, UInt32 count, UInt32 width, void *data)
{
    if (fNoGamma) return kIOReturnSuccess;
    if (!data || (channels != 1 && channels != 3) || count < 2 || count > 4096 || width < 1 || width > 16) return kIOReturnBadArgument;
    if (!fGate || fStopping) return kIOReturnSuccess;
    /* macOS sends an all-black table when a display is added again and never follows it with the normal one: the
     * picture never comes back (K1 14-dic: HDMI replugged, the first table of the boot was that one, so the guard that
     * needed an earlier table let it through). Never commit one: the previous LUT, or none (identity), stays. */
    if (nvgfb_gamma_all_zero(channels, count, width, data)) {
        FBLOG("gamma: all-black table ignored (%s kept)", fGc && fGc->gamma_on ? "previous LUT" : "identity");
        return kIOReturnSuccess;
    }
    struct nvgfb_gamma_args a = { channels, count, width, data, false, kIOReturnSuccess };
    fGate->runAction(gGamma, &a);
    return a.rc;
}

struct nvgfb_curimg_args { void *image; IOFramebuffer *fb; IOReturn rc; };

IOReturn NVGFramebuffer::gCursorImage(OSObject *o, void *args, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    struct nvgfb_curimg_args *a = (struct nvgfb_curimg_args *)args;
    a->rc = kIOReturnUnsupported;
    if (!fb->cursorCapable()) return a->rc;
    const size_t bytes = (size_t)NVGFB_CURSOR_MAX_DIM * NVGFB_CURSOR_MAX_DIM * sizeof(UInt32);
    UInt32 *staging = (UInt32 *)IOMallocZero(bytes);
    if (!staging) { a->rc = kIOReturnNoMemory; return a->rc; }
    IOHardwareCursorDescriptor d; bzero(&d, sizeof d);
    d.majorVersion = kHardwareCursorDescriptorMajorVersion;
    d.minorVersion = kHardwareCursorDescriptorMinorVersion;
    d.width = NVGFB_CURSOR_MAX_DIM; d.height = NVGFB_CURSOR_MAX_DIM;
    d.bitDepth = 32;
    d.supportedSpecialEncodings = kTransparentEncodedPixel;
    IOHardwareCursorInfo ci; bzero(&ci, sizeof ci);
    ci.majorVersion = kHardwareCursorInfoMajorVersion;
    ci.minorVersion = kHardwareCursorInfoMinorVersion;
    ci.hardwareCursorData = (UInt8 *)staging;
    const bool converted = fb->convertCursorImage(a->image, &d, &ci);
    /* the converted image is packed at its own width; the core wants it tightly packed w x h */
    if (converted && ci.cursorWidth && ci.cursorHeight && ci.cursorWidth <= NVGFB_CURSOR_MAX_DIM && ci.cursorHeight <= NVGFB_CURSOR_MAX_DIM) {
        enum nvgfb_status s = nvgfb_gc_cursor_image(fb->fD, staging, ci.cursorWidth, ci.cursorHeight);
        a->rc = s == NVGFB_OK ? kIOReturnSuccess : kIOReturnUnsupported;
        static UInt32 n;
        if (n++ < 3) FBLOG("cursor image %ux%u hot %u,%u: %s", (unsigned)ci.cursorWidth, (unsigned)ci.cursorHeight,
                           (unsigned)ci.cursorHotSpotX, (unsigned)ci.cursorHotSpotY, nvgfb_status_name(s));
    } else {
        nvgfb_gc_cursor_drop_image(fb->fD);
        static UInt32 refused;
        if (refused++ < 4) FBLOG("cursor conversion declined (%u)", refused);
    }
    IOFree(staging, bytes);
    return a->rc;
}

IOReturn NVGFramebuffer::setCursorImage(void *cursorImage)
{
    if (!fGate || fStopping || fNoCursor) return kIOReturnUnsupported;
    struct nvgfb_curimg_args a = { cursorImage, this, kIOReturnUnsupported };
    fGate->runAction(gCursorImage, &a);
    return a.rc;
}

/* A move only records the position (any context, no gate) and has the work loop send it. */
IOReturn NVGFramebuffer::setCursorState(SInt32 x, SInt32 y, bool visible)
{
    if (!fCurLock || !fCurCall || fStopping || fNoCursor) return kIOReturnUnsupported;
    IOInterruptState st = IOSimpleLockLockDisableInterrupt(fCurLock);
    const bool same = x == fCurX && y == fCurY && visible == fCurVis && fCurSent;
    fCurX = x; fCurY = y; fCurVis = visible; fCurSent = false;
    IOSimpleLockUnlockEnableInterrupt(fCurLock, st);
    if (!same) kickOnce(fCurCall, &fCurOnce);
    return kIOReturnSuccess;
}

IOReturn NVGFramebuffer::gCursor(OSObject *o, void *, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (!fb->cursorCapable() || !fb->fD->gc) return kIOReturnUnsupported;
    SInt32 x, y; bool vis;
    IOInterruptState st = IOSimpleLockLockDisableInterrupt(fb->fCurLock);
    x = fb->fCurX; y = fb->fCurY; vis = fb->fCurVis;
    IOSimpleLockUnlockEnableInterrupt(fb->fCurLock, st);
    enum nvgfb_status s = nvgfb_gc_cursor_state(fb->fD, x, y, vis ? NV_TRUE : NV_FALSE);
    if (s == NVGFB_OK) {
        st = IOSimpleLockLockDisableInterrupt(fb->fCurLock);
        if (x == fb->fCurX && y == fb->fCurY && vis == fb->fCurVis) fb->fCurSent = true;
        IOSimpleLockUnlockEnableInterrupt(fb->fCurLock, st);
    }
    return s == NVGFB_OK ? kIOReturnSuccess : kIOReturnError;
}

void NVGFramebuffer::curFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *me = (NVGFramebuffer *)p;
    nvgfb_once_begin(&me->fCurOnce);
    if (!me->fStopping && me->fGate) me->fGate->runAction(gCursor);
    me->againOnce(me->fCurCall, &me->fCurOnce);
    me->release();   /* the retain kick() took */
}

IOReturn NVGFramebuffer::gVrr(OSObject *o, void *on, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (!fb->fOpened || !fb->fGc || fb->fD->gc != fb->fGc) return kIOReturnUnsupported;
    enum nvgfb_status s = nvgfb_gc_set_vrr(fb->fD, on ? NV_TRUE : NV_FALSE);
    FBLOG("variable refresh %s: %s", on ? "on" : "off", nvgfb_status_name(s));
    return s == NVGFB_OK ? kIOReturnSuccess : kIOReturnUnsupported;
}

IOReturn NVGFramebuffer::gHdr(OSObject *o, void *md, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    const struct nvgfb_display *p = fb->activeDisplay();
    if (!p || fb->fD->mode == NVGFB_NO_INDEX) return kIOReturnNotReady;
    if (md) {
        struct nvgfb_hdr_caps hc = {};
        if (!nvgfb_hdr_parse(p->edid, p->edid_len, &hc) || !nvgfb_hdr_pick(&hc, "pq")) return kIOReturnUnsupported;   /* sink without ST 2084 */
        const IOFBHDRMetaDataV1 *v = &((const IOFBHDRMetaData *)md)->v1;
        struct NvKmsHDRStaticMetadata m = {};
        m.displayPrimaries[0].x = v->displayPrimary_X0; m.displayPrimaries[0].y = v->displayPrimary_Y0;
        m.displayPrimaries[1].x = v->displayPrimary_X1; m.displayPrimaries[1].y = v->displayPrimary_Y1;
        m.displayPrimaries[2].x = v->displayPrimary_X2; m.displayPrimaries[2].y = v->displayPrimary_Y2;
        m.whitePoint.x = v->displayPrimary_X; m.whitePoint.y = v->displayPrimary_Y;
        m.maxDisplayMasteringLuminance = v->desiredLuminance_Max;
        m.minDisplayMasteringLuminance = v->desiredLuminance_Min;
        m.maxCLL = v->desiredLightLevel_Max;
        m.maxFALL = v->desiredLightLevel_Avg;
        if (nvgfb_set_hdr(fb->fD, &m) != NVGFB_OK) return kIOReturnError;
    } else if (nvgfb_set_hdr(fb->fD, NULL) != NVGFB_OK) return kIOReturnError;
    FBLOG("HDR %s", md ? "on (ST 2084, BT.2100)" : "off");
    return fb->fLit ? fb->lightMode(fb->fD->active_disp, fb->fD->mode) : kIOReturnSuccess;
}

IOReturn NVGFramebuffer::setAttribute(IOSelect a, uintptr_t v)
{
    if (a == kIORedGammaScaleAttribute_NVGFB || a == kIOGreenGammaScaleAttribute_NVGFB || a == kIOBlueGammaScaleAttribute_NVGFB) {
        fGammaScale[a == kIOGreenGammaScaleAttribute_NVGFB ? 1 : a == kIOBlueGammaScaleAttribute_NVGFB ? 2 : 0] = (UInt32)v;
        return kIOReturnSuccess;
    }
    if (a == kIOFBVariableRefreshRate) {
        if (!fVrrArg || !fGate || fStopping) return kIOReturnUnsupported;
        return fGate->runAction(gVrr, (void *)(uintptr_t)(v ? 1 : 0));
    }
    if (a == kIOFBHDRMetaDataAttribute) {   /* v: IOFBHDRMetaData (CTA-861.3 units, the same as NVKMS); 0 back to SDR */
        if (!fHdrArg || !fGate || fStopping) return kIOReturnUnsupported;
        return fGate->runAction(gHdr, (void *)v);
    }
    if (a == kIOPowerAttribute) {   /* IOFramebuffer's power state: 0 sleep, 1 doze, 2 wake (head on for 2 only) */
        FBLOG("power state %lu", (unsigned long)v);
        if (!fGate) return kIOReturnNotReady;
        /* head on only when usable (wake); doze is display sleep (IONDRVFramebuffer blanks the display there).
         * K1 boot 13: displaysleepnow sent 1 and caffeinate -u sent 2, with no other state in between.
         * initForPM asks for doze from enableController and the head is lit right after, so a 1 can arrive before
         * the first 2: only a doze after wake turns the head off, never the boot console or the login screen. */
        /* IOFramebuffer's wake work is the driver's to start, as IONDRVFramebuffer::ndrvSetPowerState does: at system
         * sleep (state 0) handleEvent(WillSleep, true), and on leaving 0 handleEvent(DidWake, true), which sets
         * pagingState and wakes WindowServer. Without it WindowServer slept in _extEntry on fServerConnect for good
         * after the first system sleep (K1 13-dic: spin in IOGraphics under IOConnectCall, watchdog panic 128 s after
         * wake). DidWake only after a WillSleep: at start pagingState is set by the family itself. */
        const unsigned long was = fPowerState;
        fPowerState = v;
        IOIndex post = 0;
        if (was == kNVGFBWake && v < kNVGFBWake) { handleEvent(kIOFBNotifyWillPowerOff); post = kIOFBNotifyDidPowerOff; }
        else if (v == kNVGFBWake && was < kNVGFBWake) { handleEvent(kIOFBNotifyWillPowerOn); post = kIOFBNotifyDidPowerOn; }
        if (v == kNVGFBSleep && was != kNVGFBSleep) { handleEvent(kIOFBNotifyWillSleep, (void *)true); fSysSlept = true; }
        const IOReturn r = fGate->runAction(gPower, (void *)v);
        if (was == kNVGFBSleep && v != kNVGFBSleep && fSysSlept) {
            fSysSlept = false;
            const IOReturn w = handleEvent(kIOFBNotifyDidWake, (void *)true);
            FBLOG("system wake: family wake work (DidWake) 0x%x, paging %d", w, (int)pagingState);
        }
        if (post) handleEvent(post);
        return r;
    }
    return IOFramebuffer::setAttribute(a, v);
}

IOReturn NVGFramebuffer::message(UInt32 type, IOService *provider, void *argument)
{
    if (type == kNVGMessageGPUWillSleep || type == kNVGMessageGPUDidWake) {
        if (!fGate || fStopping) return kIOReturnSuccess;
        return fGate->runAction(gSysSleep, (void *)(uintptr_t)(type == kNVGMessageGPUDidWake), argument);
    }
    return IOFramebuffer::message(type, provider, argument);
}

/* Before the RM's standby the head goes dark and nothing more is committed (nvgfb_sleep); after its resume the mode
 * is committed again on buffer 0 with gamma and cursor (nvgfb_wake). A GPU lost at wake leaves the head dark. */
IOReturn NVGFramebuffer::gSysSleep(OSObject *o, void *wake, void *ok, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (!fb->fD || !fb->fOpened) return kIOReturnSuccess;
    if (!wake) {
        enum nvgfb_status s = nvgfb_sleep(fb->fD);
        FBLOG("system sleep: head dark (%s)", nvgfb_status_name(s));
        return kIOReturnSuccess;
    }
    if (!ok) { FBLOG("system wake: the GPU did not come back; head left dark"); return kIOReturnSuccess; }
    enum nvgfb_status s = nvgfb_wake(fb->fD);
    FBLOG("system wake: %s", nvgfb_status_name(s));
    fb->fWakeTries = 0;
    if (s != NVGFB_OK) fb->wakeRetryArm();   /* the display stack may still be resuming: try again shortly */
    return s == NVGFB_OK ? kIOReturnSuccess : kIOReturnError;
}

/* F2: up to 8 more tries, 250 ms then doubling to 2 s, while the GPU is awake and the head is still dark */
void NVGFramebuffer::wakeRetryArm()
{
    if (!fWakeCall || fStopping || fWakeTries >= 8) {
        if (fWakeTries >= 8) FBLOG("system wake: the head stayed dark after %u tries", fWakeTries);
        return;
    }
    const UInt32 ms = fWakeTries < 3 ? 250u << fWakeTries : 2000u;
    fWakeTries++;
    uint64_t dl; clock_interval_to_deadline(ms, kMillisecondScale, &dl);
    retain(); if (thread_call_enter_delayed(fWakeCall, dl)) release();
}

void NVGFramebuffer::wakeFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)p;
    if (!fb->fStopping && fb->fGate) fb->fGate->runAction(gWakeRetry);
    fb->release();
}

IOReturn NVGFramebuffer::gWakeRetry(OSObject *o, void *, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (!fb->fD || !fb->fOpened || fb->fStopping) return kIOReturnSuccess;
    if (!fb->fD->asleep && fb->fD->head_on) return kIOReturnSuccess;   /* lit meanwhile (a hotplug, a mode set) */
    enum nvgfb_status s = nvgfb_wake(fb->fD);
    FBLOG("system wake: retry %u: %s", fb->fWakeTries, nvgfb_status_name(s));
    if (s != NVGFB_OK) fb->wakeRetryArm();
    return kIOReturnSuccess;
}

IOReturn NVGFramebuffer::gPower(OSObject *o, void *st, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    uintptr_t state = (uintptr_t)st;
    if (fb->fD && fb->fD->asleep) return kIOReturnSuccess;   /* the GPU sleeps: nvgfb_wake decides the head */
    if (state >= kNVGFBWake) fb->fPMWoken = true;
    else if (!fb->fPMWoken) { FBLOG("power state %lu before first wake: head left on", (unsigned long)state); return kIOReturnSuccess; }
    if (!fb->fLit) return kIOReturnSuccess;
    bool want = state >= kNVGFBWake;
    if ((bool)fb->fD->head_on == want) return kIOReturnSuccess;
    enum nvgfb_status s = nvgfb_head_power(fb->fD, want ? NV_TRUE : NV_FALSE);
    FBLOG("DPMS %s: %s", want ? "on" : "off", nvgfb_status_name(s));
    return s == NVGFB_OK ? kIOReturnSuccess : kIOReturnError;
}

IOReturn NVGFramebuffer::getAttributeForConnection(IOIndex c, IOSelect a, uintptr_t *v)
{
    /* "Supports" queries come with v == NULL (IODisplay::readFramebufferEDID asks kConnectionSupportsHLDDCSense that
     * way): refusing a NULL v made IODisplay skip the EDID (K1 boot 11: vendor 'unkn', Unknown Display, 800x600). */
    if (c != 0) return kIOReturnBadArgument;
    switch (a) {
    case kConnectionEnable:
    case kConnectionCheckEnable:
        if (!v) return kIOReturnBadArgument;
        return readGated([&]() -> IOReturn {
            const struct nvgfb_display *p = activeDisplay();
            if (!p) logNotReady("kConnectionEnable");
            *v = p ? 1 : 0; return kIOReturnSuccess;
        });
    case kConnectionSupportsHLDDCSense:
        return hasDDCConnect(c) ? kIOReturnSuccess : kIOReturnUnsupported;
    case kConnectionFlags:
        if (!v) return kIOReturnBadArgument;
        *v = 0; return kIOReturnSuccess;
    case kConnectionDisplayParameterCount:
        if (!v) return kIOReturnBadArgument;
        *v = 0; return kIOReturnSuccess;
    /* Colour attributes (PB14), answered as the reference does: RGB only, 8 bits per component on the connection and
     * the controller (the scanout is 32 bpp X8R8G8B8). WAS: unsupported, so IODisplay/WindowServer had no answer. */
    case kConnectionColorModesSupported:
    case kConnectionColorMode:
        if (v) *v = 0x00000001;   /* kIODisplayColorModeRGB (its enum is #if 0 in the SDK) */
        return kIOReturnSuccess;
    case kConnectionColorDepthsSupported:
    case kConnectionControllerColorDepth:
    case kConnectionControllerDepthsSupported:
        if (v) *v = kIODisplayRGBColorComponentBits8;
        return kIOReturnSuccess;
    case kConnectionDisplayFlags:
        if (v) *v = 0;
        return kIOReturnSuccess;
    case kConnectionDisplayParameters:
        return kIOReturnSuccess;
    default:
        return v ? IOFramebuffer::getAttributeForConnection(c, a, v) : kIOReturnUnsupported;   /* its cases write *v */
    }
}

IOReturn NVGFramebuffer::setAttributeForConnection(IOIndex c, IOSelect a, uintptr_t v)
{
    if (c != 0) return kIOReturnBadArgument;
    if (a == kConnectionProbe || a == kConnectionChanged) {
        kick(fHotplugCall);
        return kIOReturnSuccess;
    }
    switch (a) {   /* PB14: the colour settings IODisplay pushes back are the ones answered above; accept them */
    case kConnectionColorModesSupported:
    case kConnectionColorDepthsSupported:
    case kConnectionControllerColorDepth:
    case kConnectionControllerDepthsSupported:
    case kConnectionColorMode:
    case kConnectionDisplayFlags:
    case kConnectionFlags:
        return kIOReturnSuccess;
    default:
        return IOFramebuffer::setAttributeForConnection(c, a, v);
    }
}

/* IODisplay reads the EDID from its own start, outside IOGraphics' controller gate, while a hotplug may be
 * re-enumerating (nvgfb_enumerate rewrites disp[] in place): both readers go through the gate. */
struct nvgfb_edid_args { UInt32 block; UInt8 *data; IOByteCount *len; bool probe; };

IOReturn NVGFramebuffer::gEdid(OSObject *o, void *args, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    struct nvgfb_edid_args *a = (struct nvgfb_edid_args *)args;
    const struct nvgfb_display *p = fb->activeDisplay();
    if (!p || p->edid_len < 128) return kIOReturnNotFound;
    if (a->probe) return kIOReturnSuccess;
    NvU32 n = nvgfb_edid_block(p, a->block, a->data, (NvU32)*a->len);   /* the EDID NVKMS read over AUX/DDC */
    if (!n) return kIOReturnNotFound;
    *a->len = n;
    return kIOReturnSuccess;
}

bool NVGFramebuffer::hasDDCConnect(IOIndex c)
{
    struct nvgfb_edid_args a = { 0, nullptr, nullptr, true };
    return c == 0 && fGate && fGate->runAction(gEdid, &a) == kIOReturnSuccess;
}

IOReturn NVGFramebuffer::getDDCBlock(IOIndex c, UInt32 block, IOSelect type, IOOptionBits, UInt8 *data, IOByteCount *len)
{
    if (c != 0 || type != kIODDCBlockTypeEDID || !data || !len || *len < 128) return kIOReturnBadArgument;
    if (!fGate) return kIOReturnNotReady;
    struct nvgfb_edid_args a = { block, data, len, false };
    return fGate->runAction(gEdid, &a);
}

/* ---- DDC/CI (audit PB13) --------------------------------------------------------------------------------------
 * The bus macOS sees (MonitorControl, BetterDisplay, DDC/CI brightness and input). IOGraphics makes the
 * IOFramebufferI2CInterface from kIOFBI2CInterfaceInfoKey when it opens the framebuffer, so the property goes up
 * before IOFramebuffer::start. Publishing calls nothing; each request goes to XnuNvgRM, and the RM does the transfer
 * (DP AUX or its I2C engine). boot-arg nvgddc=0 turns it off here and in XnuNvgRM. */
void NVGFramebuffer::publishDdcBus()
{
    int on = 1;
    PE_parse_boot_argn(NVG_DDC_OFF_ARG, &on, sizeof on);
    fDdc = false;
    if (!on) return;
    OSArray *buses = OSArray::withCapacity(1);
    OSDictionary *bus = OSDictionary::withCapacity(4);
    OSNumber *id = OSNumber::withNumber(0ull, 32), *type = OSNumber::withNumber((unsigned long long)kIOI2CBusTypeI2C, 32);
    OSNumber *tx = OSNumber::withNumber((unsigned long long)((1u << kIOI2CNoTransactionType) | (1u << kIOI2CSimpleTransactionType) |
                                                             (1u << kIOI2CDDCciReplyTransactionType)), 32);
    OSNumber *flags = OSNumber::withNumber(0ull, 32);
    if (buses && bus && id && type && tx && flags) {
        bus->setObject(kIOI2CInterfaceIDKey, id);
        bus->setObject(kIOI2CBusTypeKey, type);
        bus->setObject(kIOI2CTransactionTypesKey, tx);
        bus->setObject(kIOI2CSupportedCommFlagsKey, flags);
        buses->setObject(bus);
        fDdc = setProperty(kIOFBI2CInterfaceInfoKey, buses);
    }
    FBLOG("DDC/CI bus %s", fDdc ? "published" : "not published");
    OSSafeReleaseNULL(flags); OSSafeReleaseNULL(tx); OSSafeReleaseNULL(type); OSSafeReleaseNULL(id);
    OSSafeReleaseNULL(bus); OSSafeReleaseNULL(buses);
}

/* Under the gate: which GPU and display the bus is on now (a hotplug rewrites disp[]). Built-in panels have no
 * DDC/CI. */
IOReturn NVGFramebuffer::gDdcTarget(OSObject *o, void *gpu, void *display, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    const struct nvgfb_display *p = fb->activeDisplay();
    if (!p || !fb->fD || p->internal || !p->connected) return kIOReturnNoDevice;
    *(UInt32 *)gpu = fb->fD->gpu_id;
    *(UInt32 *)display = (UInt32)p->handle;
    return kIOReturnSuccess;
}

IOReturn NVGFramebuffer::ddcTransfer(unsigned op, unsigned addr7, UInt8 *data, unsigned len)
{
    UInt32 gpu = 0, display = 0;
    if (!fGate || fGate->runAction(gDdcTarget, &gpu, &display) != kIOReturnSuccess) return kIOReturnNoDevice;
    IOService *rm = getProvider();
    while (rm && strcmp(rm->getMetaClass()->getClassName(), "XnuNvgRM") != 0) rm = rm->getProvider();
    const OSSymbol *fn = OSSymbol::withCString(NVG_DDC_FUNCTION);
    struct nvg_ddc_req *q = (struct nvg_ddc_req *)IOMallocZero(sizeof *q);
    IOReturn r = (rm && fn && q) ? kIOReturnSuccess : kIOReturnNoMemory;
    if (r == kIOReturnSuccess) {
        q->abi = NVG_DDC_ABI; q->gpu_id = gpu; q->display_id = display; q->op = op; q->addr7 = addr7; q->len = len;
        if (op == NVG_DDC_WRITE) memcpy(q->data, data, len);
        r = rm->callPlatformFunction(fn, false, q, nullptr, nullptr, nullptr);
        if (r == kIOReturnSuccess && op == NVG_DDC_READ) memcpy(data, q->data, len);
        if (r != kIOReturnSuccess)
            FBLOG("DDC %s 0x%02x len %u: 0x%x, RM status 0x%x", op == NVG_DDC_WRITE ? "write" : "read", addr7, len, r, q->status);
    }
    if (q) IOFree(q, sizeof *q);
    if (fn) fn->release();
    return r;
}

IOReturn NVGFramebuffer::doI2CRequest(UInt32 bus, struct IOI2CBusTiming *, struct IOI2CRequest *rq)
{
    if (!rq) return kIOReturnBadArgument;
    IOReturn res = kIOReturnSuccess;
    const bool send = rq->sendTransactionType != kIOI2CNoTransactionType && rq->sendBytes;
    const bool reply = rq->replyTransactionType != kIOI2CNoTransactionType && rq->replyBytes;
    if (!fDdc || bus != 0 || fStopping) res = kIOReturnUnsupported;
    else if ((rq->commFlags & kIOI2CUseSubAddressCommFlag) || (!send && !reply) ||
             (send && rq->sendTransactionType != kIOI2CSimpleTransactionType) ||
             (reply && rq->replyTransactionType != kIOI2CSimpleTransactionType &&
                       rq->replyTransactionType != kIOI2CDDCciReplyTransactionType)) res = kIOReturnUnsupportedMode;
    else if ((send && (!rq->sendBuffer || rq->sendBytes > NVG_DDC_MAX)) || (reply && !rq->replyBuffer)) res = kIOReturnBadArgument;
    if (res == kIOReturnSuccess && send) {
        const unsigned a = nvg_ddc_addr7(rq->sendAddress, 0);
        res = nvg_ddc_allowed(a, NVG_DDC_WRITE, rq->sendBytes)
            ? ddcTransfer(NVG_DDC_WRITE, a, (UInt8 *)(uintptr_t)rq->sendBuffer, rq->sendBytes) : kIOReturnNotPermitted;
    }
    if (res == kIOReturnSuccess && reply) {
        const unsigned a = nvg_ddc_addr7(rq->replyAddress ? rq->replyAddress : (rq->sendAddress | 1u), 1);
        const unsigned want = rq->replyBytes > NVG_DDC_MAX ? NVG_DDC_MAX : rq->replyBytes;
        if (send) {
            uint64_t ns = 0;
            absolutetime_to_nanoseconds(rq->minReplyDelay, &ns);
            IOSleep(nvg_ddc_delay_ms(ns));
        }
        res = nvg_ddc_allowed(a, NVG_DDC_READ, want)
            ? ddcTransfer(NVG_DDC_READ, a, (UInt8 *)(uintptr_t)rq->replyBuffer, want) : kIOReturnNotPermitted;
        if (res == kIOReturnSuccess)
            rq->replyBytes = rq->replyTransactionType == kIOI2CDDCciReplyTransactionType
                ? nvg_ddc_reply_len((const unsigned char *)(uintptr_t)rq->replyBuffer, want) : want;
    }
    rq->result = res;
    if (rq->completion) (*rq->completion)(rq);
    return res;
}

/* Connection notification outside the display gate. Snapshot registration
 * under a small lock, hold the OSObject target during the callback, and
 * never invoke external code while holding the lock. An in-flight callback
 * may finish after unregister, as with the existing VBL path. */
void NVGFramebuffer::notifyConnection(bool changed)
{
    if (!fConnLock || fStopping) return;
    IOFBInterruptProc proc = nullptr; OSObject *target = nullptr; void *ref = nullptr;
    IOLockLock(fConnLock);
    if (changed) fConnOwed = true;
    if (fConnOwed && fConnOn && fConnProc && !fStopping) {
        proc = fConnProc; target = fConnTarget; ref = fConnRef;
        if (target) target->retain();
        fConnOwed = false;
    }
    IOLockUnlock(fConnLock);
    if (proc && !fStopping) proc(target, ref);
    if (target) target->release();
}

/* ---- interrupts ---------------------------------------------------------------------------------------------- */

IOReturn NVGFramebuffer::registerForInterruptType(IOSelect type, IOFBInterruptProc proc, OSObject *target, void *ref, void **iref)
{
    if (type == kIOFBVBLInterruptType) {
        if (!fTable.registerVblankIntrCallback) return kIOReturnUnsupported;   /* never a timer posing as vblank */
        if (!proc || !fConnLock || fStopping) return kIOReturnBadArgument;
        IOLockLock(fConnLock);
        if (fVblProc) { IOLockUnlock(fConnLock); return kIOReturnBusy; }
        fVblProc = proc; fVblTarget = target; fVblRef = ref;
        __atomic_store_n(&fVblReg, true, __ATOMIC_RELEASE);
        OSIncrementAtomic64(&fVblRegs);
        __atomic_store_n(&fVblOn, true, __ATOMIC_RELEASE);
        IOLockUnlock(fConnLock);
        if (iref) *iref = (void *)&fVblProc;
        return kIOReturnSuccess;
    }
    if (type == kIOFBConnectInterruptType) {
        if (!fConnLock || fStopping) return kIOReturnNotReady;
        IOLockLock(fConnLock);
        fConnProc = proc; fConnTarget = target; fConnRef = ref; fConnOn = true;
        bool owed = fConnOwed;
        IOLockUnlock(fConnLock);
        if (iref) *iref = (void *)&fConnProc;
        if (owed) kick(fHotplugCall);
        return kIOReturnSuccess;
    }
    return kIOReturnUnsupported;
}

IOReturn NVGFramebuffer::unregisterInterrupt(void *iref)
{
    if (iref == (void *)&fVblProc && fConnLock) {
        IOLockLock(fConnLock);
        __atomic_store_n(&fVblOn, false, __ATOMIC_RELEASE);
        __atomic_store_n(&fVblReg, false, __ATOMIC_RELEASE);
        fVblProc = nullptr; fVblTarget = nullptr; fVblRef = nullptr;
        IOLockUnlock(fConnLock); return kIOReturnSuccess;
    }
    if (iref == (void *)&fConnProc && fConnLock) {
        IOLockLock(fConnLock); fConnOn = false; fConnProc = nullptr; fConnTarget = nullptr; fConnRef = nullptr;
        IOLockUnlock(fConnLock); return kIOReturnSuccess;
    }
    return kIOReturnBadArgument;
}

IOReturn NVGFramebuffer::setInterruptState(void *iref, UInt32 state)
{
    if (iref == (void *)&fVblProc && fConnLock) {
        IOLockLock(fConnLock);
        if (!fVblProc) { IOLockUnlock(fConnLock); return kIOReturnNotReady; }
        __atomic_store_n(&fVblOn, state != 0, __ATOMIC_RELEASE);
        OSIncrementAtomic64(&fVblStates);
        IOLockUnlock(fConnLock); return kIOReturnSuccess;
    }
    if (iref == (void *)&fConnProc && fConnLock) {
        IOLockLock(fConnLock); fConnOn = state != 0; bool owed = fConnOn && fConnOwed; IOLockUnlock(fConnLock);
        if (owed) kick(fHotplugCall);
        return kIOReturnSuccess;
    }
    return kIOReturnBadArgument;
}
