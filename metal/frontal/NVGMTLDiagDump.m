/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal: diagnostic dumps, inert unless asked. The drawable at present (nvgmetal-dump-request, tools/pixeles) and the
 * per-pass dump (NVG_PASS_DUMP=<dir>, NVG_PASS_DUMP_AIR=1). Moved out of NVGMTLPresent.m unchanged: presentation does not
 * depend on any of it, it only calls NVGMTLDrawableDumpAfter and NVGMTLPassDumpPresent at a present. */
#import "NVGMTLInternal.h"
#import <objc/runtime.h>
#include <os/lock.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <stdatomic.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include "nvg_api.h"
#include "nvg_texture_fmt.h"   /* NVG_PASS_DUMP: bytes per texel */
#if __has_include("NVGMTLTextures.h")
#import "NVGMTLTextures.h"
#define NVGMTL_HAVE_TEXTURES 1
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
void NVGMTLDrawableDumpAfter(NVGMTLCommandBuffer *cb, id tex)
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
