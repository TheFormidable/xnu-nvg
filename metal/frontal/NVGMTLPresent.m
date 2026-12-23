/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal frontal, package "presentación": IOSurface-backed textures, drawables and presentDrawable, with
 * NVGAccelerator's surfaces and write holds (nvg-core: metal/core/nvg_present.h). This file belongs to that package
 * (NVGMTLInternal.h).
 *
 *  - newTextureWithDescriptor:iosurface:plane: (also how CAMetalLayer makes its drawables' textures: MetalTest's census,
 *    doc 10 §3) places the texture on the plane's own video memory: the runtime's surface token, granted by
 *    NVGAccelerator (NGI nvg_runtime_surface), imported as OPAQUE_FD. A plane that cannot be placed exactly goes by the
 *    copy route (P2: an image of the device's own memory and the plane imported as a buffer) and, when NVGA cannot hold
 *    it at all, by P3: a private image the CPU keeps in step with the plane under IOSurfaceLock (nvg_present.h); the
 *    texture is nil only for no memory or a format that has no 2D plane texture, as the reference driver's (SkyLight aborts on nil).
 *    Each such surface logs its reason, with what the exact import and the copy route said.
 *  - The kernel side of the holds (NVGA_SEL_HOLD, NVGA_SEL_SURF_DIRTY, NVGA_SEL_SURF_STATE) goes through one
 *    NVGA_UC_CONTROL connection of the process on the NVGAccelerator service, opened on first use and never closed:
 *    closing any NVGA connection of a task revokes all of the task's grants and holds (NVGA-A4-superficies.md), the
 *    runtime's included. The runtime's grants go through its own connection, also kept for the process.
 *  - CPU writes (NVGA §9.3): nvg-core grants a plane again (the runtime's nvg_surface_refresh_v1) when a command buffer
 *    uses it and its IOSurfaceGetSeed moved since the last grant; NVGA uploads what the CPU wrote before answering.
 *  - presentDrawable: Metal's rule: the drawable is presented once the command buffer is scheduled, so after its holds
 *    were opened (nvg_present_commit, before the submission), on a serial queue of its own (C-114). atTime / afterMinimumDuration ask the drawable the same.
 *    A drawable of a P3 texture waits for the copy of its pixels to the surface's pages (nvg_present_after_out). */
#include "nvg_fps_limit.h"
#include <os/lock.h>
#include <time.h>
#import "NVGMTLInternal.h"
#import <IOKit/IOKitLib.h>
#import <IOSurface/IOSurfaceRef.h>
#import <objc/runtime.h>
#import <objc/message.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <os/lock.h>
#include <stdatomic.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include "nvg_present.h"
#include "nvg_api.h"
#include "nvg_texture_fmt.h"   /* NVG_PASS_DUMP: bytes per texel */
#if __has_include("NVGMTLTextures.h")
#import "NVGMTLTextures.h"
#define NVGMTL_HAVE_TEXTURES 1
#endif

#ifdef NVGMTL_HAVE_TEXTURES   /* without the textures package there is no IOSurface texture, so nothing below is used */
/* ==== the kernel side (struct nvg_present_kernel) ===================================================================== */
struct present_kernel {
    nvg_surface_entry rt;              /* the runtime's surface token */
};

/* the process's NVGA_UC_CONTROL connection: opened once, never closed (a close revokes the task's grants) */
static pthread_mutex_t nvga_mu = PTHREAD_MUTEX_INITIALIZER;
static io_connect_t nvga_connection;
static int nvga_tried;
static io_connect_t nvga_conn(void)
{
    pthread_mutex_lock(&nvga_mu);
    if (!nvga_tried) {
        nvga_tried = 1;
        io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
        kern_return_t kr = s ? IOServiceOpen(s, mach_task_self(), NVGA_UC_CONTROL, &nvga_connection) : KERN_FAILURE;
        if (s) IOObjectRelease(s);
        if (kr != KERN_SUCCESS) { nvga_connection = 0; NVGMTLLog("presentation: no NVGA_UC_CONTROL on NVGAccelerator (0x%x)", kr); }
    }
    io_connect_t c = nvga_connection;
    pthread_mutex_unlock(&nvga_mu);
    return c;
}
static int nvga_call(struct present_kernel *k, uint32_t sel, void *rec, size_t size)
{
    (void)k;
    io_connect_t c = nvga_conn();
    if (!c) return ENODEV;
    size_t n = size;
    kern_return_t kr = IOConnectCallStructMethod(c, sel, rec, size, rec, &n);
    if (kr != KERN_SUCCESS || n != size) { NVGMTLLog("presentation: NVGA selector %u failed (0x%x)", sel, kr); return EIO; }
    return 0;
}
static int k_vram_fd(void *ctx, uint32_t surface, uint32_t plane, uint64_t bytes, uint64_t alloc, uint32_t type, int *fd)
{
    (void)alloc; (void)type;   /* the grant decides the memory; the import sizes it from the image's requirements */
    struct present_kernel *k = ctx;
    *fd = k->rt.vram_fd(surface, plane, bytes);
    if (*fd >= 0) return 0;
    const int e = k->rt.error();
    return e > 0 ? e : EIO;
}
static void k_vram_close(void *ctx, int fd) { ((struct present_kernel *)ctx)->rt.vram_close(fd); }
/* ABI 1.6: the 64-byte record carries the row pitch of the plane's video memory (NVGA 0.6.43); ABI 1.5 the 56-byte one
 * the write generation (an NVGA before 0.6.39 takes only the 48 bytes of ABI 1.4: then gen_valid stays 0 and P3
 * decides by the seed and the residency, as before). Each kext refuses a record longer than its own. */
static int k_state(void *ctx, struct nvga_surf_state *s)
{
    static _Atomic int level;   /* 0: try 64, 1: 56, 2: 48 */
    int lv = atomic_load(&level);
    if (lv == 0) {
        struct nvga_surf_state t = *s;
        if (!nvga_call(ctx, NVGA_SEL_SURF_STATE, &t, sizeof t)) { *s = t; return 0; }
    }
    s->pitch = 0; s->pitch_valid = 0;
    if (lv <= 1) {
        struct nvga_surf_state t = *s;
        if (!nvga_call(ctx, NVGA_SEL_SURF_STATE, &t, NVGA_SURF_STATE_V2_SIZE)) {
            *s = t; s->pitch = 0; s->pitch_valid = 0;
            if (lv == 0 && !atomic_exchange(&level, 1))
                NVGMTLLog("presentation: NVGA without the video memory's row pitch (ABI before 1.6): planes of 64-byte rows stay on P3");
            return 0;
        }
    }
    s->gen = 0; s->gen_valid = 0;
    const int e = nvga_call(ctx, NVGA_SEL_SURF_STATE, s, NVGA_SURF_STATE_V1_SIZE);
    if (!e && atomic_exchange(&level, 2) != 2) NVGMTLLog("presentation: NVGA without the write generation (ABI before 1.5): P3 reads by seed and residency");
    s->gen = 0; s->gen_valid = 0; s->pitch = 0; s->pitch_valid = 0;
    return e;
}
static int k_dirty(void *ctx, struct nvga_surf_share *r) { return nvga_call(ctx, NVGA_SEL_SURF_DIRTY, r, sizeof *r); }
static int k_hold(void *ctx, struct nvga_hold_req *r) { return nvga_call(ctx, NVGA_SEL_HOLD, r, sizeof *r); }
static int k_seed(void *ctx, void *owner, uint32_t *seed) { (void)ctx; *seed = IOSurfaceGetSeed((IOSurfaceRef)owner); return 0; }
static int k_refresh(void *ctx, uint32_t surface, uint32_t plane, uint64_t bytes, uint32_t *status, uint32_t *block)
{
    struct present_kernel *k = ctx;
    if (!k->rt.refresh(surface, plane, bytes, status, block)) return 0;
    const int e = k->rt.error();
    return e > 0 ? e : EIO;
}
static void k_log(void *ctx, const char *line) { (void)ctx; NVGMTLLog("presentation: %s", line); }
/* route P3 (nvg_present.h): the surface's own lock is the CPU's way to its pages, for other processes too */
static int k_cpu_begin(void *ctx, void *owner, uint32_t plane, int write, void **base)
{
    (void)ctx;
    IOSurfaceRef s = (IOSurfaceRef)owner;
    const IOSurfaceLockOptions o = write ? 0 : kIOSurfaceLockReadOnly;
    if (IOSurfaceLock(s, o, NULL) != kIOReturnSuccess) return EIO;
    void *b = IOSurfaceGetPlaneCount(s) ? IOSurfaceGetBaseAddressOfPlane(s, plane) : IOSurfaceGetBaseAddress(s);
    if (!b) { IOSurfaceUnlock(s, o, NULL); return EFAULT; }
    *base = b;
    return 0;
}
static int k_cpu_end(void *ctx, void *owner, uint32_t plane, int write, uint32_t *seed)
{
    (void)ctx; (void)plane;
    uint32_t after = 0;
    if (IOSurfaceUnlock((IOSurfaceRef)owner, write ? 0 : kIOSurfaceLockReadOnly, &after) != kIOReturnSuccess) return EIO;
    *seed = after;   /* a write lock's unlock moved it: the seed of the pixels just written */
    return 0;
}
static void k_retain(void *ctx, void *owner) { (void)ctx; CFRetain((IOSurfaceRef)owner); }
static void k_release(void *ctx, void *owner) { (void)ctx; CFRelease((IOSurfaceRef)owner); }

/* one per device, kept with it (associated object), attached to nvg-core on the first IOSurface texture */
@interface NVGMTLPresentKernel : NSObject
@property (nonatomic, readonly) struct present_kernel *k;
@end
@implementation NVGMTLPresentKernel { struct present_kernel _k; }
- (struct present_kernel *)k { return &_k; }
@end

static const void *kPresentKey = &kPresentKey;

/* 0, or -1 with the reason */
static int attach(NVGMTLDevice *d, char *why, size_t n)
{
    static NSObject *attachLock; static dispatch_once_t once;   /* not the device's monitor: apps may hold it */
    dispatch_once(&once, ^{ attachLock = [NSObject new]; });
    @synchronized(attachLock) {
        NVGMTLPresentKernel *pk = objc_getAssociatedObject(d, kPresentKey);
        if (pk) return 0;
        nvg_runtime *rt = d.runtime;
        if (!rt) { snprintf(why, n, "the device has no runtime"); return -1; }
        pk = [NVGMTLPresentKernel new];
        nvg_surface_entry *e = &pk.k->rt;
        e->h = (nvg_header){ NVG_STRUCT_SURFACE_ENTRY, sizeof *e };
        nvg_result r = nvg_runtime_surface(rt, e);
        struct nvg_present_kernel k;
        if (!r)
            k = (struct nvg_present_kernel){ pk.k, k_vram_fd, k_vram_close, k_state, k_dirty, k_hold, k_seed, k_refresh, k_log, 0,
                                             k_cpu_begin, k_cpu_end, k_retain, k_release };
        else {   /* no way to NVGA's video memory: every IOSurface texture is a private image the CPU keeps in step (P3) */
            NVGMTLLog("presentation: the runtime has no IOSurface entry points (%d): %s; IOSurface textures use the CPU route only",
                      r, nvg_runtime_error(rt));
            k = (struct nvg_present_kernel){ pk.k, NULL, NULL, NULL, NULL, NULL, k_seed, NULL, k_log, 0,
                                             k_cpu_begin, k_cpu_end, k_retain, k_release };
        }
        if (nvg_present_attach(d.core, &k)) { snprintf(why, n, "nvg-core refused the presentation kernel side"); return -1; }
        objc_setAssociatedObject(d, kPresentKey, pk, OBJC_ASSOCIATION_RETAIN);
    }
    return 0;
}

/* Reject values that cannot be represented in the C bridge before
 * narrowing geometry, including the caller's plane index. */
static bool surface_geometry_fits(IOSurfaceRef s, NSUInteger plane)
{
    size_t count = IOSurfaceGetPlaneCount(s);
    if (count > 2 || plane >= (count ? count : 1)) return false;
    if (!count)
        return IOSurfaceGetWidth(s) <= UINT32_MAX && IOSurfaceGetHeight(s) <= UINT32_MAX &&
            IOSurfaceGetBytesPerRow(s) <= UINT32_MAX && IOSurfaceGetBytesPerElement(s) <= UINT32_MAX &&
            IOSurfaceGetElementWidth(s) <= UINT32_MAX && IOSurfaceGetElementHeight(s) <= UINT32_MAX;
    for (size_t i = 0; i < count; ++i)
        if (IOSurfaceGetWidthOfPlane(s, i) > UINT32_MAX || IOSurfaceGetHeightOfPlane(s, i) > UINT32_MAX ||
            IOSurfaceGetBytesPerRowOfPlane(s, i) > UINT32_MAX || IOSurfaceGetBytesPerElementOfPlane(s, i) > UINT32_MAX ||
            IOSurfaceGetElementWidthOfPlane(s, i) > UINT32_MAX || IOSurfaceGetElementHeightOfPlane(s, i) > UINT32_MAX) return false;
    return true;
}

/* MTLTextureDescriptor -> nvg_texture_desc (the fields nvg_present checks; the textures package reads the rest) */
static struct nvg_texture_desc tex_desc(MTLTextureDescriptor *t)
{
    struct nvg_texture_desc d = { 0 };
    d.type = (uint32_t)t.textureType; d.pixel_format = (uint32_t)t.pixelFormat;
    d.width = (uint32_t)t.width; d.height = (uint32_t)t.height; d.depth = (uint32_t)t.depth;
    d.mip_levels = (uint32_t)t.mipmapLevelCount; d.array_length = (uint32_t)t.arrayLength; d.sample_count = (uint32_t)t.sampleCount;
    d.usage = (uint32_t)t.usage; d.storage = (uint32_t)t.storageMode;
    const MTLTextureSwizzleChannels s = t.swizzle;
    d.swizzle = (uint32_t)s.red | (uint32_t)s.green << 8 | (uint32_t)s.blue << 16 | (uint32_t)s.alpha << 24;
    if (d.swizzle == (MTLTextureSwizzleRed | MTLTextureSwizzleGreen << 8 | MTLTextureSwizzleBlue << 16 | (uint32_t)MTLTextureSwizzleAlpha << 24))
        d.swizzle = 0;
    return d;
}

/* the plane as IOSurface's getters describe it */
static struct nvg_surface_plane surface_plane(IOSurfaceRef s, NSUInteger plane)
{
    struct nvg_surface_plane p = { 0 };
    p.owner = (void *)s;   /* for IOSurfaceGetSeed; the texture retains the surface */
    const size_t planes = IOSurfaceGetPlaneCount(s);
    p.surface = IOSurfaceGetID(s); p.plane = (uint32_t)plane; p.planes = (uint32_t)planes;
    p.alloc = IOSurfaceGetAllocSize(s);
    const uintptr_t base = (uintptr_t)IOSurfaceGetBaseAddress(s);
    p.no_cpu = !base;   /* V9: a protected surface (DRM video) is mapped nowhere in this process */
    if (!planes) {
        p.width = (uint32_t)IOSurfaceGetWidth(s); p.height = (uint32_t)IOSurfaceGetHeight(s);
        p.bytes_per_row = (uint32_t)IOSurfaceGetBytesPerRow(s); p.bytes_per_element = (uint32_t)IOSurfaceGetBytesPerElement(s);
        p.element_w = (uint32_t)IOSurfaceGetElementWidth(s); p.element_h = (uint32_t)IOSurfaceGetElementHeight(s);
        p.offset = 0;
        return p;
    }
    const size_t i = plane < planes ? plane : 0, o = planes == 2 ? 1 - i : i;
    p.width = (uint32_t)IOSurfaceGetWidthOfPlane(s, i); p.height = (uint32_t)IOSurfaceGetHeightOfPlane(s, i);
    p.bytes_per_row = (uint32_t)IOSurfaceGetBytesPerRowOfPlane(s, i);
    p.bytes_per_element = (uint32_t)IOSurfaceGetBytesPerElementOfPlane(s, i);
    p.element_w = (uint32_t)IOSurfaceGetElementWidthOfPlane(s, i); p.element_h = (uint32_t)IOSurfaceGetElementHeightOfPlane(s, i);
    const uintptr_t pb = (uintptr_t)IOSurfaceGetBaseAddressOfPlane(s, i), ob = (uintptr_t)IOSurfaceGetBaseAddressOfPlane(s, o);
    p.offset = (base && pb >= base) ? pb - base : UINT64_MAX;
    p.other_width = (uint32_t)IOSurfaceGetWidthOfPlane(s, o); p.other_height = (uint32_t)IOSurfaceGetHeightOfPlane(s, o);
    p.other_bytes_per_row = (uint32_t)IOSurfaceGetBytesPerRowOfPlane(s, o);
    p.other_bytes_per_element = (uint32_t)IOSurfaceGetBytesPerElementOfPlane(s, o);
    p.other_offset = (base && ob >= base) ? ob - base : UINT64_MAX;
    return p;
}

/* A texture over an IOSurface plane: the textures package's texture whose memory is the plane's video memory. */
@interface NVGMTLSurfaceTexture : NVGMTLTexture
- (instancetype)initWithDevice:(NVGMTLDevice *)device surface:(struct nvg_surface_texture *)st descriptor:(MTLTextureDescriptor *)desc
                     iosurface:(IOSurfaceRef)surface plane:(NSUInteger)plane;
@end
@implementation NVGMTLSurfaceTexture {
    NVGMTLDevice *_dev;
    struct nvg_surface_texture *_st;
    IOSurfaceRef _surface;
    NSUInteger _plane;
}
- (instancetype)initWithDevice:(NVGMTLDevice *)device surface:(struct nvg_surface_texture *)st descriptor:(MTLTextureDescriptor *)desc
                     iosurface:(IOSurfaceRef)surface plane:(NSUInteger)plane
{
    if (!(self = [super initWithDevice:device texture:st->tex descriptor:desc])) return nil;
    _dev = device; _st = st; _surface = (IOSurfaceRef)CFRetain(surface); _plane = plane;
    return self;
}
- (IOSurfaceRef)iosurface { return _surface; }
- (NSUInteger)iosurfacePlane { return _plane; }
/* route P3: the image is private, the plane's pixels are written to its pages after the GPU is done */
- (BOOL)cpuRoute { return _st && _st->cpu; }
/* the textures package calls this from its dealloc instead of nvg_texture_destroy: the texture and the imported memory
 * go together, the memory after the image */
- (void)destroyCore { nvg_present_texture_destroy(_dev.core, _st); _st = NULL; }
/* the core texture goes before the surface it reads the seed of (the superclass's dealloc then finds nothing left) */
- (void)dealloc { [self destroyCore]; if (_surface) CFRelease(_surface); }
@end

/* GBGR422 / BGRG422 over an IOSurface plane ('2vuy', 'yuvs': camera previews, Photo Booth). The driver has no packed 4:2:2
 * format, so the texture is the textures package's RGBA8 image of samples (nvg_y422.h) and its samples are made by the CPU
 * from the plane's bytes before each command buffer that uses it, when the surface's seed moved (as the reference driver
 * does for these formats). CPU access goes to the package's copy of the packed bytes. */
@interface NVGMTLY422SurfaceTexture : NVGMTLTexture
- (void)nvgRefresh;
@end
static void y422_refresh(void *arg) { [(__bridge NVGMTLY422SurfaceTexture *)arg nvgRefresh]; }
@implementation NVGMTLY422SurfaceTexture {
    NVGMTLDevice *_ydev;
    IOSurfaceRef _surface;
    NSUInteger _plane;
    struct nvg_cpu_source *_src;
    uint32_t _seed;
    BOOL _synced;
    os_unfair_lock _lock;
    _Atomic(pthread_t) _owner;   /* the thread inside nvgRefresh: its own copy commits a command buffer, whose hook calls back */
}
- (instancetype)initWithDevice:(NVGMTLDevice *)device texture:(struct nvg_texture *)t descriptor:(MTLTextureDescriptor *)desc
                     iosurface:(IOSurfaceRef)surface plane:(NSUInteger)plane
{
    if (!(self = [super initWithDevice:device texture:t descriptor:desc])) return nil;
    _ydev = device; _surface = (IOSurfaceRef)CFRetain(surface); _plane = plane; _lock = OS_UNFAIR_LOCK_INIT;
    char why[256];
    if (nvg_present_cpu_source_add(device.core, t, y422_refresh, (__bridge void *)self, &_src, why, sizeof why)) {
        NVGMTLLog("IOSurface %u as %s: %s", IOSurfaceGetID(surface), desc.pixelFormat == MTLPixelFormatGBGR422 ? "GBGR422" : "BGRG422", why);
        return nil;
    }
    [self nvgRefresh];
    return self;
}
- (IOSurfaceRef)iosurface { return _surface; }
- (NSUInteger)iosurfacePlane { return _plane; }
- (void)nvgRefresh
{
    /* nvg_texture_replace copies through the GPU, and that command buffer's commit hook refreshes the CPU sources again:
     * on this thread that is the copy being made now, not a new one (a second os_unfair_lock_lock here was SIGILL;
     * yuv422.m 'yuvs', K1 M17) */
    if (atomic_load(&_owner) == pthread_self()) return;
    os_unfair_lock_lock(&_lock);
    atomic_store(&_owner, pthread_self());
    const uint32_t seed = IOSurfaceGetSeed(_surface);
    if (!_synced || seed != _seed) {
        if (IOSurfaceLock(_surface, kIOSurfaceLockReadOnly, NULL) == kIOReturnSuccess) {
            const uint8_t *base = IOSurfaceGetBaseAddressOfPlane(_surface, _plane);
            const size_t bpr = IOSurfaceGetBytesPerRowOfPlane(_surface, _plane);
            const uint32_t o[3] = { 0, 0, 0 }, sz[3] = { (uint32_t)self.width, (uint32_t)self.height, 1 };
            char why[256];
            if (base && !nvg_texture_replace(_ydev.core, self.core, 0, 0, o, sz, base, bpr, 0, why, sizeof why)) {
                _seed = IOSurfaceGetSeed(_surface); _synced = YES;
            } else {
                NVGMTLLog("IOSurface %u 4:2:2 samples: %s", IOSurfaceGetID(_surface), base ? why : "no base address");
            }
            IOSurfaceUnlock(_surface, kIOSurfaceLockReadOnly, NULL);
        }
    }
    atomic_store(&_owner, (pthread_t)NULL);
    os_unfair_lock_unlock(&_lock);
}
- (void)destroyCore { nvg_present_cpu_source_remove(_ydev.core, _src); _src = NULL; [super destroyCore]; }
- (void)dealloc { [self destroyCore]; if (_surface) CFRelease(_surface); }
@end

/* A buffer over an IOSurface (-newBufferWithIOSurface:, SkyLight's PolyDeviceBlitBuffer::EnsureBuffer): an NVGMTLBuffer
 * on the plane's video memory, imported by the same grant as the textures, with the same holds. NVGMTLBuffer's dealloc
 * destroys the nvg_buffer; this one first takes it out of presentation's list and frees the import after the GPU. */
@interface NVGMTLSurfaceBuffer : NVGMTLBuffer
- (instancetype)initWithDevice:(NVGMTLDevice *)device surface:(struct nvg_surface_texture *)st iosurface:(IOSurfaceRef)surface;
@end
@implementation NVGMTLSurfaceBuffer {
    NVGMTLDevice *_dev;
    struct nvg_surface_texture *_st;
    IOSurfaceRef _surface;
}
- (instancetype)initWithDevice:(NVGMTLDevice *)device surface:(struct nvg_surface_texture *)st iosurface:(IOSurfaceRef)surface
{
    /* NVGMTLBuffer destroys the buffer when its init fails: the import goes with it */
    if (!(self = [super initWithDevice:device buffer:st->buf options:MTLResourceStorageModeShared])) {
        nvg_present_buffer_forget(device.core, st);
        return nil;
    }
    _dev = device; _st = st; _surface = (IOSurfaceRef)CFRetain(surface);
    return self;
}
/* out of the commit hook's list while the surface (its seed) is still alive; NVGMTLBuffer's dealloc then destroys it */
- (void)dealloc { nvg_present_buffer_forget(_dev.core, _st); _st = NULL; if (_surface) CFRelease(_surface); }
@end
/* A texture over a buffer whose rows the driver cannot alias (row pitch other than its 128 B, or an offset its image memory
 * cannot take): a private image kept in step with the buffer by GPU copies at each command buffer that uses it
 * (nvg_present_buffer_view_create). K1 0648: 159 such refusals in WindowServer (pitch 32/64/192/1984, offset 1968), which
 * the reference driver's driver aliases. CPU access goes to the buffer's bytes, as Metal's alias does. */
@interface NVGMTLBufferViewTexture : NVGMTLTexture
@end
@implementation NVGMTLBufferViewTexture {
    NVGMTLDevice *_vdev;
    struct nvg_buffer_view *_v;
    uint8_t *_bytes;                 /* the buffer's contents at the texture's offset (NULL: a Private buffer) */
    NSUInteger _bpr, _bpe;
}
- (instancetype)initWithDevice:(NVGMTLDevice *)device view:(struct nvg_buffer_view *)v descriptor:(MTLTextureDescriptor *)d
                         bytes:(uint8_t *)bytes bytesPerRow:(NSUInteger)bpr texel:(NSUInteger)bpe
{
    if (!(self = [super initWithDevice:device texture:nvg_present_buffer_view_texture(v) descriptor:d])) return nil;
    _vdev = device; _v = v; _bytes = bytes; _bpr = bpr; _bpe = bpe;
    return self;
}
- (void)destroyCore { nvg_present_buffer_view_destroy(_vdev.core, _v); _v = NULL; }
- (void)dealloc { [self destroyCore]; }
static BOOL view_region(MTLRegion r, NSUInteger level, NSUInteger slice, id<MTLTexture> t)
{
    return !level && !slice && r.origin.z == 0 && r.size.depth == 1 && r.origin.x + r.size.width <= t.width &&
           r.origin.y + r.size.height <= t.height;
}
- (void)replaceRegion:(MTLRegion)region mipmapLevel:(NSUInteger)level slice:(NSUInteger)slice withBytes:(const void *)bytes
          bytesPerRow:(NSUInteger)bpr bytesPerImage:(NSUInteger)bpi
{
    if (!_bytes || !view_region(region, level, slice, self)) {
        [super replaceRegion:region mipmapLevel:level slice:slice withBytes:bytes bytesPerRow:bpr bytesPerImage:bpi]; return;
    }
    for (NSUInteger y = 0; y < region.size.height; y++)
        memcpy(_bytes + (region.origin.y + y) * _bpr + region.origin.x * _bpe, (const uint8_t *)bytes + y * bpr, region.size.width * _bpe);
}
- (void)getBytes:(void *)bytes bytesPerRow:(NSUInteger)bpr bytesPerImage:(NSUInteger)bpi fromRegion:(MTLRegion)region
     mipmapLevel:(NSUInteger)level slice:(NSUInteger)slice
{
    if (!_bytes || !view_region(region, level, slice, self)) {
        [super getBytes:bytes bytesPerRow:bpr bytesPerImage:bpi fromRegion:region mipmapLevel:level slice:slice]; return;
    }
    for (NSUInteger y = 0; y < region.size.height; y++)
        memcpy((uint8_t *)bytes + y * bpr, _bytes + (region.origin.y + y) * _bpr + region.origin.x * _bpe, region.size.width * _bpe);
}
@end
int nvg_present_format(uint32_t mtl, uint32_t *vk, uint32_t *bytes, uint32_t *block_w, uint32_t *block_h, const char **name);
id<MTLTexture> NVGMTLBufferView(id<MTLBuffer> buffer, struct nvg_buffer *core, MTLTextureDescriptor *d,
                                const struct nvg_texture_desc *td, NSUInteger offset, NSUInteger bpr, const char *refusal)
{
    static int off = -1;   /* NVG_BUFFER_VIEW=0 (env.txt): no copy route, the texture is refused as before 8f3cd55 */
    if (off < 0) { const char *e = getenv("NVG_BUFFER_VIEW"); off = e && e[0] == '0'; }
    if (off) return nil;
    NVGMTLDevice *device = (NVGMTLDevice *)buffer.device;
    char why[320];
    if (attach(device, why, sizeof why)) { NVGMTLLog("buffer texture copy route: %s", why); return nil; }
    uint32_t vk = 0, bpe = 0, bw = 0, bh = 0; const char *name = NULL;
    if (nvg_present_format(td->pixel_format, &vk, &bpe, &bw, &bh, &name) || !bpe) return nil;
    struct nvg_buffer_view *v = NULL;
    if (offset > UINT64_MAX || bpr > UINT32_MAX ||
        nvg_present_buffer_view_create(device.core, td, core, offset, (uint32_t)bpr, &v, why, sizeof why) || !v) {
        NVGMTLLog("buffer texture (format %lu, %lux%lu, offset %lu, bytesPerRow %lu): no alias (%s) and no copy route: %s",
                  (unsigned long)d.pixelFormat, (unsigned long)d.width, (unsigned long)d.height, (unsigned long)offset,
                  (unsigned long)bpr, refusal, why);
        return nil;
    }
    uint8_t *bytes = buffer.contents ? (uint8_t *)buffer.contents + offset : NULL;
    NVGMTLBufferViewTexture *t = [[NVGMTLBufferViewTexture alloc] initWithDevice:device view:v descriptor:d bytes:bytes
                                                                       bytesPerRow:bpr texel:bpe];
    if (!t) { nvg_present_buffer_view_destroy(device.core, v); return nil; }
    static _Atomic int said;
    if (!atomic_fetch_add(&said, 1))
        NVGMTLLog("buffer texture by the copy route (first: format %lu, %lux%lu, offset %lu, bytesPerRow %lu; alias refused: %s)",
                  (unsigned long)d.pixelFormat, (unsigned long)d.width, (unsigned long)d.height, (unsigned long)offset,
                  (unsigned long)bpr, refusal);
    return t;
}

#endif

@implementation NVGMTLDevice (Present)
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor *)desc iosurface:(IOSurfaceRef)surface plane:(NSUInteger)plane
{
    if (!desc || !surface) { NVGMTLLog("newTextureWithDescriptor:iosurface:plane: without a descriptor or a surface"); return nil; }
#ifndef NVGMTL_HAVE_TEXTURES
    (void)plane;
    NVGMTLError(MTLCommandBufferErrorNotPermitted, @"IOSurface textures: the textures package is not in this build");
    return nil;
#else
    char why[320];
    if (attach(self, why, sizeof why)) { NVGMTLError(MTLCommandBufferErrorNotPermitted, @"IOSurface %u: %s", IOSurfaceGetID(surface), why); return nil; }
    if (!surface_geometry_fits(surface, plane) || desc.width > UINT32_MAX || desc.height > UINT32_MAX ||
        desc.depth > UINT32_MAX || desc.mipmapLevelCount > UINT32_MAX || desc.arrayLength > UINT32_MAX ||
        desc.sampleCount > UINT32_MAX || desc.pixelFormat > UINT32_MAX || desc.usage > UINT32_MAX ||
        desc.textureType > UINT32_MAX || desc.storageMode > UINT32_MAX) {
        NVGMTLLog("IOSurface texture: geometry or plane not representable"); return nil;
    }
    const struct nvg_texture_desc d = tex_desc(desc);
    {   /* which usage CoreAnimation and WindowServer ask for (0 = MTLTextureUsageUnknown, any use): once per value */
        static _Atomic uint32_t seen;   /* bit per usage value below 32 */
        const uint32_t bit = d.usage < 32 ? 1u << d.usage : 0;
        if (!bit || !(atomic_fetch_or(&seen, bit) & bit))
            NVGMTLLog("IOSurface texture usage 0x%x (%s), pixel format %u, %ux%u, storage %u", d.usage,
                      d.usage ? "as asked" : "Unknown: any use", d.pixel_format, d.width, d.height, d.storage);
    }
    if (d.pixel_format == MTLPixelFormatGBGR422 || d.pixel_format == MTLPixelFormatBGRG422) {
        /* packed 4:2:2: no alias of the plane (the driver has no such format); samples made by the CPU at each use */
        if (desc.textureType != MTLTextureType2D || plane >= (IOSurfaceGetPlaneCount(surface) ? IOSurfaceGetPlaneCount(surface) : 1) ||
            IOSurfaceGetWidthOfPlane(surface, plane) < desc.width || IOSurfaceGetHeightOfPlane(surface, plane) < desc.height ||
            IOSurfaceGetBytesPerRowOfPlane(surface, plane) < (desc.width + 1) / 2 * 4) {
            NVGMTLError(MTLCommandBufferErrorNotPermitted, @"IOSurface %u plane %lu as 4:2:2: the plane is smaller than %lux%lu",
                        IOSurfaceGetID(surface), (unsigned long)plane, (unsigned long)desc.width, (unsigned long)desc.height);
            return nil;
        }
        struct nvg_texture_desc yd = d;
        yd.storage = NVG_STORAGE_SHARED; yd.usage = NVG_TEX_USAGE_READ;
        struct nvg_texture *yt = NULL;
        if (nvg_texture_create(self.core, &yd, &yt, why, sizeof why) || !yt) {
            NVGMTLError(MTLCommandBufferErrorNotPermitted, @"IOSurface %u plane %lu as 4:2:2: %s", IOSurfaceGetID(surface), (unsigned long)plane, why);
            return nil;
        }
        static _Atomic int said;
        if (!atomic_fetch_add(&said, 1))
            NVGMTLLog("IOSurface %u plane %lu: 4:2:2 texture %ux%u, samples made by the CPU at each use", IOSurfaceGetID(surface),
                      (unsigned long)plane, d.width, d.height);
        return [[NVGMTLY422SurfaceTexture alloc] initWithDevice:self texture:yt descriptor:desc iosurface:surface plane:plane];
    }
    const struct nvg_surface_plane p = surface_plane(surface, plane);
    struct nvg_surface_texture *st = NULL;
    int r = nvg_present_texture_create(self.core, &d, &p, &st, why, sizeof why);
    if (r || !st) { NVGMTLError(MTLCommandBufferErrorNotPermitted, @"IOSurface %u plane %lu: %s", p.surface, (unsigned long)plane, why); return nil; }
    NVGMTLSurfaceTexture *t = [[NVGMTLSurfaceTexture alloc] initWithDevice:self surface:st descriptor:desc iosurface:surface plane:plane];
    if (!t) nvg_present_texture_destroy(self.core, st);
    return t;
#endif
}
/* SkyLight's PolyDeviceBlitBuffer::EnsureBuffer (F4): a Shared buffer of the surface's bytes_per_row x height bytes,
 * contents at IOSurfaceGetBaseAddress (the CPU sees the GPU's writes after an IOSurface lock, as in Metal) */
- (id<MTLBuffer>)newBufferWithIOSurface:(IOSurfaceRef)surface
{
    if (!surface) { NVGMTLLog("newBufferWithIOSurface: without a surface"); return nil; }
#ifndef NVGMTL_HAVE_TEXTURES
    NVGMTLError(MTLCommandBufferErrorNotPermitted, @"IOSurface buffers: the textures package is not in this build");
    return nil;
#else
    char why[320];
    if (attach(self, why, sizeof why)) { NVGMTLError(MTLCommandBufferErrorNotPermitted, @"IOSurface %u: %s", IOSurfaceGetID(surface), why); return nil; }
    if (!surface_geometry_fits(surface, 0)) { NVGMTLLog("IOSurface buffer: geometry not representable"); return nil; }
    const struct nvg_surface_plane p = surface_plane(surface, 0);
    struct nvg_surface_texture *st = NULL;
    const int r = nvg_present_buffer_create(self.core, &p, IOSurfaceGetBaseAddress(surface), &st, why, sizeof why);
    if (r || !st) {
        NVGMTLError(MTLCommandBufferErrorNotPermitted, @"newBufferWithIOSurface: IOSurface %u (%u planes, %u bytes a row x %u, alloc %llu): %s",
                    p.surface, p.planes, p.bytes_per_row, p.height, (unsigned long long)p.alloc, why);
        return nil;
    }
    return [[NVGMTLSurfaceBuffer alloc] initWithDevice:self surface:st iosurface:surface];
#endif
}
@end

/* C-114: nvg-core runs command buffer handlers where it submits and watches the device's work, and a -present may do GPU
 * work of its own and wait for it (Metal's HUD draws its overlay then): presents go out on their own serial queue, in
 * the order their command buffers reached it */
static dispatch_queue_t present_queue(void)
{
    static dispatch_queue_t q;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        q = dispatch_queue_create("NVGMetal.present", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL,
                                                                                             QOS_CLASS_USER_INTERACTIVE, 0));
    });
    return q;
}
/* NVG_CB_TRACE=1 (D5b, nvg_queue.c): the present as it runs on the present queue, timed from when it was released
 * (the scheduled handler, or the P3 copy) and from the previous present of the process */
static _Atomic uint64_t last_present_ns;
static void (^present_traced(void (^present)(void)))(void)
{
    if (!nvg_trace_on()) return present;
    const uint64_t released = nvg_host_ns();
    return ^{
        const uint64_t now = nvg_host_ns(), prev = atomic_exchange(&last_present_ns, now);
        nvg_trace_event(NVG_TRACE_PRESENT_DELAY, now - released);
        if (prev && now > prev) nvg_trace_event(NVG_TRACE_PRESENT_GAP, now - prev);
        present();
    };
}
#ifdef NVGMTL_HAVE_TEXTURES
/* A drawable whose texture is a route P3 image is shown only when its pixels are in the surface's pages (the copy after
 * the GPU, nvg_present_after_out); every other drawable on the scheduled handler, as Metal does. The completed handler
 * is the net for a command buffer whose hook failed: the drawable is never left unpresented. */
@interface NVGMTLDeferredPresent : NSObject { @public _Atomic int done; void (^present)(void); }
- (void)fire;
@end
@implementation NVGMTLDeferredPresent
- (void)fire { if (!atomic_exchange(&done, 1)) dispatch_async(present_queue(), present_traced(present)); }
@end
static void deferred_fire(void *ctx) { [(__bridge NVGMTLDeferredPresent *)ctx fire]; }
#endif

#ifdef NVGMTL_HAVE_TEXTURES
/* Volcado del drawable al presentar (diagnóstico de tools/pixeles: separa "la app dibujó mal" de "la composición lo
 * estropeó"). Inerte salvo petición: con el fichero nvgmetal-dump-request en /tmp (o en el TMPDIR del proceso, para
 * apps con sandbox) se mira cada 250 ms; entonces, como mucho cada 2 s por proceso y en 8 ficheros rotatorios, los
 * píxeles del drawable presentado van a nvgmetal-frame-<pid>-<k>.nvgf en ese mismo sitio: "NVGF", ancho, alto, 0
 * (uint32 LE) y filas RGBA8. Se lee al completarse el command buffer, fuera del hilo de los handlers; el drawable ya se
 * ha presentado, así que es ese cuadro salvo que la app lo reutilice en menos de lo que tarda la lectura. Solo
 * formatos de 4 bytes BGRA8/RGBA8 (otros se anotan una vez). */
static const char *dump_dir(void)
{
    static char tmp[600];
    if (!access("/tmp/nvgmetal-dump-request", F_OK)) return "/tmp";
    const char *t = getenv("TMPDIR");
    if (!t || !*t) return NULL;
    snprintf(tmp, sizeof tmp, "%s/nvgmetal-dump-request", t);
    if (access(tmp, F_OK)) return NULL;
    snprintf(tmp, sizeof tmp, "%s", t);
    return tmp;
}
static const char *dump_wanted(void)
{
    static _Atomic uint64_t next; static const char *_Atomic dir;
    const uint64_t now = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
    if (now >= atomic_load(&next)) { atomic_store(&next, now + 250000000ull); atomic_store(&dir, dump_dir()); }
    return atomic_load(&dir);
}
static void dump_drawable(id<MTLTexture> t, const char *dir)
{
    static _Atomic unsigned seq; static _Atomic int said;
    const MTLPixelFormat f = t.pixelFormat;
    const int bgra = f == MTLPixelFormatBGRA8Unorm || f == MTLPixelFormatBGRA8Unorm_sRGB;
    const int rgba = f == MTLPixelFormatRGBA8Unorm || f == MTLPixelFormatRGBA8Unorm_sRGB;
    if (!bgra && !rgba) { if (!atomic_exchange(&said, 1)) NVGMTLLog("frame dump: drawable format %lu not dumped (4-byte BGRA8/RGBA8 only)", (unsigned long)f); return; }
    const NSUInteger w = t.width, h = t.height;
    if (w < 64 || h < 64 || w > 16384 || h > 16384) return;
    const size_t row = (size_t)w * 4;
    uint32_t *px = malloc(row * h + 16);
    if (!px) return;
    px[0] = 0x4647564e; px[1] = (uint32_t)w; px[2] = (uint32_t)h; px[3] = 0;   /* "NVGF" */
    uint8_t *b = (uint8_t *)(px + 4);
    [t getBytes:b bytesPerRow:row fromRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0];
    if (bgra) for (size_t i = 0; i < (size_t)w * h; i++) { uint8_t c = b[i * 4]; b[i * 4] = b[i * 4 + 2]; b[i * 4 + 2] = c; }
    char dst[700], tmp[720];
    snprintf(dst, sizeof dst, "%s/nvgmetal-frame-%d-%u.nvgf", dir, (int)getpid(), atomic_fetch_add(&seq, 1) % 8);
    snprintf(tmp, sizeof tmp, "%s.tmp", dst);
    FILE *o = fopen(tmp, "wb");
    int ok = o && fwrite(px, 1, row * h + 16, o) == row * h + 16;
    if (o) ok = !fclose(o) && ok;
    if (!ok || rename(tmp, dst)) { unlink(tmp); if (!atomic_exchange(&said, 1)) NVGMTLLog("frame dump: cannot write %s (errno %d)", dst, errno); }
    free(px);
}
static void dump_after(NVGMTLCommandBuffer *cb, id tex)
{
    static _Atomic uint64_t last;
    const char *dir = dump_wanted();
    if (!dir || ![tex conformsToProtocol:@protocol(MTLTexture)]) return;
    const uint64_t now = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW), l = atomic_load(&last);
    if (l && now - l < 2000000000ull) return;
    if (!atomic_compare_exchange_strong(&last, &(uint64_t){ l }, now)) return;
    char *d = strdup(dir);
    [cb addCompletedHandler:^(id<MTLCommandBuffer> c) {
        (void)c;
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{ dump_drawable(tex, d); free(d); });
    }];
}

/* Volcado por pases (NVG_PASS_DUMP=<dir>; diagnóstico de nms25, el tramado de No Man's Sky): separa en qué pase de un
 * cuadro aparece un patrón. Inerte sin la variable; con ella, inerte hasta que exista <dir>/request (se mira cada 250 ms
 * y se borra al verlo). Entonces, desde ese momento y hasta el siguiente present, cada render o compute encoder que se
 * abre anota sus attachments de color y las texturas con ShaderWrite que se le enlazan (y los nombres de sus pipelines);
 * al completarse su command buffer, cada textura 2D de una muestra va a <dir>/p<pid>-<orden>-<k>.nvgp ("NVGP", ancho,
 * alto, MTLPixelFormat, bytes por bloque, bytes por fila; uint32 LE; luego las filas tal como getBytes las da) y una
 * línea a <dir>/passes-<pid>.txt con el orden, el tipo, la etiqueta, los pipelines y, por textura, formato, tamaño,
 * tipo, almacenamiento, uso y si es vista, sobre búfer, IOSurface o de heap. Como mucho 128 pases y 1 GiB por petición. */
@interface NVGMTLPassRec : NSObject
@property (nonatomic) NSMutableArray *textures, *names;
@property (nonatomic) NSMutableArray *binds;          /* NVGMTLPassBind, one per distinct stage/index/buffer/offset */
@property (nonatomic) NSMutableDictionary *current;   /* "v1" -> the buffer last set there (set*BufferOffset keeps it) */
@property (nonatomic) NSMutableSet *seen;
@property (nonatomic) NSUInteger nbinds;              /* every set*Buffer/Offset/Bytes, also those not listed */
@end
@implementation NVGMTLPassRec
@end
/* one buffer binding of a recorded pass: a buffer at an offset, or setBytes (bytes copied when set: their hash then) */
@interface NVGMTLPassBind : NSObject {
@public
    char stage;
    NSUInteger index, offset, len;
    id<MTLBuffer> buffer;
    uint64_t hbytes;
}
@end
@implementation NVGMTLPassBind
@end
/* what the app declared with useResource/useHeap while a recorded encoder was open (argument-buffer reads): kept on the
 * command buffer, taken by the encoder's end */
@interface NVGMTLPassUses : NSObject
@property (nonatomic) NSUInteger resources, heaps;
@property (nonatomic) NSMapTable *usage;   /* texture -> MTLResourceUsage | 0x100 */
@property (nonatomic) NSMutableArray *list; /* what was declared, in order, as the pass line names it */
@end
@implementation NVGMTLPassUses
@end
static const void *uses_key = &uses_key;
static const char *pass_dir(void)
{
    static const char *d; static dispatch_once_t once;
    dispatch_once(&once, ^{ const char *e = getenv("NVG_PASS_DUMP"); d = e && *e ? strdup(e) : NULL; });
    return d;
}
static _Atomic int pass_state;          /* 0 waiting for a request, 2 asked (waits for a present: a whole frame), 1 recording until the next present */
static _Atomic unsigned pass_seq;       /* never reset: a second request goes on numbering, no file is overwritten */
static _Atomic unsigned pass_base;      /* pass_seq when the current request started */
static _Atomic uint64_t pass_bytes;
/* the buffers the recorded frame bound or declared (useResource), by GPU address: an address an argument buffer holds is
 * named by the buffer it falls in */
static os_unfair_lock known_lk = OS_UNFAIR_LOCK_INIT;
static NSHashTable *pass_known_set;
static struct known_range { uint64_t lo, hi; } *known_sorted;
static size_t known_n;
static int known_dirty;
static void pass_known_reset(void)
{
    os_unfair_lock_lock(&known_lk);
    pass_known_set = [NSHashTable weakObjectsHashTable];
    known_dirty = 1;
    os_unfair_lock_unlock(&known_lk);
}
static void pass_known_add(id<MTLBuffer> b)
{
    if (!b) return;
    os_unfair_lock_lock(&known_lk);
    if (!pass_known_set) pass_known_set = [NSHashTable weakObjectsHashTable];
    if (![pass_known_set containsObject:b]) { [pass_known_set addObject:b]; known_dirty = 1; }
    os_unfair_lock_unlock(&known_lk);
}
static int known_cmp(const void *a, const void *b)
{
    const uint64_t x = ((const struct known_range *)a)->lo, y = ((const struct known_range *)b)->lo;
    return x < y ? -1 : x > y;
}
/* the start of the known buffer v falls in (0: none); known_lk held */
static uint64_t known_find(uint64_t v)
{
    if (known_dirty) {
        free(known_sorted); known_sorted = NULL; known_n = 0;
        const NSUInteger n = pass_known_set.count;
        known_sorted = n ? calloc(n, sizeof *known_sorted) : NULL;
        for (id<MTLBuffer> b in pass_known_set) {
            const uint64_t a = b.gpuAddress;
            if (known_sorted && a && known_n < n) known_sorted[known_n++] = (struct known_range){ a, a + b.length };
        }
        qsort(known_sorted, known_n, sizeof *known_sorted, known_cmp);
        known_dirty = 0;
    }
    size_t lo = 0, hi = known_n;
    while (lo < hi) { const size_t m = (lo + hi) / 2; if (known_sorted[m].lo <= v) lo = m + 1; else hi = m; }
    return lo && v < known_sorted[lo - 1].hi ? known_sorted[lo - 1].lo : 0;
}
static uint64_t pass_fnv(const void *p, size_t n)
{
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t *)p)[i]) * 1099511628211ull;
    return h;
}
/* the bytes of a buffer the CPU sees from off (the first 2 KiB), or NULL: Private and memoryless have none */
static const uint8_t *pass_window(id<MTLBuffer> b, NSUInteger off, size_t *n)
{
    *n = 0;
    if (!b || b.storageMode == MTLStorageModePrivate || b.storageMode == MTLStorageModeMemoryless || off >= b.length) return NULL;
    const uint8_t *p = [(id)b isKindOfClass:[NVGMTLBuffer class]] ? (const uint8_t *)((NVGMTLBuffer *)b).core->contents : b.contents;
    if (!p) return NULL;
    *n = b.length - off < 2048 ? b.length - off : 2048;
    return p + off;
}
static uint64_t pass_touched(id<MTLBuffer> b) { return [(id)b respondsToSelector:@selector(nvgTouched)] ? [(NVGMTLBuffer *)b nvgTouched] : 0; }
static double pass_us(uint64_t a, uint64_t b)   /* b - a in microseconds, mach time */
{
    static mach_timebase_info_data_t tb; static dispatch_once_t once;
    dispatch_once(&once, ^{ mach_timebase_info(&tb); });
    return ((double)b - (double)a) * tb.numer / tb.denom / 1000.0;
}
static const void *pass_key = &pass_key;
static NVGMTLPassRec *pass_rec(id encoder)
{
    if (atomic_load_explicit(&pass_state, memory_order_relaxed) != 1 || !encoder) return nil;
    return objc_getAssociatedObject(encoder, pass_key);
}
static void pass_bind_add(NVGMTLPassRec *r, char stage, NSUInteger index, id<MTLBuffer> b, NSUInteger off, const void *bytes, NSUInteger len)
{
    r.nbinds++;
    NSString *key = bytes ? [NSString stringWithFormat:@"%c%lu bytes %lu %016llx", stage, (unsigned long)index, (unsigned long)len,
                             (unsigned long long)pass_fnv(bytes, len)]
                          : [NSString stringWithFormat:@"%c%lu %p %lu", stage, (unsigned long)index, (__bridge void *)b, (unsigned long)off];
    if ([r.seen containsObject:key] || r.binds.count >= 48) return;
    [r.seen addObject:key];
    NVGMTLPassBind *x = [NVGMTLPassBind new];
    x->stage = stage; x->index = index; x->offset = off; x->buffer = b; x->len = len;
    if (bytes) x->hbytes = pass_fnv(bytes, len);
    [r.binds addObject:x];
}
void NVGMTLPassDumpBuffer(id encoder, char stage, NSUInteger index, id<MTLBuffer> b, NSUInteger offset)
{
    NVGMTLPassRec *r = pass_rec(encoder);
    if (!r) return;
    NSString *k = [NSString stringWithFormat:@"%c%lu", stage, (unsigned long)index];
    if (b) r.current[k] = b; else [r.current removeObjectForKey:k];
    if (b) { pass_known_add(b); pass_bind_add(r, stage, index, b, offset, NULL, 0); } else r.nbinds++;
}
void NVGMTLPassDumpOffset(id encoder, char stage, NSUInteger index, NSUInteger offset)
{
    NVGMTLPassRec *r = pass_rec(encoder);
    if (!r) return;
    id<MTLBuffer> b = r.current[[NSString stringWithFormat:@"%c%lu", stage, (unsigned long)index]];
    if (b) pass_bind_add(r, stage, index, b, offset, NULL, 0); else r.nbinds++;
}
void NVGMTLPassDumpBytes(id encoder, char stage, NSUInteger index, const void *bytes, NSUInteger len)
{
    NVGMTLPassRec *r = pass_rec(encoder);
    if (!r) return;
    [r.current removeObjectForKey:[NSString stringWithFormat:@"%c%lu", stage, (unsigned long)index]];
    pass_bind_add(r, stage, index, nil, 0, bytes ?: "", bytes ? len : 0);
}
/* a binding at the pass's end, on the app's thread: buffer, storage, offset, hash of its first 2 KiB, when the CPU last
 * touched it and the known buffers its words point into. The completion adds the hash then (rewritten while in flight?) */
static NSString *pass_bind_head(NVGMTLPassBind *x, uint64_t now, uint64_t *hend)
{
    *hend = 0;
    if (!x->buffer)
        return [NSString stringWithFormat:@"%c%lu bytes len %lu h %016llx", x->stage, (unsigned long)x->index, (unsigned long)x->len,
                (unsigned long long)x->hbytes];
    id<MTLBuffer> b = x->buffer;
    NSMutableString *e = [NSMutableString stringWithFormat:@"%c%lu buf @%llx st%lu len %lu off 0x%lx", x->stage, (unsigned long)x->index,
                          (unsigned long long)b.gpuAddress, (unsigned long)b.storageMode, (unsigned long)b.length, (unsigned long)x->offset];
    size_t n;
    const uint8_t *p = pass_window(b, x->offset, &n);
    if (!p) { [e appendString:@" h -"]; return e; }
    *hend = pass_fnv(p, n);
    [e appendFormat:@" h %016llx", (unsigned long long)*hend];
    const uint64_t t = pass_touched(b);
    if (t) [e appendFormat:@" cpu %.0fus", pass_us(now, t)]; else [e appendString:@" cpu -"];
    NSMutableArray *ptr = [NSMutableArray new];
    os_unfair_lock_lock(&known_lk);
    for (size_t o = 0; o + 8 <= n && ptr.count < 8; o += 8) {
        uint64_t v;
        memcpy(&v, p + o, 8);
        if (v < 0x10000) continue;
        const uint64_t base = known_find(v);
        if (base) [ptr addObject:[NSString stringWithFormat:@"+0x%zx=@%llx+0x%llx", o, (unsigned long long)base, (unsigned long long)(v - base)]];
    }
    os_unfair_lock_unlock(&known_lk);
    if (ptr.count) [e appendFormat:@" ptr %@", [ptr componentsJoinedByString:@"/"]];
    return e;
}
uint64_t NVGMTLPassDumpNow(void) { return atomic_load_explicit(&pass_state, memory_order_relaxed) == 1 ? mach_absolute_time() : 0; }
BOOL NVGMTLPassDumpArmed(void)
{
    const char *d = pass_dir();
    if (!d) return NO;
    const int st = atomic_load(&pass_state);
    if (st == 1) return YES;
    if (st == 2) return NO;
    static _Atomic uint64_t next;
    const uint64_t now = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
    if (now < atomic_load(&next)) return NO;
    atomic_store(&next, now + 250000000ull);
    char r[700];
    snprintf(r, sizeof r, "%s/request", d);
    if (access(r, F_OK) || unlink(r)) return NO;
    atomic_store(&pass_state, 2);   /* a request mid-frame would record only its tail: start at the next present */
    NVGMTLLog("pass dump: asked; recording from the next present to the one after, into %s", d);
    return NO;
}
void NVGMTLPassDumpPresent(void)
{
    int one = 1, two = 2;
    if (atomic_compare_exchange_strong(&pass_state, &two, 1)) {
        atomic_store(&pass_base, atomic_load(&pass_seq)); atomic_store(&pass_bytes, 0);
        pass_known_reset();
        NVGMTLLog("pass dump: recording every pass of one frame");
        return;
    }
    if (atomic_compare_exchange_strong(&pass_state, &one, 0))
        NVGMTLLog("pass dump: stopped at a present after %u passes", atomic_load(&pass_seq) - atomic_load(&pass_base));
}
void NVGMTLPassDumpBegin(id encoder)
{
    if (!NVGMTLPassDumpArmed()) return;
    NVGMTLPassRec *r = [NVGMTLPassRec new];
    r.textures = [NSMutableArray new]; r.names = [NSMutableArray new];
    r.binds = [NSMutableArray new]; r.current = [NSMutableDictionary new]; r.seen = [NSMutableSet new];
    objc_setAssociatedObject(encoder, pass_key, r, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
void NVGMTLPassDumpBind(id encoder, id<MTLTexture> t, BOOL attachment)
{
    if (!t || !pass_dir()) return;
    NVGMTLPassRec *r = objc_getAssociatedObject(encoder, pass_key);
    if (!r || (!attachment && !(t.usage & MTLTextureUsageShaderWrite)) || [r.textures indexOfObjectIdenticalTo:t] != NSNotFound) return;
    if (r.textures.count < 16) [r.textures addObject:t];
}
void NVGMTLPassDumpName(id encoder, NSString *name)
{
    if (!name || !pass_dir()) return;
    NVGMTLPassRec *r = objc_getAssociatedObject(encoder, pass_key);
    if (r && r.names.count < 32 && ![r.names containsObject:name]) [r.names addObject:name];
}
/* the pass that last drew into a texture, by the texture (weak): a texture an encoder declares names its writer */
static NSMapTable *pass_writer(void)
{
    static NSMapTable *m; static dispatch_once_t once;
    dispatch_once(&once, ^{ m = [NSMapTable weakToStrongObjectsMapTable]; });
    return m;
}
static os_unfair_lock writer_lk = OS_UNFAIR_LOCK_INIT;
static NSString *pass_res_name(id r, NSUInteger usage)
{
    if (![r conformsToProtocol:@protocol(MTLTexture)]) {
        if (![r conformsToProtocol:@protocol(MTLBuffer)]) return [NSString stringWithFormat:@"%s u%lx", object_getClassName(r), (unsigned long)usage];
        id<MTLBuffer> b = r;
        return [NSString stringWithFormat:@"buf @%llx len %lu st%lu u%lx", (unsigned long long)b.gpuAddress, (unsigned long)b.length,
                (unsigned long)b.storageMode, (unsigned long)usage];
    }
    id<MTLTexture> t = r;
    os_unfair_lock_lock(&writer_lk);
    NSNumber *w = [pass_writer() objectForKey:t];
    os_unfair_lock_unlock(&writer_lk);
    return [NSString stringWithFormat:@"tex pf%lu %lux%lu st%lu u%lx%s from %@", (unsigned long)t.pixelFormat, (unsigned long)t.width,
            (unsigned long)t.height, (unsigned long)t.storageMode, (unsigned long)usage, t.parentTexture ? " view" : t.heap ? " heap" : "",
            w ?: (t.parentTexture ? [NSString stringWithFormat:@"parent pf%lu", (unsigned long)t.parentTexture.pixelFormat] : @"-")];
}
void NVGMTLPassDumpUse(id cb, id resource, NSUInteger usage, BOOL heap)
{
    if (!pass_dir() || atomic_load(&pass_state) != 1 || !cb) return;
    NVGMTLPassUses *u = objc_getAssociatedObject(cb, uses_key);
    if (!u) {
        u = [NVGMTLPassUses new];
        u.usage = [NSMapTable strongToStrongObjectsMapTable];
        objc_setAssociatedObject(cb, uses_key, u, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    if (heap) { u.heaps++; return; }
    u.resources++;
    if (!u.list) u.list = [NSMutableArray new];
    if (u.list.count < 32) [u.list addObject:pass_res_name(resource, usage)];
    if ([resource conformsToProtocol:@protocol(MTLBuffer)]) pass_known_add(resource);
    if ([resource conformsToProtocol:@protocol(MTLTexture)]) {
        NSNumber *was = [u.usage objectForKey:resource];
        [u.usage setObject:@((was ? was.unsignedIntegerValue : 0) | usage | 0x100) forKey:resource];
    }
}
BOOL NVGMTLPassDumpRecording(id encoder)
{
    return pass_dir() && objc_getAssociatedObject(encoder, pass_key) != nil;
}
/* a function as the pass list names it: its name and a 64-bit FNV-1a of its AIR and constants (No Man's Sky names every
 * function stageMain). With NVG_PASS_DUMP_AIR=1 its AIR goes once to <dir>/air-<hash>.air (and the constants to .fc),
 * for llvm-dis on the machine that recorded it. */
NSString *NVGMTLPassDumpFunction(id<MTLFunction> f)
{
    if (!f) return @"-";
    if (![(id)f isKindOfClass:[NVGMTLFunction class]]) return f.name ?: @"?";
    NSData *air = ((NVGMTLFunction *)f).air;
    NSString *fc = ((NVGMTLFunction *)f).fcArgument;
    uint64_t h = 1469598103934665603ull;
    const uint8_t *b = air.bytes;
    for (NSUInteger i = 0; i < air.length; i++) h = (h ^ b[i]) * 1099511628211ull;
    for (const char *c = fc.UTF8String; c && *c; c++) h = (h ^ (uint8_t)*c) * 1099511628211ull;
    static int want = -1;
    if (want < 0) { const char *e = getenv("NVG_PASS_DUMP_AIR"); want = e && !strcmp(e, "1"); }
    const char *dir = pass_dir();
    if (want && dir && air.length) {
        char path[760];
        snprintf(path, sizeof path, "%s/air-%016llx.air", dir, (unsigned long long)h);
        if (access(path, F_OK)) {
            [air writeToFile:@(path) atomically:YES];
            if (fc.length) {
                snprintf(path, sizeof path, "%s/air-%016llx.fc", dir, (unsigned long long)h);
                [fc writeToFile:@(path) atomically:YES encoding:NSUTF8StringEncoding error:NULL];
            }
        }
    }
    return [NSString stringWithFormat:@"%@#%016llx", f.name ?: @"?", (unsigned long long)h];
}
/* the depth of a depth-stencil texture is copied alone, 4 bytes a texel (MTLBlitOptionDepthFromDepthStencil) */
static BOOL pass_ds(MTLPixelFormat pf) { return pf == MTLPixelFormatDepth32Float_Stencil8 || pf == MTLPixelFormatDepth24Unorm_Stencil8; }
/* the bytes a dumped texture takes in its file (0: not dumped) */
static size_t pass_size(id<MTLTexture> t)
{
    struct nvg_texfmt f;
    if (nvg_texfmt_get((uint32_t)t.pixelFormat, &f) || f.block_w != 1 || f.block_h != 1 || !f.bytes_per_block || t.sampleCount != 1 ||
        (t.textureType != MTLTextureType2D && t.textureType != MTLTextureType2DArray) || t.storageMode == MTLStorageModeMemoryless) return 0;
    return (size_t)t.width * (pass_ds(t.pixelFormat) ? 4 : f.bytes_per_block) * t.height;
}
/* the pass's targets as the pass left them: a blit in the app's command buffer right after the pass, into Shared buffers.
 * Read after the command buffer completes, a target shows what later passes (of this frame or the next) wrote into it. */
static NSArray *pass_snapshot(NVGMTLCommandBuffer *cb, NSArray *tex)
{
    NSMutableArray *snap = [NSMutableArray arrayWithCapacity:tex.count];
    id<MTLBlitCommandEncoder> e = nil;
    for (id<MTLTexture> t in tex) {
        const size_t bn = pass_size(t);
        id<MTLBuffer> b = nil;
        if (bn && atomic_fetch_add(&pass_bytes, bn) + bn <= (1ull << 30)) {
            b = [t.device newBufferWithLength:bn options:MTLResourceStorageModeShared];
            if (b && !e) e = [cb blitCommandEncoder];
            if (b && e)
                [e copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(t.width, t.height, 1)
                          toBuffer:b destinationOffset:0 destinationBytesPerRow:bn / t.height destinationBytesPerImage:bn
                           options:pass_ds(t.pixelFormat) ? MTLBlitOptionDepthFromDepthStencil : MTLBlitOptionNone];
            else b = nil;
        }
        [snap addObject:b ?: (id)[NSNull null]];
    }
    [e endEncoding];
    return snap;
}
static void pass_write(id<MTLTexture> t, id<MTLCommandQueue> q, const char *dir, unsigned idx, unsigned k, NSMutableString *line, NSUInteger use,
                       id<MTLBuffer> snap)
{
    struct nvg_texfmt f;
    const MTLPixelFormat pf = t.pixelFormat;
    const int known = !nvg_texfmt_get((uint32_t)pf, &f);
    [line appendFormat:@" | t%u %s(%lu) %lux%lu type %lu storage %lu usage %lx%s%s%s%s", k, known ? f.name : "?", (unsigned long)pf,
     (unsigned long)t.width, (unsigned long)t.height, (unsigned long)t.textureType, (unsigned long)t.storageMode, (unsigned long)t.usage,
     t.parentTexture ? " view" : "", t.buffer ? " on-buffer" : "", t.iosurface ? " iosurface" : "", t.heap ? " heap" : ""];
    [line appendFormat:@" use=%s", use ? [NSString stringWithFormat:@"%lx", (unsigned long)(use & 0xff)].UTF8String : "-"];
    if (t.label) [line appendFormat:@" \"%@\"", t.label];
    if (!known || f.block_w != 1 || f.block_h != 1 || !f.bytes_per_block || t.sampleCount != 1 ||
        (t.textureType != MTLTextureType2D && t.textureType != MTLTextureType2DArray)) { [line appendString:@" (not dumped)"]; return; }
    const NSUInteger w = t.width, h = t.height;
    const size_t row = (size_t)w * f.bytes_per_block, n = row * h;
    if (!snap && atomic_fetch_add(&pass_bytes, n) + n > (1ull << 30)) { [line appendString:@" (over 1 GiB)"]; return; }
    uint32_t *px = malloc(n + 24);
    if (!px) return;
    px[0] = 0x5047564e; px[1] = (uint32_t)w; px[2] = (uint32_t)h; px[3] = (uint32_t)pf; px[4] = f.bytes_per_block; px[5] = (uint32_t)row;
    /* Metal reads a Private texture's bytes only through the GPU: a blit to a Shared buffer on the app's queue, behind what
     * it submitted since (getBytes on Private is refused and would leave the file uninitialised) */
    /* a depth-stencil texture is copied one aspect at a time: its depth, 4 bytes a texel (MTLBlitOptionDepthFromDepthStencil) */
    const BOOL ds = pf == MTLPixelFormatDepth32Float_Stencil8 || pf == MTLPixelFormatDepth24Unorm_Stencil8;
    const size_t brow = ds ? (size_t)w * 4 : row, bn = brow * h;
    if (ds) px[4] = 4, px[5] = (uint32_t)brow;
    if (snap) {
        memcpy(px + 6, snap.contents, bn);
        [line appendString:ds ? @" snap depth" : @" snap"];
    } else if (ds || t.storageMode == MTLStorageModePrivate || t.storageMode == MTLStorageModeMemoryless) {
        id<MTLBuffer> b = q ? [t.device newBufferWithLength:bn options:MTLResourceStorageModeShared] : nil;
        id<MTLCommandBuffer> c = b ? [q commandBuffer] : nil;
        id<MTLBlitCommandEncoder> e = [c blitCommandEncoder];
        if (!e) { free(px); [line appendString:@" (no blit for a Private texture)"]; return; }
        [e copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(w, h, 1)
                  toBuffer:b destinationOffset:0 destinationBytesPerRow:brow destinationBytesPerImage:bn
                   options:ds ? MTLBlitOptionDepthFromDepthStencil : MTLBlitOptionNone];
        [e endEncoding];
        [c commit];
        [c waitUntilCompleted];
        if (c.status != MTLCommandBufferStatusCompleted) {
            free(px);
            [line appendFormat:@" (blit failed: %@)", c.error.localizedDescription ?: @"?"];
            return;
        }
        memcpy(px + 6, b.contents, bn);
        [line appendString:ds ? @" blit depth" : @" blit"];
    } else
        [t getBytes:px + 6 bytesPerRow:row fromRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0];
    char dst[700];
    snprintf(dst, sizeof dst, "%s/p%d-%03u-%u.nvgp", dir, (int)getpid(), idx, k);
    FILE *o = fopen(dst, "wb");
    const size_t out = (ds ? bn : n) + 24;
    const int ok = o && fwrite(px, 1, out, o) == out;
    if (o) fclose(o);
    free(px);
    [line appendFormat:@" -> %s", ok ? strrchr(dst, '/') + 1 : "(write failed)"];
}
void NVGMTLPassDumpEnd(NVGMTLCommandBuffer *cb, id encoder, const char *kind)
{
    const char *dir = pass_dir();
    if (!dir) return;
    NVGMTLPassRec *r = objc_getAssociatedObject(encoder, pass_key);
    if (!r) return;
    objc_setAssociatedObject(encoder, pass_key, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    const unsigned idx = atomic_fetch_add(&pass_seq, 1);
    if (idx - atomic_load(&pass_base) >= 128) return;
    NSArray *tex = [r.textures copy];
    NVGMTLPassUses *uses = objc_getAssociatedObject(cb, uses_key);
    objc_setAssociatedObject(cb, uses_key, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    NSMutableArray *use = [NSMutableArray arrayWithCapacity:tex.count];
    for (id<MTLTexture> t in tex) [use addObject:@(uses ? [[uses.usage objectForKey:t] unsignedIntegerValue] : 0)];
    NSString *head = [NSString stringWithFormat:@"%03u %s \"%@\" cb \"%@\" %@", idx, kind, [encoder label] ?: @"", cb.label ?: @"",
                      [r.names componentsJoinedByString:@" ; "]];
    head = [head stringByAppendingFormat:@" | useResource %lu useHeap %lu", (unsigned long)uses.resources, (unsigned long)uses.heaps];
    if (uses.list.count) head = [head stringByAppendingFormat:@" [%@]", [uses.list componentsJoinedByString:@", "]];
    os_unfair_lock_lock(&writer_lk);
    for (id<MTLTexture> t in tex) [pass_writer() setObject:@(idx) forKey:t];
    os_unfair_lock_unlock(&writer_lk);
    NSArray *snap = pass_snapshot(cb, tex);
    const uint64_t now = mach_absolute_time();
    NSArray *binds = [r.binds copy];
    NSMutableArray *bhead = [NSMutableArray arrayWithCapacity:binds.count];
    uint64_t *hend = calloc(binds.count + 1, sizeof *hend);
    NSUInteger bi = 0;
    for (NVGMTLPassBind *x in binds) { [bhead addObject:pass_bind_head(x, now, hend ? &hend[bi] : &(uint64_t){0})]; bi++; }
    const NSUInteger nbinds = r.nbinds;
    static dispatch_queue_t q; static dispatch_once_t once;
    dispatch_once(&once, ^{ q = dispatch_queue_create("nvgmetal.passdump", DISPATCH_QUEUE_SERIAL); });
    id<MTLCommandQueue> queue = cb.commandQueue;
    [cb addCompletedHandler:^(id<MTLCommandBuffer> c) {
        (void)c;
        dispatch_async(q, ^{
            NSMutableString *line = [head mutableCopy];
            unsigned k = 0;
            for (id<MTLTexture> t in tex) { id s = snap[k]; pass_write(t, queue, dir, idx, k, line, [use[k] unsignedIntegerValue], s == [NSNull null] ? nil : s); k++; }
            /* the bindings: at completion the hash again and the CPU's last touch, if after the pass's end */
            [line appendFormat:@" | binds %lu [", (unsigned long)nbinds];
            NSUInteger j = 0;
            for (NVGMTLPassBind *x in binds) {
                NSMutableString *e = [bhead[j] mutableCopy];
                size_t n;
                const uint8_t *p = x->buffer ? pass_window(x->buffer, x->offset, &n) : NULL;
                if (p && hend) {
                    const uint64_t h = pass_fnv(p, n), t = pass_touched(x->buffer);
                    [e appendFormat:@" done %016llx%s", (unsigned long long)h, h != hend[j] ? " changed" : ""];
                    if (t > now) [e appendFormat:@" cpu +%.0fus", pass_us(now, t)];
                }
                [line appendFormat:@"%@%@", j ? @", " : @"", e];
                j++;
            }
            [line appendString:@"]"];
            free(hend);
            char ip[700];
            snprintf(ip, sizeof ip, "%s/passes-%d.txt", dir, (int)getpid());
            FILE *o = fopen(ip, "a");
            if (o) { fprintf(o, "%s\n", line.UTF8String); fclose(o); }
        });
    }];
}
#endif

/* M32: NVG_FPS_LIMIT (env.txt; nvg_fps_limit.h). The wait is on the app's thread, where it presents, so its loop slows. */
static void fps_limit(void)
{
    static int fps = -1;
    static struct nvg_fps_pace pace;
    static os_unfair_lock lk = OS_UNFAIR_LOCK_INIT;
    if (fps == 0) return;
    os_unfair_lock_lock(&lk);
    if (fps < 0) {
        fps = nvg_fps_limit_of(getenv("NVG_FPS_LIMIT"), getprogname());
        nvg_fps_pace_init(&pace, fps);
        if (fps) NVGMTLLog("frame-rate limit: %d per second (NVG_FPS_LIMIT)", fps);
    }
    const uint64_t w = nvg_fps_pace_wait(&pace, clock_gettime_nsec_np(CLOCK_UPTIME_RAW));
    os_unfair_lock_unlock(&lk);
    if (w) { struct timespec ts = { (time_t)(w / 1000000000ull), (long)(w % 1000000000ull) }; nanosleep(&ts, NULL); }
}

@implementation NVGMTLCommandBuffer (Present)
- (void)nvgPresent:(id<MTLDrawable>)drawable with:(void (^)(void))present
{
    fps_limit();
    /* M20: a drawable the app made itself (not a CAMetalDrawable) may call the scheduled-present handler it stores from
     * -present without checking it (Parallels' AsyncDrawable, as the driver of reference found): such a drawable that
     * answers the selector gets an empty handler first. A CAMetalDrawable keeps its own path. */
    static Protocol *ca_drawable;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ ca_drawable = NSProtocolFromString(@"CAMetalDrawable"); });
    SEL scheduled = sel_registerName("addPresentScheduledHandler:");
    if (!(ca_drawable && [(id)drawable conformsToProtocol:ca_drawable]) && [(id)drawable respondsToSelector:scheduled])
        ((void (*)(id, SEL, void (^)(id<MTLDrawable>)))objc_msgSend)(drawable, scheduled, ^(id<MTLDrawable> d) { (void)d; });
#ifdef NVGMTL_HAVE_TEXTURES
    id tex = [(id)drawable respondsToSelector:@selector(texture)] ? [(id)drawable texture] : nil;
    if (tex) dump_after(self, tex);   /* tools/pixeles: inerte sin nvgmetal-dump-request */
    NVGMTLPassDumpPresent();   /* NVG_PASS_DUMP: the recorded frame ends here */
    struct nvg_cmd *c = [self cmd];
    if (c && [tex isKindOfClass:[NVGMTLSurfaceTexture class]] && [(NVGMTLSurfaceTexture *)tex cpuRoute]) {
        NVGMTLDeferredPresent *dp = [NVGMTLDeferredPresent new];
        dp->present = [present copy];
        if (!nvg_present_after_out(c, deferred_fire, (__bridge void *)dp)) {
            [self addCompletedHandler:^(id<MTLCommandBuffer> cb) { (void)cb; [dp fire]; }];   /* keeps dp alive until then */
            return;
        }
    }
#endif
    [self addScheduledHandler:^(id<MTLCommandBuffer> cb) { (void)cb; dispatch_async(present_queue(), present_traced(present)); }];   /* C-114 */
}
- (void)presentDrawable:(id<MTLDrawable>)drawable
{
    if (!drawable) return;
    [self nvgPresent:drawable with:^{ [drawable present]; }];
}
- (void)presentDrawable:(id<MTLDrawable>)drawable atTime:(CFTimeInterval)t
{
    if (!drawable) return;
    [self nvgPresent:drawable with:^{ [drawable presentAtTime:t]; }];
}
- (void)presentDrawable:(id<MTLDrawable>)drawable afterMinimumDuration:(CFTimeInterval)duration
{
    if (!drawable) return;
    [self nvgPresent:drawable with:^{ [drawable presentAfterMinimumDuration:duration]; }];
}
@end
