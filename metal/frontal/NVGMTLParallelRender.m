/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal, package "Angry Birds" (the Metal methods Angry Birds Reloaded calls that NVGMetal lacked): the
 * parallel render encoder (MTLParallelRenderCommandEncoder). Unity records one pass on several threads with it.
 *
 * nvg-core records a render pass into one nvg_cmd from one thread at a time (nvg_render), in Metal's execution order:
 * the order the sub-encoders were created. The head sub-encoder (the first one not yet ended) sends its calls straight
 * to the one real render encoder begun with the pass descriptor (-forwardingTargetForSelector:, no NSInvocation): an app
 * that fills its sub-encoders one after the other (No Man's Sky, 31-dic: 22 % of the main thread went to recording
 * NSInvocations) pays a plain message send. A sub-encoder used before its turn records its calls (NSInvocation,
 * arguments retained, the arrays and bytes its pointers name copied at the call, as Metal lets the app reuse them as
 * soon as the call returns), on whatever thread the app uses; they are replayed into the real encoder when every
 * sub-encoder before it has ended, and from then on it is the head. Each sub-encoder starts from Metal's default state
 * (nvg_render_reset_state). One pass, the same load, store and resolve actions as a serial encoder with the same draws.
 *
 * Refused with a reason (the command buffer ends in error, as for any refusal of the render encoder):
 *  - a call through a pointer the copy table below does not describe (the pointed-at data could not be kept), and a
 *    call that returns a value (it cannot wait for the replay);
 *  - -endEncoding of the parallel encoder while a sub-encoder is still open, a sub-encoder asked for after it ended,
 *    and calls on a sub-encoder after its -endEncoding.
 * A selector the render encoder does not have raises, as on the render encoder itself. */
#import "NVGMTLRender.h"
#import <objc/runtime.h>
#include <pthread.h>
#include <stdatomic.h>
#include "nvg_render.h"

@class NVGMTLParallelRenderCommandEncoder;

/* ==== what a call's pointers point at, per selector ================================================================== */
enum { P_BYTES = 1, P_IDS, P_ELEMS };
struct ptr_arg {
    uint8_t arg;        /* argument index (2 = the first after self and _cmd) */
    uint8_t kind;       /* P_BYTES: count bytes; P_IDS: count objects; P_ELEMS: count elements of elem bytes */
    uint8_t count_arg;  /* the argument holding the count */
    uint8_t range;      /* the count is that argument's NSRange.length (else an NSUInteger) */
    uint16_t elem;
};
struct ptr_spec { const char *sel; struct ptr_arg a[4]; };
#define BYTES(i, n)   { i, P_BYTES, n, 0, 1 }
#define IDS(i, n)     { i, P_IDS, n, 0, sizeof(id) }
#define IDSR(i, n)    { i, P_IDS, n, 1, sizeof(id) }
#define ELEMS(i, n, t) { i, P_ELEMS, n, 0, sizeof(t) }
#define ELEMSR(i, n, t) { i, P_ELEMS, n, 1, sizeof(t) }
/* every MTLRenderCommandEncoder selector of the macOS 26 SDK that takes a pointer */
static const struct ptr_spec SPECS[] = {
    { "setVertexBytes:length:atIndex:", { BYTES(2, 3) } },
    { "setVertexBytes:length:attributeStride:atIndex:", { BYTES(2, 3) } },
    { "setFragmentBytes:length:atIndex:", { BYTES(2, 3) } },
    { "setTileBytes:length:atIndex:", { BYTES(2, 3) } },
    { "setObjectBytes:length:atIndex:", { BYTES(2, 3) } },
    { "setMeshBytes:length:atIndex:", { BYTES(2, 3) } },
    { "setVertexBuffers:offsets:withRange:", { IDSR(2, 4), ELEMSR(3, 4, NSUInteger) } },
    { "setVertexBuffers:offsets:attributeStrides:withRange:", { IDSR(2, 5), ELEMSR(3, 5, NSUInteger), ELEMSR(4, 5, NSUInteger) } },
    { "setFragmentBuffers:offsets:withRange:", { IDSR(2, 4), ELEMSR(3, 4, NSUInteger) } },
    { "setTileBuffers:offsets:withRange:", { IDSR(2, 4), ELEMSR(3, 4, NSUInteger) } },
    { "setObjectBuffers:offsets:withRange:", { IDSR(2, 4), ELEMSR(3, 4, NSUInteger) } },
    { "setMeshBuffers:offsets:withRange:", { IDSR(2, 4), ELEMSR(3, 4, NSUInteger) } },
    { "setVertexTextures:withRange:", { IDSR(2, 3) } },
    { "setFragmentTextures:withRange:", { IDSR(2, 3) } },
    { "setTileTextures:withRange:", { IDSR(2, 3) } },
    { "setObjectTextures:withRange:", { IDSR(2, 3) } },
    { "setMeshTextures:withRange:", { IDSR(2, 3) } },
    { "setVertexSamplerStates:withRange:", { IDSR(2, 3) } },
    { "setFragmentSamplerStates:withRange:", { IDSR(2, 3) } },
    { "setTileSamplerStates:withRange:", { IDSR(2, 3) } },
    { "setObjectSamplerStates:withRange:", { IDSR(2, 3) } },
    { "setMeshSamplerStates:withRange:", { IDSR(2, 3) } },
    { "setVertexSamplerStates:lodMinClamps:lodMaxClamps:withRange:", { IDSR(2, 5), ELEMSR(3, 5, float), ELEMSR(4, 5, float) } },
    { "setFragmentSamplerStates:lodMinClamps:lodMaxClamps:withRange:", { IDSR(2, 5), ELEMSR(3, 5, float), ELEMSR(4, 5, float) } },
    { "setTileSamplerStates:lodMinClamps:lodMaxClamps:withRange:", { IDSR(2, 5), ELEMSR(3, 5, float), ELEMSR(4, 5, float) } },
    { "setObjectSamplerStates:lodMinClamps:lodMaxClamps:withRange:", { IDSR(2, 5), ELEMSR(3, 5, float), ELEMSR(4, 5, float) } },
    { "setMeshSamplerStates:lodMinClamps:lodMaxClamps:withRange:", { IDSR(2, 5), ELEMSR(3, 5, float), ELEMSR(4, 5, float) } },
    { "setVertexVisibleFunctionTables:withBufferRange:", { IDSR(2, 3) } },
    { "setFragmentVisibleFunctionTables:withBufferRange:", { IDSR(2, 3) } },
    { "setTileVisibleFunctionTables:withBufferRange:", { IDSR(2, 3) } },
    { "setVertexIntersectionFunctionTables:withBufferRange:", { IDSR(2, 3) } },
    { "setFragmentIntersectionFunctionTables:withBufferRange:", { IDSR(2, 3) } },
    { "setTileIntersectionFunctionTables:withBufferRange:", { IDSR(2, 3) } },
    { "setViewports:count:", { ELEMS(2, 3, MTLViewport) } },
    { "setScissorRects:count:", { ELEMS(2, 3, MTLScissorRect) } },
    { "setVertexAmplificationCount:viewMappings:", { ELEMS(3, 2, MTLVertexAmplificationViewMapping) } },
    { "useResources:count:usage:", { IDS(2, 3) } },
    { "useResources:count:usage:stages:", { IDS(2, 3) } },
    { "useHeaps:count:", { IDS(2, 3) } },
    { "useHeaps:count:stages:", { IDS(2, 3) } },
    { "memoryBarrierWithResources:count:afterStages:beforeStages:", { IDS(2, 3) } },
};

static const struct ptr_spec *spec_of(SEL sel)
{
    static NSDictionary<NSString *, NSValue *> *bySel;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSMutableDictionary *m = [NSMutableDictionary new];
        for (size_t i = 0; i < sizeof SPECS / sizeof SPECS[0]; i++)
            m[@(SPECS[i].sel)] = [NSValue valueWithPointer:&SPECS[i]];
        bySel = m;
    });
    return [bySel[NSStringFromSelector(sel)] pointerValue];
}

/* the type of argument i without its qualifiers (r const, n in, N inout, o out, O bycopy, R byref, V oneway) */
static const char *arg_type(NSMethodSignature *sig, NSUInteger i)
{
    const char *t = [sig getArgumentTypeAtIndex:i];
    while (*t && strchr("rnNoORV", *t)) t++;
    return t;
}
static BOOL is_pointer(const char *t) { return *t == '^' || *t == '*' || *t == '['; }

/* ==== the parallel encoder ============================================================================================ */
@class NVGMTLRenderSubEncoder;
@interface NVGMTLParallelRenderCommandEncoder : NSObject <MTLParallelRenderCommandEncoder>
- (instancetype)initWithCommandBuffer:(NVGMTLCommandBuffer *)cb encoder:(NVGMTLRenderCommandEncoder *)real;
- (void)subFail:(NSString *)why;
- (void)subEnded:(NVGMTLRenderSubEncoder *)sub;
- (pthread_mutex_t *)nvgLock;
- (NVGMTLRenderCommandEncoder *)nvgReal;
@end

/* ==== a sub-encoder: records, replays at the parallel encoder's end ================================================== */
@interface NVGMTLRenderSubEncoder : NSProxy <MTLRenderCommandEncoder>
- (instancetype)initWithParent:(NVGMTLParallelRenderCommandEncoder *)parent device:(id<MTLDevice>)device index:(NSUInteger)index;
- (BOOL)nvgEnded;
- (void)nvgMarkEnded;                                       /* under the parent's lock */
- (void)nvgReplayInto:(NVGMTLRenderCommandEncoder *)real;   /* under the parent's lock */
- (void)nvgGoDirect:(NVGMTLRenderCommandEncoder *)real;      /* under the parent's lock: the head from now on */
@end

@implementation NVGMTLRenderSubEncoder {
    __weak NVGMTLParallelRenderCommandEncoder *_parent;
    __weak id<MTLDevice> _device;
    NSUInteger _index;
    NSMutableArray<NSInvocation *> *_calls;
    NSMutableArray *_kept;          /* the copies the recorded pointers point at, and the objects of copied id arrays */
    NSString *_label;
    _Atomic(BOOL) _ended;
    /* the head: calls go straight to the real encoder. Not retained: the parallel encoder holds the real one and clears
     * this (nvgMarkEnded, under its lock) before it lets the real encoder go */
    _Atomic(void *) _direct;
}
@synthesize label = _label;
- (instancetype)initWithParent:(NVGMTLParallelRenderCommandEncoder *)parent device:(id<MTLDevice>)device index:(NSUInteger)index
{
    _parent = parent; _device = device; _index = index;
    _calls = [NSMutableArray new];
    _kept = [NSMutableArray new];
    return self;
}
- (id<MTLDevice>)device { return _device; }
- (id<MTLCommandBuffer>)commandBuffer { return [(id)_parent commandBuffer]; }   /* C-120: the parallel encoder's */
- (BOOL)nvgEnded { return atomic_load(&_ended); }
- (void)endEncoding
{
    NVGMTLParallelRenderCommandEncoder *p = _parent;
    if (p) [p subEnded:self]; else atomic_store(&_ended, YES);
}
- (void)nvgMarkEnded
{
    atomic_store(&_ended, YES);
    atomic_store(&_direct, (void *)NULL);
}
- (void)nvgGoDirect:(NVGMTLRenderCommandEncoder *)real
{
    if (!atomic_load(&_ended)) atomic_store(&_direct, (__bridge void *)real);
}

/* the head's fast path: the runtime sends the call to the real encoder itself, before any NSInvocation is made */
- (id)forwardingTargetForSelector:(SEL)sel
{
    (void)sel;
    return (__bridge id)atomic_load(&_direct);
}

/* NSProxy forwards everything: these say what the sub-encoder is (a render encoder's interface, not its class) */
- (BOOL)respondsToSelector:(SEL)sel
{
    return [NVGMTLRenderCommandEncoder instancesRespondToSelector:sel] || class_respondsToSelector([self class], sel);
}
- (BOOL)conformsToProtocol:(Protocol *)p { return [NVGMTLRenderCommandEncoder conformsToProtocol:p]; }
- (BOOL)isKindOfClass:(Class)c { return [[self class] isSubclassOfClass:c]; }
- (BOOL)isMemberOfClass:(Class)c { return [self class] == c; }
- (NSString *)description { return [NSString stringWithFormat:@"<NVGMTLRenderSubEncoder %lu of a parallel render encoder: %@>", (unsigned long)_index, _label ?: @""]; }

- (NSMethodSignature *)methodSignatureForSelector:(SEL)sel
{
    return [NVGMTLRenderCommandEncoder instanceMethodSignatureForSelector:sel];   /* nil: raises, as the render encoder */
}

- (void)fail:(NSString *)why
{
    NVGMTLLog("parallel render encoder, sub-encoder %lu: %s", (unsigned long)_index, why.UTF8String);
    [_parent subFail:[NSString stringWithFormat:@"sub-encoder %lu: %@", (unsigned long)_index, why]];
}

- (void)forwardInvocation:(NSInvocation *)inv
{
    NVGMTLParallelRenderCommandEncoder *parent = _parent;
    if (!parent) return;
    pthread_mutex_t *mu = [parent nvgLock];
    pthread_mutex_lock(mu);
    [self recordLocked:inv parent:parent];
    pthread_mutex_unlock(mu);
}
- (void)recordLocked:(NSInvocation *)inv parent:(NVGMTLParallelRenderCommandEncoder *)parent
{
    /* became the head between -forwardingTargetForSelector: and here: everything before it is in the real encoder */
    void *d = atomic_load(&_direct);
    if (d) { [inv invokeWithTarget:(__bridge id)d]; return; }
    (void)parent;
    NSMethodSignature *sig = inv.methodSignature;
    NSString *name = NSStringFromSelector(inv.selector);
    if (atomic_load(&_ended)) { [self fail:[NSString stringWithFormat:@"%@ after its endEncoding", name]]; return; }
    if (sig.methodReturnLength && *sig.methodReturnType != 'v') {
        [self fail:[NSString stringWithFormat:@"%@ returns a value, which a recorded call cannot give", name]];
        NSMutableData *zero = [NSMutableData dataWithLength:sig.methodReturnLength];
        [inv setReturnValue:zero.mutableBytes];
        return;
    }
    BOOL pointers = NO;
    for (NSUInteger i = 2; i < sig.numberOfArguments; i++) pointers |= is_pointer(arg_type(sig, i));
    if (pointers) {
        const struct ptr_spec *sp = spec_of(inv.selector);
        if (!sp) { [self fail:[NSString stringWithFormat:@"%@ takes a pointer the parallel encoder does not know how to keep", name]]; return; }
        for (int k = 0; k < 4 && sp->a[k].kind; k++) {
            const struct ptr_arg *a = &sp->a[k];
            NSUInteger n = 0;
            if (a->range) { NSRange r; [inv getArgument:&r atIndex:a->count_arg]; n = r.length; }
            else [inv getArgument:&n atIndex:a->count_arg];
            const void *p = NULL;
            [inv getArgument:&p atIndex:a->arg];
            if (!p || !n) continue;
            if (n > ((NSUInteger)1 << 40) / a->elem) { [self fail:[NSString stringWithFormat:@"%@: a count of %lu", name, (unsigned long)n]]; return; }
            NSData *copy = [NSData dataWithBytes:p length:n * a->elem];
            if (a->kind == P_IDS) {   /* the objects stay alive until the replay */
                const __unsafe_unretained id *objs = (const __unsafe_unretained id *)p;
                for (NSUInteger j = 0; j < n; j++) if (objs[j]) [_kept addObject:objs[j]];
            }
            [_kept addObject:copy];
            const void *np = copy.bytes;
            [inv setArgument:&np atIndex:a->arg];
        }
    }
    [inv retainArguments];
    [_calls addObject:inv];
}

- (void)nvgReplayInto:(NVGMTLRenderCommandEncoder *)real
{
    for (NSInvocation *inv in _calls) [inv invokeWithTarget:real];
    [_calls removeAllObjects];
    [_kept removeAllObjects];
}
@end

/* ==== the parallel encoder ============================================================================================ */
@implementation NVGMTLParallelRenderCommandEncoder {
    NVGMTLCommandBuffer *_cb;
    NVGMTLRenderCommandEncoder *_real;     /* begun with the pass descriptor; nil once ended */
    NSMutableArray<NVGMTLRenderSubEncoder *> *_subs;
    NSUInteger _head;                      /* the first sub-encoder not ended: everything before it is in _real */
    pthread_mutex_t _mu;                   /* _subs, _head, _atEnd, the sub-encoders' recordings, the hand-over of _real */
    NSMutableArray *_atEnd;                /* the pass's own setters, for the real encoder just before its end */
    NSString *_label;
    BOOL _ended;
}
@synthesize label = _label;
- (instancetype)initWithCommandBuffer:(NVGMTLCommandBuffer *)cb encoder:(NVGMTLRenderCommandEncoder *)real
{
    if (!(self = [super init])) return nil;
    _cb = cb; _real = real;
    _subs = [NSMutableArray new];
    _atEnd = [NSMutableArray new];
    pthread_mutex_init(&_mu, NULL);
    return self;
}
- (void)dealloc { pthread_mutex_destroy(&_mu); }
- (pthread_mutex_t *)nvgLock { return &_mu; }
- (NVGMTLRenderCommandEncoder *)nvgReal { return _real; }
/* under _mu: move the head past every ended sub-encoder, replaying what each recorded, and hand the real encoder to
 * the first one still open */
- (void)advanceLocked
{
    while (_real && _head < _subs.count) {
        NVGMTLRenderSubEncoder *s = _subs[_head];
        if (_head) [_real nvgResetState];   /* each sub-encoder starts from Metal's defaults */
        [s nvgReplayInto:_real];
        if (![s nvgEnded]) { [s nvgGoDirect:_real]; return; }
        _head++;
    }
}
- (void)subEnded:(NVGMTLRenderSubEncoder *)sub
{
    pthread_mutex_lock(&_mu);
    [sub nvgMarkEnded];
    if (_head < _subs.count && _subs[_head] == sub) { _head++; [self advanceLocked]; }
    pthread_mutex_unlock(&_mu);
}
- (id<MTLDevice>)device { return _cb.device; }
- (id<MTLCommandBuffer>)commandBuffer { return _cb; }   /* C-120 */
- (void)subFail:(NSString *)why
{
    @synchronized(self) {   /* sub-encoders record on the app's threads */
        [_cb failEncoding:NVGMTLError(MTLCommandBufferErrorNotPermitted, @"parallel render encoder: %@", why)];
    }
}
- (id<MTLRenderCommandEncoder>)renderCommandEncoder
{
    pthread_mutex_lock(&_mu);
    if (_ended) {
        pthread_mutex_unlock(&_mu);
        NVGMTLLog("parallel render encoder: renderCommandEncoder after endEncoding");
        [_cb failEncoding:NVGMTLError(MTLCommandBufferErrorNotPermitted, @"parallel render encoder: a sub-encoder asked for after endEncoding")];
        return nil;
    }
    NVGMTLRenderSubEncoder *s = [[NVGMTLRenderSubEncoder alloc] initWithParent:self device:_cb.device index:_subs.count];
    [_subs addObject:s];
    if (_head == _subs.count - 1) [self advanceLocked];   /* every one before it has ended: it is the head */
    pthread_mutex_unlock(&_mu);
    return s;
}
/* store actions of the pass (Unknown at the descriptor): kept here and given to the real encoder at the end, so they
 * never race the head sub-encoder, which uses the real encoder without the lock */
- (void)later:(void (^)(NVGMTLRenderCommandEncoder *))b
{
    pthread_mutex_lock(&_mu);
    if (!_ended) [_atEnd addObject:[b copy]];
    pthread_mutex_unlock(&_mu);
}
- (void)setColorStoreAction:(MTLStoreAction)a atIndex:(NSUInteger)i { [self later:^(NVGMTLRenderCommandEncoder *r) { [r setColorStoreAction:a atIndex:i]; }]; }
- (void)setDepthStoreAction:(MTLStoreAction)a { [self later:^(NVGMTLRenderCommandEncoder *r) { [r setDepthStoreAction:a]; }]; }
- (void)setStencilStoreAction:(MTLStoreAction)a { [self later:^(NVGMTLRenderCommandEncoder *r) { [r setStencilStoreAction:a]; }]; }
- (void)setColorStoreActionOptions:(MTLStoreActionOptions)o atIndex:(NSUInteger)i { [self later:^(NVGMTLRenderCommandEncoder *r) { [r setColorStoreActionOptions:o atIndex:i]; }]; }
- (void)setDepthStoreActionOptions:(MTLStoreActionOptions)o { [self later:^(NVGMTLRenderCommandEncoder *r) { [r setDepthStoreActionOptions:o]; }]; }
- (void)setStencilStoreActionOptions:(MTLStoreActionOptions)o { [self later:^(NVGMTLRenderCommandEncoder *r) { [r setStencilStoreActionOptions:o]; }]; }
- (void)insertDebugSignpost:(NSString *)s { [self later:^(NVGMTLRenderCommandEncoder *r) { [r insertDebugSignpost:s]; }]; }
- (void)pushDebugGroup:(NSString *)s { (void)s; }
- (void)popDebugGroup {}
- (void)endEncoding
{
    pthread_mutex_lock(&_mu);
    if (_ended) { pthread_mutex_unlock(&_mu); NVGMTLLog("parallel render encoder: endEncoding twice"); return; }
    _ended = YES;
    BOOL open = NO;
    for (NVGMTLRenderSubEncoder *s in _subs) open |= ![s nvgEnded];
    /* a sub-encoder still open is an app error: what it recorded still goes in, in order, and the buffer fails */
    for (NVGMTLRenderSubEncoder *s in _subs) [s nvgMarkEnded];
    [self advanceLocked];
    NVGMTLRenderCommandEncoder *real = _real;
    NSArray *atEnd = _atEnd;
    _real = nil; _subs = nil; _atEnd = nil;
    pthread_mutex_unlock(&_mu);
    for (void (^b)(NVGMTLRenderCommandEncoder *) in atEnd) b(real);
    if (open) {
        NVGMTLLog("parallel render encoder: endEncoding with a sub-encoder still open");
        [_cb failEncoding:NVGMTLError(MTLCommandBufferErrorNotPermitted, @"parallel render encoder: endEncoding with a sub-encoder still open")];
    }
    [real endEncoding];
}
@end

/* ==== the command buffer's side ======================================================================================== */
@implementation NVGMTLCommandBuffer (ParallelRender)
- (id<MTLParallelRenderCommandEncoder>)parallelRenderCommandEncoderWithDescriptor:(MTLRenderPassDescriptor *)d
{
    /* the real encoder checks the descriptor and begins the pass now: a refused pass is refused here, as Metal does */
    NVGMTLRenderCommandEncoder *real = (NVGMTLRenderCommandEncoder *)[self renderCommandEncoderWithDescriptor:d];
    if (!real) return nil;
    return [[NVGMTLParallelRenderCommandEncoder alloc] initWithCommandBuffer:self encoder:real];
}
@end
