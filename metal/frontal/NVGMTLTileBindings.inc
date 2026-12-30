/* The render encoder's tile stage and its setTile* methods (docs/reescritura/NVGMTLTileBindings.md).
 * Derived from nullmoth/nvidia-macos-driver plugin/NVMTLObjects.m (9b26f25); moved here unchanged to be rewritten whole.
 * Copyright (C) 2026 NullMoth Systems and contributors. SPDX-License-Identifier: GPL-3.0-only */
/* the encoder's tile stage: what setTile* bound, replayed on the tile kernel at each dispatch */
@interface NVGMTLTileStage : NSObject {
@public
    NVGMTLRenderPipelineState *pipeline;
    NSMutableDictionary *bytes, *buffers, *textures, *samplers, *tables, *intersections, *structures, *threadgroup;
}
@end
@implementation NVGMTLTileStage
- (instancetype)init
{
    if (!(self = [super init])) return nil;
    bytes = [NSMutableDictionary new]; buffers = [NSMutableDictionary new]; textures = [NSMutableDictionary new];
    samplers = [NSMutableDictionary new]; tables = [NSMutableDictionary new]; intersections = [NSMutableDictionary new];
    structures = [NSMutableDictionary new]; threadgroup = [NSMutableDictionary new];
    return self;
}
@end

static char stage_key;
static NVGMTLTileStage *tile_stage(id encoder)
{
    NVGMTLTileStage *s = objc_getAssociatedObject(encoder, &stage_key);
    if (!s) {
        s = [NVGMTLTileStage new];
        objc_setAssociatedObject(encoder, &stage_key, s, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    return s;
}
static void put(NSMutableDictionary *d, NSUInteger i, id v) { if (v) d[@(i)] = v; else [d removeObjectForKey:@(i)]; }

@implementation NVGMTLRenderCommandEncoder (TileBindings)
- (void)setTileBytes:(const void *)b length:(NSUInteger)l atIndex:(NSUInteger)i
{
    NVGMTLTileStage *s = tile_stage(self);
    put(s->bytes, i, b ? [NSData dataWithBytes:b length:l] : nil); [s->buffers removeObjectForKey:@(i)];
}
- (void)setTileBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o atIndex:(NSUInteger)i
{
    NVGMTLTileStage *s = tile_stage(self);
    put(s->buffers, i, b ? @[b, @(o)] : nil); [s->bytes removeObjectForKey:@(i)];
}
- (void)setTileBufferOffset:(NSUInteger)o atIndex:(NSUInteger)i
{
    NVGMTLTileStage *s = tile_stage(self);
    NSArray *e = s->buffers[@(i)];
    if (e) s->buffers[@(i)] = @[e[0], @(o)];
}
- (void)setTileBuffers:(const id<MTLBuffer> __unsafe_unretained *)b offsets:(const NSUInteger *)o withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setTileBuffer:b ? b[k] : nil offset:o ? o[k] : 0 atIndex:r.location + k];
}
- (void)setTileTexture:(id<MTLTexture>)t atIndex:(NSUInteger)i { put(tile_stage(self)->textures, i, t); }
- (void)setTileTextures:(const id<MTLTexture> __unsafe_unretained *)t withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setTileTexture:t ? t[k] : nil atIndex:r.location + k];
}
- (void)setTileSamplerState:(id<MTLSamplerState>)sm atIndex:(NSUInteger)i { put(tile_stage(self)->samplers, i, sm ? @[sm] : nil); }
- (void)setTileSamplerState:(id<MTLSamplerState>)sm lodMinClamp:(float)lo lodMaxClamp:(float)hi atIndex:(NSUInteger)i
{
    put(tile_stage(self)->samplers, i, sm ? @[sm, @(lo), @(hi)] : nil);
}
- (void)setTileSamplerStates:(const id<MTLSamplerState> __unsafe_unretained *)sm withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setTileSamplerState:sm ? sm[k] : nil atIndex:r.location + k];
}
- (void)setTileSamplerStates:(const id<MTLSamplerState> __unsafe_unretained *)sm lodMinClamps:(const float *)lo
                lodMaxClamps:(const float *)hi withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++)
        [self setTileSamplerState:sm ? sm[k] : nil lodMinClamp:lo ? lo[k] : 0 lodMaxClamp:hi ? hi[k] : FLT_MAX atIndex:r.location + k];
}
- (void)setTileVisibleFunctionTable:(id<MTLVisibleFunctionTable>)t atBufferIndex:(NSUInteger)i { put(tile_stage(self)->tables, i, t); }
- (void)setTileVisibleFunctionTables:(const id<MTLVisibleFunctionTable> __unsafe_unretained *)t withBufferRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setTileVisibleFunctionTable:t ? t[k] : nil atBufferIndex:r.location + k];
}
- (void)setTileIntersectionFunctionTable:(id<MTLIntersectionFunctionTable>)t atBufferIndex:(NSUInteger)i
{
    put(tile_stage(self)->intersections, i, t);
}
- (void)setTileIntersectionFunctionTables:(const id<MTLIntersectionFunctionTable> __unsafe_unretained *)t withBufferRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setTileIntersectionFunctionTable:t ? t[k] : nil atBufferIndex:r.location + k];
}
- (void)setTileAccelerationStructure:(id<MTLAccelerationStructure>)a atBufferIndex:(NSUInteger)i { put(tile_stage(self)->structures, i, a); }
- (void)setThreadgroupMemoryLength:(NSUInteger)l offset:(NSUInteger)o atIndex:(NSUInteger)i
{
    if (o) { [self refuse:@"setThreadgroupMemoryLength:offset:atIndex: with an offset into tile memory"]; return; }
    put(tile_stage(self)->threadgroup, i, @(l));
}
@end
