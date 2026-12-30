/*
 * Lo enlazado a la etapa tile de un encoder de render, para repetirlo en el kernel en dispatchThreadsPerTile:
 * (docs/reescritura/NVGMTLTileBindings.md). Lo incluye NVGMTLTile.m.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 TheFormidable
 */
@interface NVGMTLTileStage : NSObject {
@public
    NVGMTLRenderPipelineState *pipeline;
    /* por índice */
    NSMutableDictionary<NSNumber *, NSData *> *bytes;
    NSMutableDictionary<NSNumber *, NSArray *> *buffers, *samplers;   /* @[buffer, offset]; @[sampler(, min, max)] */
    NSMutableDictionary<NSNumber *, id> *textures, *tables, *intersections, *structures;
    NSMutableDictionary<NSNumber *, NSNumber *> *threadgroup;          /* longitud */
}
@end

@implementation NVGMTLTileStage
- (instancetype)init
{
    if ((self = [super init])) {
        bytes = [NSMutableDictionary new];
        buffers = [NSMutableDictionary new];
        samplers = [NSMutableDictionary new];
        textures = [NSMutableDictionary new];
        tables = [NSMutableDictionary new];
        intersections = [NSMutableDictionary new];
        structures = [NSMutableDictionary new];
        threadgroup = [NSMutableDictionary new];
    }
    return self;
}
@end

static NVGMTLTileStage *tile_stage(id encoder)
{
    static char key;
    NVGMTLTileStage *stage = objc_getAssociatedObject(encoder, &key);
    if (!stage) {
        stage = [NVGMTLTileStage new];
        objc_setAssociatedObject(encoder, &key, stage, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    return stage;
}

/* nil borra el índice */
static void tile_bind(NSMutableDictionary *slots, NSUInteger index, id value)
{
    if (value) slots[@(index)] = value;
    else [slots removeObjectForKey:@(index)];
}

@implementation NVGMTLRenderCommandEncoder (TileBindings)

- (void)setTileBytes:(const void *)data length:(NSUInteger)length atIndex:(NSUInteger)index
{
    NVGMTLTileStage *s = tile_stage(self);
    tile_bind(s->bytes, index, data ? [NSData dataWithBytes:data length:length] : nil);
    tile_bind(s->buffers, index, nil);
}
- (void)setTileBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset atIndex:(NSUInteger)index
{
    NVGMTLTileStage *s = tile_stage(self);
    tile_bind(s->buffers, index, buffer ? @[ buffer, @(offset) ] : nil);
    tile_bind(s->bytes, index, nil);
}
- (void)setTileBufferOffset:(NSUInteger)offset atIndex:(NSUInteger)index
{
    NVGMTLTileStage *s = tile_stage(self);
    NSArray *bound = s->buffers[@(index)];
    if (bound) s->buffers[@(index)] = @[ bound[0], @(offset) ];
}
- (void)setTileBuffers:(const id<MTLBuffer> *)list offsets:(const NSUInteger *)offsets withRange:(NSRange)range
{
    for (NSUInteger i = 0; i < range.length; i++)
        [self setTileBuffer:list ? list[i] : nil offset:offsets ? offsets[i] : 0 atIndex:range.location + i];
}

- (void)setTileTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index { tile_bind(tile_stage(self)->textures, index, texture); }
- (void)setTileTextures:(const id<MTLTexture> *)list withRange:(NSRange)range
{
    for (NSUInteger i = 0; i < range.length; i++) [self setTileTexture:list ? list[i] : nil atIndex:range.location + i];
}

- (void)setTileSamplerState:(id<MTLSamplerState>)sampler atIndex:(NSUInteger)index
{
    tile_bind(tile_stage(self)->samplers, index, sampler ? @[ sampler ] : nil);
}
- (void)setTileSamplerState:(id<MTLSamplerState>)sampler lodMinClamp:(float)low lodMaxClamp:(float)high atIndex:(NSUInteger)index
{
    tile_bind(tile_stage(self)->samplers, index, sampler ? @[ sampler, @(low), @(high) ] : nil);
}
- (void)setTileSamplerStates:(const id<MTLSamplerState> *)list withRange:(NSRange)range
{
    for (NSUInteger i = 0; i < range.length; i++) [self setTileSamplerState:list ? list[i] : nil atIndex:range.location + i];
}
- (void)setTileSamplerStates:(const id<MTLSamplerState> *)list lodMinClamps:(const float *)low lodMaxClamps:(const float *)high
                   withRange:(NSRange)range
{
    for (NSUInteger i = 0; i < range.length; i++)
        [self setTileSamplerState:list ? list[i] : nil
                      lodMinClamp:low ? low[i] : 0
                      lodMaxClamp:high ? high[i] : FLT_MAX
                          atIndex:range.location + i];
}

- (void)setTileVisibleFunctionTable:(id<MTLVisibleFunctionTable>)table atBufferIndex:(NSUInteger)index
{
    tile_bind(tile_stage(self)->tables, index, table);
}
- (void)setTileVisibleFunctionTables:(const id<MTLVisibleFunctionTable> *)list withBufferRange:(NSRange)range
{
    for (NSUInteger i = 0; i < range.length; i++) [self setTileVisibleFunctionTable:list ? list[i] : nil atBufferIndex:range.location + i];
}
- (void)setTileIntersectionFunctionTable:(id<MTLIntersectionFunctionTable>)table atBufferIndex:(NSUInteger)index
{
    tile_bind(tile_stage(self)->intersections, index, table);
}
- (void)setTileIntersectionFunctionTables:(const id<MTLIntersectionFunctionTable> *)list withBufferRange:(NSRange)range
{
    for (NSUInteger i = 0; i < range.length; i++)
        [self setTileIntersectionFunctionTable:list ? list[i] : nil atBufferIndex:range.location + i];
}
- (void)setTileAccelerationStructure:(id<MTLAccelerationStructure>)structure atBufferIndex:(NSUInteger)index
{
    tile_bind(tile_stage(self)->structures, index, structure);
}

- (void)setThreadgroupMemoryLength:(NSUInteger)length offset:(NSUInteger)offset atIndex:(NSUInteger)index
{
    if (offset) {
        [self refuse:@"setThreadgroupMemoryLength:offset:atIndex: an offset into tile threadgroup memory is not carried"];
        return;
    }
    tile_bind(tile_stage(self)->threadgroup, index, length ? @(length) : nil);
}

@end
