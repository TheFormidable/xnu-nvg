// SPDX-License-Identifier: GPL-3.0-only
// NVGAccelerator, fases A2 y A3m: when NVGA may attach, and its start (2508c38b:docs/historico/diseno/NVGA-A3m-metal.md). Mac SDK only (the
// host check compiles NVGAccelerator.cpp alone).
//
// NVGA matches the NVIDIA display function in the IOAccelerator match category (Info.plist), and probe() accepts it
// only if all of these hold, so that on the normal boot and on any boot without NVGRM it never attaches:
//   1. boot-args nvga=1 and nvgaccel=1 (opt-in; the K1 USB entry adds it, the internal disk never does). The kext itself sits in the
//      auxiliary KC, which every boot sees (Info.plist.in), so this gate is what keeps the normal boot unaffected;
//   2. A6: the running kernel lays out every class of the generated layer as the table says (nvga_layout.cpp: a class
//      size that differs, or a class that is not registered, refuses); the verdict is published on the PCI device as
//      "nvga-layout" whatever it is, also on a build that the next gate turns away;
//   3. the running build is the one the family layer was generated for (kern.osversion == NVGA_IOFAM_BUILD): the
//      vtable table is per build, and a different build must regenerate it (tools/iofam_contract.py) first;
//   4. XnuNvgRM (NVGRM, K1) is attached to the same PCI function.
// A3m's start() then checks NVGRM's table (nvgRmPointers) and starts the family headless; it opens no RM client (a GPU
// open at boot would come before the K1 ladder): A4 opens NVGA's own on the first use of its user client. MetalPluginName is NOT published at start: with no NVIDIA display head and no
// other GPU (K1 on this machine), the reference driver found that WindowServer, asking the plugin for its device at its own start,
// aborted ("Failed to create MetalDevice") and kept restarting. Root arms it after login (`nvga_ctl metal on`), and
// only processes started after that see the Metal device.
#include "NVGAccelerator.h"
#include "nvga_selstat.h"
#include "nvga_layout.h"
#include "nvga_wsurf.h"
#include "nvga_fam.h"
#include "nvga_gpusel.h"
#include <IOKit/IOLib.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IORangeAllocator.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <kern/clock.h>
#include <kern/task.h>
#include <libkern/OSKextLib.h>
#include <libkern/version.h>
#include <mach/kmod.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include "nvga_bootarg.h"
#include <sys/proc.h>
#include <sys/sysctl.h>
#include <string.h>

extern "C" {
#include "nvga_rm.h"
}

#pragma clang diagnostic ignored "-Wdeprecated-declarations"   // IOPCIDevice accessors, as NVGRM uses them

extern "C" kmod_info_t kmod_info;   // build_kext.sh's kmod_info.c
extern "C" boolean_t PE_parse_boot_argn(const char *arg_string, void *arg_ptr, int max_arg);

static bool nvga_build_matches(char *seen, size_t len)
{
    size_t n = len;
    if (sysctlbyname("kern.osversion", seen, &n, nullptr, 0) != 0)
        return false;
    seen[len - 1] = 0;
    return strcmp(seen, NVGA_IOFAM_BUILD) == 0;
}

static IOService *nvga_rm_service(IOService *provider)
{
    IOService *found = nullptr;
    OSIterator *it = provider->getChildIterator(gIOServicePlane);
    if (!it)
        return nullptr;
    while (OSObject *o = it->getNextObject()) {
        IOService *s = OSDynamicCast(IOService, o);
        if (s && s->metaCast("XnuNvgRM") && !s->isInactive()) {
            found = s;
            break;
        }
    }
    it->release();
    return found;
}

// When every kext sits in the boot collection (Anathema on macOS 27), the PCI function is matched once with all
// categories together: IOKit probes each candidate attached and detaches it again, and starts them only afterwards, so
// NVGA's probe never sees XnuNvgRM, and nothing matches the function again. A probe that finds no XnuNvgRM waits for
// the first publication of the XnuNvgRM on this function (its service registers once the GPU is up) and then has the
// function matched again: the categories that already have their driver keep it, NVGA's probes once more and now finds
// the RM. Any GPU, any macOS: where the RM was already there (the auxiliary collection of 15 and 26), nothing changes.
// One wait per function; the record stays allocated (a few bytes per GPU and boot), because another GPU's publication
// may still be reading it when this one's is done.
struct nvga_rm_wait_rec {
    IOService *pci;
    volatile UInt32 done;
};

static bool nvga_rm_published(void *target, void *ref, IOService *rm, IONotifier *notifier)
{
    nvga_rm_wait_rec *w = static_cast<nvga_rm_wait_rec *>(target);
    (void)ref;
    if (!rm || rm->getProvider() != w->pci || !OSCompareAndSwap(0, 1, &w->done))
        return true;   // another GPU's XnuNvgRM, or this one's already handled
    IOLog("NVGA: XnuNvgRM publicado; se vuelve a emparejar el dispositivo para NVGA\n");
    w->pci->setProperty("nvga-probe", "XnuNvgRM publicado: segundo intento");
    w->pci->registerService(kIOServiceAsynchronous);
    notifier->remove();
    w->pci->release();
    return true;
}

static void nvga_rm_wait(IOService *provider)
{
    if (provider->getProperty("nvga-rm-wait"))
        return;   // already waiting (probes of one function are serialised by its matching)
    nvga_rm_wait_rec *w = static_cast<nvga_rm_wait_rec *>(IOMalloc(sizeof(*w)));
    OSDictionary *m = w ? IOService::serviceMatching("XnuNvgRM") : nullptr;
    if (!m) {
        if (w)
            IOFree(w, sizeof(*w));
        IOLog("NVGA: sin memoria para esperar a XnuNvgRM\n");
        return;
    }
    provider->setProperty("nvga-rm-wait", kOSBooleanTrue);
    provider->retain();
    w->pci = provider;
    w->done = 0;
    IONotifier *n = IOService::addMatchingNotification(gIOFirstPublishNotification, m, nvga_rm_published, w, nullptr);
    m->release();
    if (!n && OSCompareAndSwap(0, 1, &w->done)) {
        provider->removeProperty("nvga-rm-wait");
        provider->release();
        IOLog("NVGA: no se pudo esperar a XnuNvgRM; NVGA no se adjunta en este arranque\n");
    }
}

IOService *NVGAccelerator::probe(IOService *provider, SInt32 *score)
{
    char build[32] = {0};
    if (!nvga_gate_on("nvga"))   // K1 mode (xnvg>=1) is enough; nvga=0 is the emergency switch
        return nullptr;
    // A3m: a second opt-in of its own, so that a K1 boot can carry NVGAControl (nvga=1) without the accelerator, whose
    // first boots may disturb WindowServer (2508c38b:docs/historico/diseno/NVGA-A3m-metal.md §6)
    if (!nvga_gate_on("nvgaccel"))
        return nullptr;
    if (!nvgak::layout_allows(provider))   // A6: logged and published by the guard
        return nullptr;
    const bool own_build = nvga_build_matches(build, sizeof(build));
    // Another build than the table's loads only when everything taken from the table was compared with this kernel.
    const char *unproven = own_build ? nullptr : nvgak::layout_unproven();
    if (unproven) {
        IOLog("NVGA: macOS %s no es la build de la tabla (%s) y no se ha podido comprobar: %s; no se adjunta\n", build,
              NVGA_IOFAM_BUILD, unproven);
        provider->setProperty("nvga-probe", unproven);   // the log of an early probe is often gone: ioreg keeps it
        return nullptr;
    }
    if (!nvga_rm_service(provider)) {
        IOLog("NVGA: XnuNvgRM no está sobre este dispositivo todavía; NVGA lo espera\n");
        provider->setProperty("nvga-probe", "XnuNvgRM todavía no está: esperando su publicación");
        nvga_rm_wait(provider);
        return nullptr;
    }
    IOService *r = IOGraphicsAccelerator2::probe(provider, score);
    provider->setProperty("nvga-probe", r ? "aceptado" : "IOGraphicsAccelerator2::probe lo rechazó");
    return r;
}

// ---- A3m ----

// Production publication is restricted to the independent Metal bundle.
struct nvga_metal_plugin {
    const char *key, *name, *cls;
};
static const struct nvga_metal_plugin nvga_metal_plugins[] = {
    { "nvgmetal", "../../../Library/GPUBundles/NVGMetal", "NVGMTLDevice" },
};
static const struct nvga_metal_plugin *volatile g_metal_plugin = &nvga_metal_plugins[0];
// OpenGL renderer bundles GLEngine loads (a name under /System/Library/Extensions, without ".bundle"). apple: Apple's
// OpenGL over our Metal device, the default. nvgl: NVGGL (gl/gld/nvggl), installed in /Library/GPUBundles like NVGMetal;
// first a pure forwarder to Apple's renderer that records the GLD calls, then NVIDIA's own GL. Root chooses it at run time
// (nvga_ctl publish nvgl), never by default; nvga_ctl publish applegl goes back.
struct nvga_gl_bundle {
    const char *key, *name;
};
static const struct nvga_gl_bundle nvga_gl_bundles[] = {
    { "apple", "AppleMetalOpenGLRenderer" },
    { "nvgl", "../../../Library/GPUBundles/NVGGL" },
};
static const struct nvga_gl_bundle *volatile g_gl_bundle = &nvga_gl_bundles[0];
static bool g_gl_family;   // the family's start set IOGLBundleName to Apple's itself: NVGA leaves that one alone
#define NVGA_STAMP_BYTES 16384u

static NVGAccelerator *volatile g_accel;   // one GPU on this machine

NVGAccelerator *nvgak::accelerator() { return __atomic_load_n(&g_accel, __ATOMIC_ACQUIRE); }

uint64_t nvgak::stamp_memory(NVGAccelerator *a, unsigned int *count)
{
    if (!a->stamps) {
        IOBufferMemoryDescriptor *md = IOBufferMemoryDescriptor::inTaskWithOptions(
            kernel_task, kIODirectionInOut | kIOMemoryPhysicallyContiguous, NVGA_STAMP_BYTES, 4096);
        if (md && md->prepare() == kIOReturnSuccess) {
            bzero(md->getBytesNoCopy(), NVGA_STAMP_BYTES);
            a->stamp_base = (volatile uint32_t *) md->getBytesNoCopy();
            a->stamp_count = NVGA_STAMP_BYTES / 4;
            a->stamps = md;
        } else if (md) {
            md->release();
        }
    }
    if (count)
        *count = a->stamps ? a->stamp_count : 0;
    return (uint64_t) (uintptr_t) a->stamps;
}

// As the reference driver's accelerator kext: one set of 32 GPU address ranges, shared by every task, from which the family
// hands out the addresses of its memory maps (IOAccelTask::allocate 0x14b9e2a2: range map +0x78). P5: range i is
// [NVGA_VA_BASE + i 2^40, +2^40) (rm/nvga_rm.h), one window each of NVGA's RM VA space where commitIntoGPUPageTable
// maps the memory for real (rm/nvga_vamap.c), so the ranges never overlap one another (the reference driver's all started at 0)
// and never reach the RM's own low addresses. withRange(0) is empty; deallocate() gives it the free range.
static_assert(NVGA_VA_WINDOWS == 32, "one window per family range");
static_assert(NVGA_VA_BASE % NVGA_VA_WINDOW == 0 && NVGA_VA_BASE >= NVGA_VA_WINDOWS * NVGA_VA_WINDOW,
              "the ranges are aligned windows above the 32 TiB they would otherwise overlap");
OSObject *nvgak::new_task(NVGAccelerator *a)
{
    for (unsigned i = 0; i < NVGA_VA_WINDOWS; i++)
        if (!a->ranges[i]) {
            IORangeAllocator *r = IORangeAllocator::withRange(0, 4096);
            if (r)
                r->deallocate(NVGA_VA_BASE + (IORangeScalar) i * NVGA_VA_WINDOW, NVGA_VA_WINDOW);
            a->ranges[i] = r;
        }
    NVGATask *t = OSTypeAlloc(NVGATask);
    if (t && !t->init(a, 1, (IORangeAllocator **) a->ranges)) {
        t->release();
        t = nullptr;
    }
    return t;
}

// A4, "nvga-selectors" (nvga_selstat.h): every call of the user clients NVGA subclasses, and every open, by process.
// Static (zero-filled, 256 records) so that it never needs an allocation or a lock on the caller's path, and lives as
// long as the kext: a user client can still be closing after stop().
static struct nvga_selstat g_selstat;

void nvgak::count_call(unsigned kind, uint32_t selector, IOReturn rc)
{
    char name[NVGA_SELSTAT_NAME];
    bzero(name, sizeof(name));
    proc_selfname(name, (int) sizeof(name));
    nvga_selstat_hit(&g_selstat, kind, selector, name, (uint32_t) rc);
}

// {"<process> <client> <selector>": {"calls": n, "<error code>": n, ..., "other-errors": n}}; the open of a client
// is "<process> open type <t>". Plus nvga-selectors-total and nvga-selectors-dropped (no free record).
static void nvga_publish_selectors(NVGAccelerator *a, uint64_t total)
{
    OSDictionary *d = OSDictionary::withCapacity(64);
    if (!d)
        return;
    for (unsigned i = 0; i < NVGA_SELSTAT_SLOTS; i++) {
        struct nvga_selstat_rec *r = &g_selstat.rec[i];
        uint64_t key = __atomic_load_n(&r->key, __ATOMIC_ACQUIRE);
        if (!key || !__atomic_load_n(&r->ready, __ATOMIC_ACQUIRE))
            continue;
        OSDictionary *e = OSDictionary::withCapacity(2 + NVGA_SELSTAT_RCS);
        if (!e)
            break;
        char k[64];
        unsigned kind = nvga_selstat_kind(key);
        uint32_t sel = nvga_selstat_selector(key);
        if (kind == NVGA_UC_NVGA && (sel & NVGA_SELSTAT_OPEN))   // an open of NVGA's own client: its full type
            snprintf(k, sizeof(k), "%s open type 0x4e47%04x", r->name, sel & 0xffffu);
        else
            snprintf(k, sizeof(k), "%s %s%s %u", r->name, nvga_selstat_kind_name(kind), kind == NVGA_UC_OPEN ? " type" : "",
                     sel);
        if (OSNumber *n = OSNumber::withNumber(__atomic_load_n(&r->calls, __ATOMIC_RELAXED), 64)) {
            e->setObject("calls", n);
            n->release();
        }
        for (unsigned j = 0; j < NVGA_SELSTAT_RCS; j++) {
            uint32_t code = __atomic_load_n(&r->rc_code[j], __ATOMIC_ACQUIRE);
            if (!code)
                continue;
            char c[16];
            snprintf(c, sizeof(c), "0x%08x", code);
            if (OSNumber *n = OSNumber::withNumber(__atomic_load_n(&r->rc_n[j], __ATOMIC_RELAXED), 64)) {
                e->setObject(c, n);
                n->release();
            }
        }
        if (uint64_t other = __atomic_load_n(&r->rc_other, __ATOMIC_RELAXED))
            if (OSNumber *n = OSNumber::withNumber(other, 64)) {
                e->setObject("other-errors", n);
                n->release();
            }
        d->setObject(k, e);
        e->release();
    }
    a->setProperty("nvga-selectors", d);
    d->release();
    a->setProperty("nvga-selectors-total", total, 64);
    a->setProperty("nvga-selectors-dropped", __atomic_load_n(&g_selstat.dropped, __ATOMIC_RELAXED), 64);
}

// A6, "nvga-wsurf": what WindowServer asked of the legacy surface and 2D context (nvga_wsurf.h). Plain numbers; a
// resource type is the family's word at +0x14 (0xc0: an IOSurface), absent while no such resource was seen.
static uint64_t nvga_wsurf_sum(const struct nvga_wsurf_stat *w)
{
    return w->swap + w->blit_copy + w->blit_fill + w->copy_from + w->copy_to + w->shape + w->dirty_bits + w->slot327 +
           w->slot333 + w->blit_done_rects + w->blit_clipped + w->blit_empty + w->blit_unbound + w->blit_no_core +
           w->blit_unlocked + w->blit_busy + w->blit_access + w->blit_format + w->blit_geometry + w->blit_failed +
           w->idmode_calls + w->front_copies + w->front_refused;
}

static void nvga_publish_wsurf(NVGAccelerator *a, const struct nvga_wsurf_stat *w)
{
    OSDictionary *d = OSDictionary::withCapacity(32);
    if (!d)
        return;
    struct { const char *k; uint64_t v; } n[] = {
        { "swap", w->swap }, { "swap-no-resource", w->swap_no_resource }, { "swap-presented", w->swap_presented },
        { "swap-refused", w->swap_refused }, { "swap-no-sink", w->swap_no_sink },
        { "blit-copy", w->blit_copy }, { "blit-copy-rects", w->blit_copy_rects }, { "blit-fill", w->blit_fill },
        { "blit-fill-rects", w->blit_fill_rects }, { "blit-rects-max", w->blit_rects_max },
        { "copy-from-buffer", w->copy_from }, { "copy-to-buffer", w->copy_to }, { "shape", w->shape },
        { "dirty-bits", w->dirty_bits }, { "slot327", w->slot327 }, { "slot327-presented", w->slot327_presented }, { "slot333", w->slot333 },
        { "blit-rect0", w->blit_rect0 }, { "fill-color", w->fill_color }, { "shape-mask", w->shape_mask },
        { "shape-w", w->shape_w }, { "shape-h", w->shape_h },
        // P7 (nvgawsurf=1): the blits NVGA did, and why it refused the others (nvga_wsurf.h)
        { "blit-done", w->blit_done }, { "blit-done-rects", w->blit_done_rects }, { "blit-clipped", w->blit_clipped },
        { "blit-empty", w->blit_empty }, { "blit-unbound", w->blit_unbound }, { "blit-no-core", w->blit_no_core },
        { "blit-unlocked", w->blit_unlocked }, { "blit-busy", w->blit_busy }, { "blit-access", w->blit_access },
        { "blit-format", w->blit_format }, { "blit-geometry", w->blit_geometry }, { "blit-failed", w->blit_failed },
        { "blit-last-access", w->blit_last_access }, { "blit-last-rm", w->blit_last_rm },
        // set_id_mode (slot 321): what WindowServer asked for and what the family refused
        { "idmode-calls", w->idmode_calls }, { "idmode-last", w->idmode_last }, { "idmode-or", w->idmode_or },
        { "idmode-failed", w->idmode_failed }, { "idmode-failed-last", w->idmode_failed_last },
        { "idmode-failed-status", w->idmode_failed_status }, { "idmode-retried", w->idmode_retried },
        // 0.6.48: legacy swaps copied to the framebuffer's front buffer (macOS 27 without IOPresentment)
        { "front-copies", w->front_copies }, { "front-bytes", w->front_bytes }, { "front-refused", w->front_refused },
        { "front-why", w->front_why }, { "front-us-last", w->front_us_last }, { "front-us-max", w->front_us_max },
        { "front-geom", w->front_geom },
    };
    for (auto &e : n)
        if (OSNumber *o = OSNumber::withNumber(e.v, 64)) {
            d->setObject(e.k, o);
            o->release();
        }
    struct { const char *k; uint32_t v1; } t[] = {
        { "swap-a-type", w->swap_a_type1 }, { "swap-b-type", w->swap_b_type1 }, { "blit-src-type", w->blit_src_type1 },
        { "blit-dst-type", w->blit_dst_type1 }, { "slot327-a-type", w->slot327_a_type1 },
        { "slot327-b-type", w->slot327_b_type1 },
    };
    for (auto &e : t)
        if (e.v1)
            if (OSNumber *o = OSNumber::withNumber((uint64_t) (e.v1 - 1u), 32)) {
                d->setObject(e.k, o);
                o->release();
            }
    // "on" with nvgawsurf=1, "off" without; absent until the first blit read the boot-arg
    if (w->blit_gate)
        if (OSString *o = OSString::withCStringNoCopy(w->blit_gate == 1 ? "on" : "off")) {
            d->setObject("blits", o);
            o->release();
        }
    a->setProperty("nvga-wsurf", d);
    d->release();
}
static uint64_t g_wsurf_published = ~0ULL;

// "nvga-slots": {slot name: calls}, refreshed every 2 s while the total changes, from a timer on NVGA's own work loop
// (not the family's). IOTimerEventSource, because thread_call_cancel_wait, the safe way to stop a thread call, is a
// private kernel symbol that kmutil refuses to link (13th K1 preparation, 2026-12-04).
static void nvga_publish(OSObject *owner, IOTimerEventSource *timer)
{
    NVGAccelerator *a = OSDynamicCast(NVGAccelerator, owner);
    if (!a)
        return;
    uint64_t total = 0;
    for (nvga_slot_stat *s = __atomic_load_n(&nvgak::slot_list, __ATOMIC_ACQUIRE); s; s = s->next)
        total += __atomic_load_n(&s->hits, __ATOMIC_RELAXED);
    if (total != a->published_hits) {
        if (OSDictionary *d = OSDictionary::withCapacity(48)) {
            for (nvga_slot_stat *s = __atomic_load_n(&nvgak::slot_list, __ATOMIC_ACQUIRE); s; s = s->next)
                if (OSNumber *n = OSNumber::withNumber(__atomic_load_n(&s->hits, __ATOMIC_RELAXED), 64)) {
                    d->setObject(s->name, n);
                    n->release();
                }
            a->setProperty("nvga-slots", d);
            d->release();
        }
        a->published_hits = total;
    }
    uint64_t calls = __atomic_load_n(&g_selstat.total, __ATOMIC_RELAXED);
    if (calls != a->published_calls) {
        nvga_publish_selectors(a, calls);
        a->published_calls = calls;
    }
    const struct nvga_wsurf_stat *w = nvgak::wsurf_stat();
    uint64_t ws = nvga_wsurf_sum(w);
    if (ws != g_wsurf_published) {
        nvga_publish_wsurf(a, w);
        g_wsurf_published = ws;
    }
    nvgak::ev_publish(a);   // P5: "nvga-events"
    nvgak::cache_publish(a);   // 0.6.47: "nvga-aperture"
    nvgak::a4_reap_detached(a);
    {   // A7: "nvga-lock-waits" = acquisitions, contended, total ms, longest ms, over 100 ms
        const struct nvgak::fam_wait_stats *fw = nvgak::fam_wait();
        static uint64_t shown = ~0ull;
        const uint64_t nw = __atomic_load_n(&fw->waits, __ATOMIC_RELAXED);
        if (nw != shown) {
            char t[160];
            snprintf(t, sizeof t, "locks %llu contended %llu wait %llu ms longest %llu ms over-100ms %llu",
                     (unsigned long long) fw->locks, (unsigned long long) nw, (unsigned long long) (fw->ns / 1000000),
                     (unsigned long long) (fw->max_ns / 1000000), (unsigned long long) fw->over100ms);
            a->setProperty("nvga-lock-waits", t);
            shown = nw;
        }
    }
    if (timer)
        timer->setTimeoutMS(2000);
}

// A6, as the reference driver's accelerator kext since b03ad413 (written in this project): once the family has started, the kext holds one
// reference on itself and never gives it back, so neither the kernel (which unloads a kext about a minute after its last
// instance is gone) nor `kmutil unload` can take its code away while something registered elsewhere still points into
// it: the static records of nvga-slots and nvga-selectors that user clients still closing after stop() write, the
// layout verdict, and from A4/A5 on the callbacks NVGA hands to NVGRM and NVGFramebuffer. A kext whose accelerator was
// declined in probe or before the family's start unloads as before. "nvga-stay-loaded" says which.
static volatile SInt32 g_stay_loaded;   // 0 nothing yet; 1 the reference is held; 2 wanted, not obtained
static void nvga_stay_loaded(NVGAccelerator *a)
{
    if (OSCompareAndSwap(0, 2, &g_stay_loaded)) {
        // kmod_info.id is this kext's load tag (what libkmod's OSKextGetCurrentLoadTag() returns), as the reference driver does
        OSReturn r = OSKextRetainKextWithLoadTag((OSKextLoadTag) kmod_info.id);
        if (r == kOSReturnSuccess)
            OSCompareAndSwap(2, 1, &g_stay_loaded);
        else
            IOLog("NVGA: no se pudo retener el kext (0x%x)\n", r);
    }
    a->setProperty("nvga-stay-loaded", g_stay_loaded == 1 ? "held" : "not-obtained");
}

bool NVGAccelerator::start(IOService *provider)
{
    rm = nullptr;
    rm_status = 0;
    stamps = nullptr;
    stamp_base = nullptr;
    stamp_count = 0;
    for (unsigned i = 0; i < 32; i++)
        ranges[i] = nullptr;
    publisher = nullptr;
    publisher_loop = nullptr;
    published_hits = 0;
    published_calls = 0;
    a4 = nullptr;
    metal_armed = false;

    IOPCIDevice *pci = OSDynamicCast(IOPCIDevice, provider);
    IOService *xr = nvga_rm_service(provider);
    if (!pci || !xr) {
        IOLog("NVGA: A3m: %s\n", pci ? "XnuNvgRM ya no está" : "el proveedor no es un IOPCIDevice");
        return false;
    }
    struct nvg_rm_ptrs ptrs;
    bzero(&ptrs, sizeof(ptrs));
    ptrs.abi = NVG_RM_PTRS_ABI;
    ptrs.size = sizeof(ptrs);
    IOReturn r = xr->callPlatformFunction(NVG_RM_PTRS_FUNCTION, false, &ptrs, nullptr, nullptr, nullptr);
    if (r != kIOReturnSuccess) {
        IOLog("NVGA: A3m: nvgRmPointers 0x%x (abi %u)\n", r, ptrs.abi);
        return false;
    }
#ifndef NVGA_EXPECTED_RM_VERSION
#error NVGA_EXPECTED_RM_VERSION must be set from the selected OGKM version by build_kext.sh
#endif
    // The RM pointer-table ABI is not sufficient to prove that RM object layouts and ioctl semantics match this
    // accelerator build. Refuse to attach before any RM-backed operation when the runtime and compile-time releases
    // differ. build_kext.sh derives the expected string from the same OGKM version.mk as the headers above.
    if (!ptrs.version || strcmp(ptrs.version, NVGA_EXPECTED_RM_VERSION) != 0) {
        IOLog("NVGA: RM NVIDIA %s, backend built for %s; refusing to attach\n",
              ptrs.version ? ptrs.version : "(null)", NVGA_EXPECTED_RM_VERSION);
        return false;
    }
    // A3m opens no RM client: none of its slots uses one (no VRAM through the family, §4), and opening the GPU here, at
    // boot, would put a GPU open ahead of the K1 ladder (whose L2 is exactly that) and of every test of the boot. The RM
    // is opened when a slot first needs it (VRAM resources, D-A12's copy channel), as NVGAControl does on its first
    // SELFTEST. Here only the table is checked: NVGRM answers and is the exact version this backend was built for.
    // A4: NVGA's RM client opens on the first use of NVGA's own user client (nvga_surf.cpp), not here
    if (!nvgak::a4_init(this, &ptrs, pci->getBusNumber(), pci->getDeviceNumber(), pci->getFunctionNumber())) {
        IOLog("NVGA: A4: sin memoria para el estado de superficies\n");
        return false;
    }
    setProperty("nvga-rm-version", ptrs.version ? ptrs.version : "?");
    setProperty("nvga-rm", "ptrs-ok, sin abrir (se abre con el primer cliente de NVGA)");
    setProperty("nvga-state", "starting-family");
    __atomic_store_n(&g_accel, this, __ATOMIC_RELEASE);
    if (!IOGraphicsAccelerator2::start(provider)) {
        IOLog("NVGA: A3m: IOGraphicsAccelerator2::start falló\n");
        setProperty("nvga-state", "family-start-failed");
        __atomic_store_n(&g_accel, (NVGAccelerator *) nullptr, __ATOMIC_RELEASE);
        nvgak::a4_stop(this);
        return false;
    }
    // what programs that walk IOAccelerator services read (as the reference driver publishes them); no MetalPluginName yet (above)
    if (!getProperty("IOAccelRevision"))
        setProperty("IOAccelRevision", 2ULL, 32);
    if (!getProperty("IOVARendererID"))
        setProperty("IOVARendererID", 0x01020000ULL, 32);
    setProperty("NVAccelPrimary", kOSBooleanTrue);
    setProperty("NVAccelHeadless", kOSBooleanTrue);
    setProperty("nvga-phase", "A3m");
    setProperty("nvga-metal", kOSBooleanFalse);
    setProperty("nvga-state", "started");
    nvgak::rmc_start(this);   // A8: the carriers of RMT clients (spec 02 §3), before registerService lets anyone open
    nvgak::perf_start(this, &ptrs, pci->getBusNumber(), pci->getDeviceNumber(), pci->getFunctionNumber());   // A8: spec 09 §2
    if (IOWorkLoop *wl = IOWorkLoop::workLoop()) {
        IOTimerEventSource *t = IOTimerEventSource::timerEventSource(this, nvga_publish);
        if (t && wl->addEventSource(t) == kIOReturnSuccess) {
            publisher_loop = wl;
            publisher = t;
            t->setTimeoutMS(10);
        } else {
            if (t)
                t->release();
            wl->release();
        }
    }
    nvgak::gpusel_publish(this, pci);   // read-only diagnostics: GPU census and the selection policy's answer
    nvga_stay_loaded(this);
    setProperty("nvga-layout", nvgak::layout_text());
    OSString *inherited_gl = OSDynamicCast(OSString, getProperty("IOGLBundleName"));
    g_gl_family = inherited_gl && inherited_gl->isEqualTo(nvga_gl_bundles[0].name);
    if (!g_gl_family)
        removeProperty("IOGLBundleName");
    // Never publish a plugin inherited from another driver or stale personality.
    removeProperty("MetalPluginName");
    removeProperty("MetalPluginClassName");
    removeProperty("NVGVideoDecode");
    setProperty("nvga-gl", __atomic_load_n(&g_gl_bundle, __ATOMIC_ACQUIRE)->key);
    setProperty("nvga-metal-plugin", __atomic_load_n(&g_metal_plugin, __ATOMIC_ACQUIRE)->key);
    IOLog("NVGA: A3m: acelerador arrancado sin pantalla sobre NVGRM %s; Metal sin armar\n",
          ptrs.version ? ptrs.version : "?");
    registerService();
    nvgak::fbreg_start(this);   // A8 (spec 01 §3 7.10-7.13, 08 §1-§3): enableAccelerator, late framebuffer registration
    return true;
}

// NVGVideoDecode: the IORegistryRequiredKey of NVGMetal's VideoToolbox decoder (metal/video/vtplugin): VideoToolbox offers it
// only while this boolean is on the accelerator. Published with the Metal plugin (the decoder runs on NVGMetal's device), and
// only for the nvgmetal plugin; validated on the GPU 12-dic (24/24 clips exact, PR #231). nvgavideo=0 keeps it off.
static void nvga_publish_video(NVGAccelerator *a, bool on, const struct nvga_metal_plugin *p)
{
    if (on && p == &nvga_metal_plugins[0] && nvga_default_on("nvgavideo"))
        a->setProperty("NVGVideoDecode", true);
    else
        a->removeProperty("NVGVideoDecode");
}

static void nvga_publish_metal(NVGAccelerator *a, bool on)
{
    const struct nvga_metal_plugin *p = __atomic_load_n(&g_metal_plugin, __ATOMIC_ACQUIRE);
    const struct nvga_gl_bundle *g = __atomic_load_n(&g_gl_bundle, __ATOMIC_ACQUIRE);
    if (on) {
        a->setProperty("MetalPluginName", p->name);
        a->setProperty("MetalPluginClassName", p->cls);
        if (!g_gl_family || g != &nvga_gl_bundles[0])
            a->setProperty("IOGLBundleName", g->name);
    } else {
        a->removeProperty("MetalPluginName");
        a->removeProperty("MetalPluginClassName");
        if (!g_gl_family)
            a->removeProperty("IOGLBundleName");
        else
            a->setProperty("IOGLBundleName", nvga_gl_bundles[0].name);   // the family's own, as start found it
    }
    nvga_publish_video(a, on, p);
}

// Root only: {"nvga-metal": true} publishes MetalPluginName, MetalPluginClassName and IOGLBundleName (processes started
// afterwards get the Metal device); false withdraws them. Only nvgmetal, and apple or nvgl, are accepted.
// Everything else goes to the family.
IOReturn NVGAccelerator::setProperties(OSObject *properties)
{
    OSDictionary *d = OSDynamicCast(OSDictionary, properties);
    if (d && d->getObject("nvga-present"))   // A5: the display pipes (nvga_present.cpp)
        return nvgak::present_set_property(this, d->getObject("nvga-present"));
    OSBoolean *arm = d ? OSDynamicCast(OSBoolean, d->getObject("nvga-metal")) : nullptr;
    OSString *which = d ? OSDynamicCast(OSString, d->getObject("nvga-metal-plugin")) : nullptr;
    OSString *gl = d ? OSDynamicCast(OSString, d->getObject("nvga-gl")) : nullptr;
    const bool requested = d && (d->getObject("nvga-metal") ||
                                  d->getObject("nvga-metal-plugin") || d->getObject("nvga-gl"));
    if (!requested)
        return IOGraphicsAccelerator2::setProperties(properties);
    if ((d->getObject("nvga-metal") && !arm) ||
        (d->getObject("nvga-metal-plugin") && !which) ||
        (d->getObject("nvga-gl") && !gl))
        return kIOReturnBadArgument;
    if (IOUserClient::clientHasPrivilege(current_task(), kIOClientPrivilegeAdministrator) != kIOReturnSuccess)
        return kIOReturnNotPrivileged;
    // Validate all choices before mutating any property.
    if ((gl && !gl->isEqualTo(nvga_gl_bundles[0].key) && !gl->isEqualTo(nvga_gl_bundles[1].key)) ||
        (which && !which->isEqualTo(nvga_metal_plugins[0].key)))
        return kIOReturnBadArgument;
    if (gl) {
        const struct nvga_gl_bundle *g = nullptr;
        for (const struct nvga_gl_bundle &c : nvga_gl_bundles)
            if (gl->isEqualTo(c.key))
                g = &c;
        if (!g)
            return kIOReturnBadArgument;
        __atomic_store_n(&g_gl_bundle, g, __ATOMIC_RELEASE);
        setProperty("nvga-gl", g->key);
        IOLog("NVGA: A6: OpenGL %s\n", g->name);
        if (!arm && !which) {
            if (metal_armed)
                nvga_publish_metal(this, true);
            return kIOReturnSuccess;
        }
    }
    if (which) {
        const struct nvga_metal_plugin *p = nullptr;
        for (const struct nvga_metal_plugin &c : nvga_metal_plugins)
            if (which->isEqualTo(c.key))
                p = &c;
        if (!p)
            return kIOReturnBadArgument;
        __atomic_store_n(&g_metal_plugin, p, __ATOMIC_RELEASE);
        setProperty("nvga-metal-plugin", p->key);
        IOLog("NVGA: A6: plugin Metal %s (%s)\n", p->key, p->cls);
        if (!arm) {
            if (metal_armed)
                nvga_publish_metal(this, true);
            return kIOReturnSuccess;
        }
    }
    nvga_publish_metal(this, arm->isTrue());
    metal_armed = arm->isTrue();
    setProperty("nvga-metal", arm);
    IOLog("NVGA: A3m: Metal %s\n", metal_armed ? "armado (procesos nuevos)" : "desarmado");
    return kIOReturnSuccess;
}

// 0.6.4 (nvgadesk=1, NVGAccelerator.h): {"nvga-metal": true} from the kernel, with the plugin and GL already chosen
void nvgak::metal_arm_kernel(NVGAccelerator *a)
{
    nvga_publish_metal(a, true);
    a->metal_armed = true;
    a->setProperty("nvga-metal", kOSBooleanTrue);
    IOLog("NVGA: 0.6.4 nvgadesk: Metal armado desde el kernel (antes de WindowServer)\n");
}

void NVGAccelerator::stop(IOService *provider)
{
    nvgak::perf_stop(this);   // A8: PerformanceStatistics' timers and RM client, before NVGA's own client (a4_stop)
    nvgak::rmc_stop(this);   // A8: no RMT open enters any more; the carriers are let go
    nvgak::fbreg_stop(this);   // A8 (spec 08 §1): no more framebuffer notifications; framebuffers and machine let go
    if (publisher) {   // removeEventSource takes the work loop's gate: no timeout runs after it returns
        IOTimerEventSource *t = (IOTimerEventSource *) publisher;
        t->cancelTimeout();
        ((IOWorkLoop *) publisher_loop)->removeEventSource(t);
        t->release();
        ((IOWorkLoop *) publisher_loop)->release();
        publisher = nullptr;
        publisher_loop = nullptr;
    }
    nvgak::ev_stop(this);          // P5: the event pump stopped, mirrors and family mappings given back to the RM
    nvgak::present_stop(this);     // A5: heads back to the framebuffer's own buffer, display work loop stopped
    nvgak::a4_stop(this);   // under the family's lock, which the family's stop may take down
    nvgak::present_finish(this);   // A5: the NVKMS memory a4_stop's frees left waiting
    IOGraphicsAccelerator2::stop(provider);
    __atomic_store_n(&g_accel, (NVGAccelerator *) nullptr, __ATOMIC_RELEASE);
    for (unsigned i = 0; i < 32; i++)
        if (ranges[i]) {
            ((IORangeAllocator *) ranges[i])->release();
            ranges[i] = nullptr;
        }
    if (stamps) {
        ((IOBufferMemoryDescriptor *) stamps)->complete();
        ((IOBufferMemoryDescriptor *) stamps)->release();
        stamps = nullptr;
        stamp_base = nullptr;
    }
    if (rm) {
        nvga_rm_close(rm);
        IOFree(rm, sizeof(*rm));
        rm = nullptr;
    }
}
