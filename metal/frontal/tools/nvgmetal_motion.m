/* SPDX-License-Identifier: GPL-3.0-only */
/* GPU probe of NVGMetal's emulated motion blur (nvg_rt.h: NVG_AS_GEOM_MOTION_TRIANGLES, mathlib/motion_rt.c): keyframed
 * triangles traced at several times must give what a static structure built at the interpolated positions gives
 * (distance, barycentrics, facing, primitive, geometry), which the hardware intersects; moving curves against static
 * curves the same way; moving bounding boxes through an intersection function that reads the ray's time. Usage:
 *   nvgmetal_motion [NVGMetal.bundle]   (none: the installed device) */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static int passed, total;
static void check(const char *name, BOOL ok)
{
    total++; passed += ok;
    printf("section %s %s\n", name, ok ? "PASS" : "FAIL");
    fflush(stdout);
}

struct in_ray { float ox, oy, oz, dz, time, pad[3]; };
struct out_hit { uint32_t type; float distance, u, v; uint32_t front, prim, geom, pad; };

#define KERNEL_BODY(intersect)                                                                            \
    "  ray r(float3(in[i].ox, in[i].oy, in[i].oz), float3(0.0f, 0.0f, in[i].dz), 0.001f, 20.0f);\n"      \
    "  if (mode == 1) s.set_triangle_cull_mode(triangle_cull_mode::back);\n"                             \
    "  if (mode == 2) s.set_triangle_cull_mode(triangle_cull_mode::front);\n"                            \
    "  if (mode == 3) s.set_triangle_front_facing_winding(winding::counterclockwise);\n"                 \
    "  auto h = " intersect ";\n"                                                                         \
    "  bool t = h.type == intersection_type::triangle;\n"                                                \
    "  o[i].type = uint(h.type); o[i].distance = t ? h.distance : 0.0f;\n"                               \
    "  o[i].u = t ? h.triangle_barycentric_coord.x : 0.0f; o[i].v = t ? h.triangle_barycentric_coord.y : 0.0f;\n" \
    "  o[i].front = t && h.triangle_front_facing ? 1u : 0u;\n"                                           \
    "  o[i].prim = t ? h.primitive_id : 0u; o[i].geom = t ? h.geometry_id : 0u; o[i].pad = 0u; }\n"
#define CURVE_BODY(intersect)                                                                             \
    "  ray r(float3(in[i].ox, in[i].oy, in[i].oz), float3(0.0f, 0.0f, in[i].dz), 0.001f, 20.0f);\n"      \
    "  auto h = " intersect ";\n"                                                                         \
    "  bool t = h.type == intersection_type::curve;\n"                                                   \
    "  o[i].type = uint(h.type); o[i].distance = t ? h.distance : 0.0f; o[i].u = t ? h.curve_parameter : 0.0f;\n" \
    "  o[i].v = 0.0f; o[i].front = 0u; o[i].prim = t ? h.primitive_id : 0u; o[i].geom = 0u; o[i].pad = 0u; }\n"
#define ARGS_F(as, table) "(" as " a [[buffer(0)]], const device In *in [[buffer(1)]], device Out *o [[buffer(2)]], constant uint &mode [[buffer(3)]], " table " f [[buffer(4)]], uint i [[thread_position_in_grid]]) {\n"
#define ARGS(as) "(" as " a [[buffer(0)]], const device In *in [[buffer(1)]], device Out *o [[buffer(2)]], constant uint &mode [[buffer(3)]], uint i [[thread_position_in_grid]]) {\n"

static NSString *const source = @
    "#include <metal_stdlib>\n"
    "#include <metal_raytracing>\n"
    "using namespace metal;\n"
    "using namespace metal::raytracing;\n"
    "struct In { float ox, oy, oz, dz, time, p0, p1, p2; };\n"
    "struct Out { uint type; float distance, u, v; uint front, prim, geom, pad; };\n"
    "kernel void still_prim" ARGS("primitive_acceleration_structure")
    "  intersector<triangle_data> s;\n" KERNEL_BODY("s.intersect(r, a)")
    "kernel void move_prim" ARGS("acceleration_structure<primitive_motion>")
    "  intersector<triangle_data, primitive_motion> s;\n" KERNEL_BODY("s.intersect(r, a, in[i].time)")
    "kernel void still_inst" ARGS("instance_acceleration_structure")
    "  intersector<triangle_data, instancing> s;\n" KERNEL_BODY("s.intersect(r, a)")
    "kernel void move_inst" ARGS("acceleration_structure<instancing, primitive_motion>")
    "  intersector<triangle_data, instancing, primitive_motion> s;\n" KERNEL_BODY("s.intersect(r, a, 0xffu, in[i].time)")
    "kernel void still_curve" ARGS("primitive_acceleration_structure")
    "  intersector<curve_data> s; s.assume_geometry_type(geometry_type::curve);\n" CURVE_BODY("s.intersect(r, a)")
    "kernel void move_curve" ARGS("acceleration_structure<primitive_motion>")
    "  intersector<curve_data, primitive_motion> s; s.assume_geometry_type(geometry_type::curve);\n" CURVE_BODY("s.intersect(r, a, in[i].time)")
    "struct Accept { bool accept [[accept_intersection]]; float distance [[distance]]; };\n"
    /* a unit square at z = 0 whose left edge is at 4 * time: the function reads the time the ray was cast with */
    "[[intersection(bounding_box, primitive_motion)]] Accept square(float3 o [[origin]], float3 d [[direction]], float time [[time]]) {\n"
    "  const float x = 4.0f * clamp(time, 0.0f, 1.0f), t = -o.z / d.z; const float3 p = o + d * t;\n"
    "  Accept r; r.accept = p.x >= x && p.x <= x + 1.0f && p.y >= 0.0f && p.y <= 1.0f; r.distance = t; return r; }\n"
    "kernel void move_box(acceleration_structure<primitive_motion> a [[buffer(0)]], const device In *in [[buffer(1)]], device Out *o [[buffer(2)]],\n"
    "                     intersection_function_table<primitive_motion> f [[buffer(4)]], uint i [[thread_position_in_grid]]) {\n"
    "  ray r(float3(in[i].ox, in[i].oy, in[i].oz), float3(0.0f, 0.0f, in[i].dz), 0.001f, 20.0f);\n"
    "  intersector<primitive_motion> s; auto h = s.intersect(r, a, in[i].time, f);\n"
    "  o[i].type = uint(h.type); o[i].distance = h.type == intersection_type::bounding_box ? h.distance : 0.0f; }\n"
    /* triangle functions over non-opaque triangles: moving ones must call them as still ones do */
    "[[intersection(triangle, triangle_data)]] bool keep_low(float2 b [[barycentric_coord]]) { return b.x < 0.4f; }\n"
    "[[intersection(triangle, triangle_data, primitive_motion)]] bool keep_low_moving(float2 b [[barycentric_coord]], float time [[time]]) {\n"
    "  return b.x < 0.4f && time >= 0.0f; }\n"
    "kernel void still_ift" ARGS_F("primitive_acceleration_structure", "intersection_function_table<triangle_data>")
    "  intersector<triangle_data> s;\n" KERNEL_BODY("s.intersect(r, a, f)")
    "kernel void move_ift" ARGS_F("acceleration_structure<primitive_motion>", "intersection_function_table<triangle_data, primitive_motion>")
    "  intersector<triangle_data, primitive_motion> s;\n" KERNEL_BODY("s.intersect(r, a, in[i].time, f)");

/* geometry 0: a quad (2 triangles, uint16 indices) at keyframes x = 0, 2, 4 and z = 0, 0, -1; geometry 1: one triangle
 * (half3, no indices) at x = 10 that turns about its first vertex */
#define KEYS 3
static const float quad_x[KEYS] = { 0, 2, 4 }, quad_z[KEYS] = { 0, 0, -1 };
static const float tri_keys[KEYS][3][3] = {
    { { 10, 0, 0 }, { 11, 0, 0 }, { 10, 1, 0 } },
    { { 10, 0, 0 }, { 11, 0.5f, 0 }, { 9.5f, 1, 0 } },
    { { 10, 0, 0 }, { 11, 1, 0.5f }, { 9, 1, 0 } },
};
static const uint16_t quad_index[6] = { 0, 1, 2, 2, 1, 3 };

static void quad_at(float *p, int key, float s)   /* 4 float3, between keyframes key and key + 1 */
{
    const float x = quad_x[key] + (quad_x[key + 1] - quad_x[key]) * s, z = quad_z[key] + (quad_z[key + 1] - quad_z[key]) * s;
    for (int v = 0; v < 4; v++) { p[3 * v] = x + (v & 1); p[3 * v + 1] = (float)(v >> 1); p[3 * v + 2] = z; }
}
static void tri_at(__fp16 *p, int key, float s)
{
    for (int v = 0; v < 3; v++)
        for (int c = 0; c < 3; c++) p[3 * v + c] = (__fp16)(tri_keys[key][v][c] + (tri_keys[key + 1][v][c] - tri_keys[key][v][c]) * s);
}

static id<MTLDevice> dev;
static id<MTLCommandQueue> queue;

static id<MTLBuffer> bytes(const void *p, size_t n) { return [dev newBufferWithBytes:p length:n options:MTLResourceStorageModeShared]; }

static id<MTLAccelerationStructure> build(MTLAccelerationStructureDescriptor *d)
{
    MTLAccelerationStructureSizes z = [dev accelerationStructureSizesWithDescriptor:d];
    if (!z.accelerationStructureSize) return nil;
    id<MTLAccelerationStructure> a = [dev newAccelerationStructureWithSize:z.accelerationStructureSize];
    id<MTLBuffer> scratch = [dev newBufferWithLength:z.buildScratchBufferSize ? z.buildScratchBufferSize : 4 options:MTLResourceStorageModePrivate];
    id<MTLCommandBuffer> cb = [queue commandBuffer];
    id<MTLAccelerationStructureCommandEncoder> e = [cb accelerationStructureCommandEncoder];
    [e buildAccelerationStructure:a descriptor:d scratchBuffer:scratch scratchBufferOffset:0];
    [e endEncoding]; [cb commit]; [cb waitUntilCompleted];
    if (cb.status != MTLCommandBufferStatusCompleted) { printf("build: %s\n", cb.error.localizedDescription.UTF8String); return nil; }
    return a;
}

/* the static structure with every vertex where the motion one has it at `time` in [0, 1] */
static BOOL opaque_geometry = YES;
static id<MTLAccelerationStructure> still(float time)
{
    const float pos = time * (KEYS - 1);
    const int key = pos >= KEYS - 2 ? KEYS - 2 : (int)pos;
    float q[12]; __fp16 t[9];
    quad_at(q, key, pos - key); tri_at(t, key, pos - key);
    MTLAccelerationStructureTriangleGeometryDescriptor *g0 = [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
    g0.vertexBuffer = bytes(q, sizeof q); g0.vertexStride = 12; g0.indexBuffer = bytes(quad_index, sizeof quad_index);
    g0.indexType = MTLIndexTypeUInt16; g0.triangleCount = 2;
    MTLAccelerationStructureTriangleGeometryDescriptor *g1 = [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
    g1.vertexBuffer = bytes(t, sizeof t); g1.vertexStride = 6; g1.vertexFormat = MTLAttributeFormatHalf3; g1.triangleCount = 1;
    MTLPrimitiveAccelerationStructureDescriptor *p = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
    p.geometryDescriptors = @[ g0, g1 ];
    g0.opaque = g1.opaque = opaque_geometry;
    return build(p);
}

static MTLPrimitiveAccelerationStructureDescriptor *moving_descriptor(MTLMotionBorderMode border)
{
    NSMutableArray<MTLMotionKeyframeData *> *k0 = [NSMutableArray new], *k1 = [NSMutableArray new];
    float q[KEYS][12]; __fp16 t[KEYS][9];
    for (int k = 0; k < KEYS; k++) {
        const int from = k == KEYS - 1 ? k - 1 : k;
        quad_at(q[k], from, (float)(k - from)); tri_at(t[k], from, (float)(k - from));
    }
    id<MTLBuffer> qb = bytes(q, sizeof q), tb = bytes(t, sizeof t);
    for (int k = 0; k < KEYS; k++) {
        MTLMotionKeyframeData *a = [MTLMotionKeyframeData data], *b = [MTLMotionKeyframeData data];
        a.buffer = qb; a.offset = k * sizeof q[0]; [k0 addObject:a];
        b.buffer = tb; b.offset = k * sizeof t[0]; [k1 addObject:b];
    }
    MTLAccelerationStructureMotionTriangleGeometryDescriptor *g0 = [MTLAccelerationStructureMotionTriangleGeometryDescriptor descriptor];
    g0.vertexBuffers = k0; g0.vertexStride = 12; g0.indexBuffer = bytes(quad_index, sizeof quad_index);
    g0.indexType = MTLIndexTypeUInt16; g0.triangleCount = 2;
    MTLAccelerationStructureMotionTriangleGeometryDescriptor *g1 = [MTLAccelerationStructureMotionTriangleGeometryDescriptor descriptor];
    g1.vertexBuffers = k1; g1.vertexStride = 6; g1.vertexFormat = MTLAttributeFormatHalf3; g1.triangleCount = 1;
    MTLPrimitiveAccelerationStructureDescriptor *p = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
    p.geometryDescriptors = @[ g0, g1 ];
    g0.opaque = g1.opaque = opaque_geometry;
    p.motionKeyframeCount = KEYS; p.motionStartTime = 0; p.motionEndTime = 1;
    p.motionStartBorderMode = p.motionEndBorderMode = border;
    return p;
}

/* a linear segment from (0, y, z) to (3, y + 0.3, z): y 0.1 -> 0.7 -> 0.7, z 0 -> 0 -> -0.5, radius 0.1 -> 0.1 -> 0.25 */
static const float curve_y[KEYS] = { 0.1f, 0.7f, 0.7f }, curve_z[KEYS] = { 0, 0, -0.5f }, curve_r[KEYS] = { 0.1f, 0.1f, 0.25f };
static void curve_at(float *p, float *r, int key, float s)
{
    const float y = curve_y[key] + (curve_y[key + 1] - curve_y[key]) * s, z = curve_z[key] + (curve_z[key + 1] - curve_z[key]) * s;
    const float pts[6] = { 0, y, z, 3, y + 0.3f, z };
    memcpy(p, pts, sizeof pts);
    r[0] = r[1] = curve_r[key] + (curve_r[key + 1] - curve_r[key]) * s;
}
static const uint16_t curve_first = 0;

/* either class of curve descriptor, what they share */
static void curve_shape(id d)
{
    [d setValue:@2 forKey:@"controlPointCount"]; [d setValue:@12 forKey:@"controlPointStride"];
    [d setValue:@(MTLAttributeFormatFloat3) forKey:@"controlPointFormat"];
    [d setValue:@4 forKey:@"radiusStride"]; [d setValue:@(MTLAttributeFormatFloat) forKey:@"radiusFormat"];
    [d setValue:bytes(&curve_first, 2) forKey:@"indexBuffer"]; [d setValue:@(MTLIndexTypeUInt16) forKey:@"indexType"];
    [d setValue:@1 forKey:@"segmentCount"]; [d setValue:@2 forKey:@"segmentControlPointCount"];
    [d setValue:@(MTLCurveBasisLinear) forKey:@"curveBasis"]; [d setValue:@(MTLCurveTypeRound) forKey:@"curveType"];
    [d setValue:@(MTLCurveEndCapsSphere) forKey:@"curveEndCaps"];
}

static id<MTLAccelerationStructure> still_curve(float time)
{
    const float pos = time * (KEYS - 1);
    const int key = pos >= KEYS - 2 ? KEYS - 2 : (int)pos;
    float p[6], r[2];
    curve_at(p, r, key, pos - key);
    MTLAccelerationStructureCurveGeometryDescriptor *g = [MTLAccelerationStructureCurveGeometryDescriptor descriptor];
    curve_shape(g);
    g.controlPointBuffer = bytes(p, sizeof p); g.radiusBuffer = bytes(r, sizeof r);
    MTLPrimitiveAccelerationStructureDescriptor *d = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
    d.geometryDescriptors = @[ g ];
    return build(d);
}

static id<MTLAccelerationStructure> moving_curve(void)
{
    float p[KEYS][6], r[KEYS][2];
    for (int k = 0; k < KEYS; k++) { const int from = k == KEYS - 1 ? k - 1 : k; curve_at(p[k], r[k], from, (float)(k - from)); }
    id<MTLBuffer> pb = bytes(p, sizeof p), rb = bytes(r, sizeof r);
    NSMutableArray<MTLMotionKeyframeData *> *kp = [NSMutableArray new], *kr = [NSMutableArray new];
    for (int k = 0; k < KEYS; k++) {
        MTLMotionKeyframeData *a = [MTLMotionKeyframeData data], *b = [MTLMotionKeyframeData data];
        a.buffer = pb; a.offset = k * sizeof p[0]; [kp addObject:a];
        b.buffer = rb; b.offset = k * sizeof r[0]; [kr addObject:b];
    }
    MTLAccelerationStructureMotionCurveGeometryDescriptor *g = [MTLAccelerationStructureMotionCurveGeometryDescriptor descriptor];
    curve_shape(g);
    g.controlPointBuffers = kp; g.radiusBuffers = kr;
    MTLPrimitiveAccelerationStructureDescriptor *d = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
    d.geometryDescriptors = @[ g ];
    d.motionKeyframeCount = KEYS; d.motionStartTime = 0; d.motionEndTime = 1;
    return build(d);
}

static id<MTLAccelerationStructure> moving_box(MTLMotionBorderMode border)
{
    const float boxes[2][6] = { { 0, 0, -0.1f, 1, 1, 0.1f }, { 4, 0, -0.1f, 5, 1, 0.1f } };
    id<MTLBuffer> b = bytes(boxes, sizeof boxes);
    NSMutableArray<MTLMotionKeyframeData *> *keys = [NSMutableArray new];
    for (int k = 0; k < 2; k++) {
        MTLMotionKeyframeData *a = [MTLMotionKeyframeData data];
        a.buffer = b; a.offset = k * sizeof boxes[0]; [keys addObject:a];
    }
    MTLAccelerationStructureMotionBoundingBoxGeometryDescriptor *g = [MTLAccelerationStructureMotionBoundingBoxGeometryDescriptor descriptor];
    g.boundingBoxBuffers = keys; g.boundingBoxStride = 24; g.boundingBoxCount = 1;
    MTLPrimitiveAccelerationStructureDescriptor *d = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
    d.geometryDescriptors = @[ g ];
    d.motionKeyframeCount = 2; d.motionStartTime = 0; d.motionEndTime = 1;
    d.motionStartBorderMode = d.motionEndBorderMode = border;
    return build(d);
}

static id<MTLAccelerationStructure> instanced(id<MTLAccelerationStructure> blas, MTLAccelerationStructureInstanceOptions options)
{
    if (!blas) return nil;
    MTLAccelerationStructureInstanceDescriptor i;
    memset(&i, 0, sizeof i);
    i.transformationMatrix.columns[0].x = i.transformationMatrix.columns[1].y = i.transformationMatrix.columns[2].z = 1;
    i.transformationMatrix.columns[3].y = 5;
    i.mask = 0xff;
    i.options = options;
    MTLInstanceAccelerationStructureDescriptor *d = [MTLInstanceAccelerationStructureDescriptor descriptor];
    d.instancedAccelerationStructures = @[ blas ];
    d.instanceCount = 1;
    d.instanceDescriptorBuffer = bytes(&i, sizeof i);
    return build(d);
}

/* every thread's ray: a grid over the area the geometry covers, from above and from below, at one time */
#define GRID_X 64
#define GRID_Y 8
#define RAYS (2 * GRID_X * GRID_Y)
static void rays_at(struct in_ray *r, float time, float shift_y)
{
    for (int i = 0; i < RAYS; i++) {
        const int below = i >= GRID_X * GRID_Y, j = i % (GRID_X * GRID_Y), x = j % GRID_X, y = j / GRID_X;
        r[i] = (struct in_ray){ -0.37f + x * 0.193f, 0.031f + y * 0.127f + shift_y, below ? -3.0f : 2.0f, below ? 1.0f : -1.0f, time, { 0 } };
    }
}

static id<MTLComputePipelineState> with_function(id<MTLLibrary> lib, NSString *kernel, NSString *function,
                                                 id<MTLIntersectionFunctionTable> __strong *table)
{
    id<MTLFunction> kf = [lib newFunctionWithName:kernel], f = [lib newFunctionWithName:function];
    *table = nil;
    if (!kf || !f) return nil;
    MTLComputePipelineDescriptor *pd = [MTLComputePipelineDescriptor new];
    pd.computeFunction = kf;
    MTLLinkedFunctions *linked = [MTLLinkedFunctions linkedFunctions];
    linked.functions = @[ f ];
    pd.linkedFunctions = linked;
    NSError *e = nil;
    id<MTLComputePipelineState> p = [dev newComputePipelineStateWithDescriptor:pd options:0 reflection:NULL error:&e];
    if (!p) { printf("%s: %s\n", kernel.UTF8String, e.localizedDescription.UTF8String); return nil; }
    MTLIntersectionFunctionTableDescriptor *td = [MTLIntersectionFunctionTableDescriptor new];
    td.functionCount = 1;
    *table = [p newIntersectionFunctionTableWithDescriptor:td];
    [*table setFunction:[p functionHandleWithFunction:f] atIndex:0];
    return p;
}

static BOOL trace(id<MTLComputePipelineState> p, id<MTLAccelerationStructure> a, const struct in_ray *r, uint32_t mode,
                  struct out_hit *out, NSArray *uses, id<MTLIntersectionFunctionTable> table)
{
    if (!p || !a) return NO;
    id<MTLBuffer> in = bytes(r, RAYS * sizeof *r), o = [dev newBufferWithLength:RAYS * sizeof *out options:MTLResourceStorageModeShared];
    memset(o.contents, 0xee, o.length);
    id<MTLCommandBuffer> cb = [queue commandBuffer];
    id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
    [e setComputePipelineState:p];
    [e setAccelerationStructure:a atBufferIndex:0];
    [e setBuffer:in offset:0 atIndex:1];
    [e setBuffer:o offset:0 atIndex:2];
    [e setBytes:&mode length:sizeof mode atIndex:3];
    for (id<MTLAccelerationStructure> u in uses) [e useResource:u usage:MTLResourceUsageRead];
    if (table) [e setIntersectionFunctionTable:table atBufferIndex:4];
    [e dispatchThreads:MTLSizeMake(RAYS, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
    [e endEncoding]; [cb commit]; [cb waitUntilCompleted];
    if (cb.status != MTLCommandBufferStatusCompleted) { printf("trace: %s\n", cb.error.localizedDescription.UTF8String); return NO; }
    memcpy(out, o.contents, o.length);
    return YES;
}

/* the hits agree; counts the rays that hit, so that an empty comparison cannot pass */
static BOOL same(const struct out_hit *a, const struct out_hit *b, int *hits, const char *what)
{
    int bad = 0, edge = 0;
    *hits = 0;
    for (int i = 0; i < RAYS; i++) {
        *hits += a[i].type != 0;
        if (a[i].type != b[i].type) { edge++; continue; }
        if (!a[i].type) continue;
        if (fabsf(a[i].distance - b[i].distance) > 1e-3f || fabsf(a[i].u - b[i].u) > 2e-3f || fabsf(a[i].v - b[i].v) > 2e-3f ||
            a[i].front != b[i].front || a[i].prim != b[i].prim || a[i].geom != b[i].geom) {
            /* the quad's shared edge: either triangle is right */
            if (fabsf(a[i].distance - b[i].distance) <= 1e-3f && a[i].geom == b[i].geom && a[i].prim != b[i].prim &&
                (a[i].u + a[i].v > 0.995f || b[i].u + b[i].v > 0.995f || fminf(a[i].u, a[i].v) < 0.005f)) continue;
            if (!bad++) printf("%s: ray %d: got type %u t %f uv %f %f front %u prim %u geom %u, want t %f uv %f %f front %u prim %u geom %u\n",
                               what, i, a[i].type, a[i].distance, a[i].u, a[i].v, a[i].front, a[i].prim, a[i].geom,
                               b[i].distance, b[i].u, b[i].v, b[i].front, b[i].prim, b[i].geom);
        }
    }
    /* silhouette rays may fall either way */
    if (bad || edge > 4) printf("%s: %d hits, %d differ, %d hit/miss differ\n", what, *hits, bad, edge);
    return !bad && edge <= 4;
}

int main(int argc, char **argv)
{
    setenv("NVGMETAL_RAYTRACING", "1", 1);
    @autoreleasepool {
        if (argc > 1) {
            NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
            Class c = [bundle load] ? bundle.principalClass : Nil;
            if (!c) { printf("NVGMETAL_MOTION FAIL: the bundle did not load\n"); return 1; }
            io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
            dev = [[c alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
            IOObjectRelease(svc);
        } else dev = MTLCreateSystemDefaultDevice();
        if (!dev) { printf("NVGMETAL_MOTION FAIL: no device\n"); return 1; }
        printf("motion probe: %s\n", argc > 1 ? argv[1] : "installed device");
        queue = [dev newCommandQueue];
        NSError *e = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:source options:nil error:&e];
        if (!lib) printf("library: %s\n", e.localizedDescription.UTF8String);
        NSMutableDictionary<NSString *, id<MTLComputePipelineState>> *ps = [NSMutableDictionary new];
        for (NSString *name in @[ @"still_prim", @"move_prim", @"still_inst", @"move_inst" ]) {
            id<MTLFunction> f = [lib newFunctionWithName:name];
            ps[name] = f ? [dev newComputePipelineStateWithFunction:f error:&e] : nil;
            if (!ps[name]) printf("%s: %s\n", name.UTF8String, e.localizedDescription.UTF8String);
        }
        id<MTLAccelerationStructure> move = build(moving_descriptor(MTLMotionBorderModeClamp));
        check("motion-build", move != nil);

        static struct in_ray r[RAYS];
        static struct out_hit got[RAYS], want[RAYS];
        const float times[] = { 0, 0.25f, 0.5f, 0.75f, 0.9f, 1, -0.5f, 1.5f };
        const char *labels[] = { "t0", "t0.25", "t0.5", "t0.75", "t0.9", "t1", "clamp-before", "clamp-after" };
        for (int k = 0; k < 8; k++) {
            const float t = times[k] < 0 ? 0 : times[k] > 1 ? 1 : times[k];
            id<MTLAccelerationStructure> s = still(t);
            rays_at(r, times[k], 0);
            int hits = 0;
            BOOL ok = trace(ps[@"move_prim"], move, r, 0, got, nil, nil) && trace(ps[@"still_prim"], s, r, 0, want, nil, nil) && same(got, want, &hits, labels[k]);
            check(labels[k], ok && hits > 20);
        }
        {   /* culling and winding at a time between keyframes */
            id<MTLAccelerationStructure> s = still(0.25f);
            rays_at(r, 0.25f, 0);
            const char *modes[] = { "cull-back", "cull-front", "winding-ccw" };
            for (uint32_t m = 1; m <= 3; m++) {
                int hits = 0;
                BOOL ok = trace(ps[@"move_prim"], move, r, m, got, nil, nil) && trace(ps[@"still_prim"], s, r, m, want, nil, nil) && same(got, want, &hits, modes[m - 1]);
                check(modes[m - 1], ok && hits > 20);
            }
        }
        {   /* vanish: nothing outside the time range, everything inside */
            id<MTLAccelerationStructure> v = build(moving_descriptor(MTLMotionBorderModeVanish));
            int before = 0, after = 0, inside = 0;
            rays_at(r, -0.5f, 0);
            BOOL ok = trace(ps[@"move_prim"], v, r, 0, got, nil, nil);
            for (int i = 0; i < RAYS; i++) before += got[i].type != 0;
            rays_at(r, 1.5f, 0);
            ok = ok && trace(ps[@"move_prim"], v, r, 0, got, nil, nil);
            for (int i = 0; i < RAYS; i++) after += got[i].type != 0;
            rays_at(r, 0.5f, 0);
            ok = ok && trace(ps[@"move_prim"], v, r, 0, got, nil, nil);
            for (int i = 0; i < RAYS; i++) inside += got[i].type != 0;
            if (before || after || inside <= 20) printf("vanish: %d before, %d after, %d inside\n", before, after, inside);
            check("vanish", ok && !before && !after && inside > 20);
        }
        {   /* a transformation matrix on moving triangles: keyframes shifted by -1 in y, the matrix puts them back */
            MTLPrimitiveAccelerationStructureDescriptor *d = moving_descriptor(MTLMotionBorderModeClamp);
            MTLPackedFloat4x3 m;
            memset(&m, 0, sizeof m);
            m.columns[0].x = m.columns[1].y = m.columns[2].z = 1;
            m.columns[3].y = 1;
            for (MTLAccelerationStructureMotionTriangleGeometryDescriptor *g in d.geometryDescriptors) {
                id<MTLBuffer> vb = g.vertexBuffers[0].buffer;
                if (g.vertexFormat == MTLAttributeFormatHalf3) for (__fp16 *p = vb.contents; (char *)p < (char *)vb.contents + vb.length; p += 3) p[1] -= 1;
                else for (float *p = vb.contents; (char *)p < (char *)vb.contents + vb.length; p += 3) p[1] -= 1;
                g.transformationMatrixBuffer = bytes(&m, sizeof m);
            }
            id<MTLAccelerationStructure> a = build(d), s = still(0.25f);
            rays_at(r, 0.25f, 0);
            int hits = 0;
            BOOL ok = trace(ps[@"move_prim"], a, r, 0, got, nil, nil) && trace(ps[@"still_prim"], s, r, 0, want, nil, nil) && same(got, want, &hits, "transform");
            check("transform", ok && hits > 20);
        }
        {   /* instance options over moving triangles: winding, no culling, forced non-opaque */
            id<MTLAccelerationStructure> s = still(0.25f);
            const MTLAccelerationStructureInstanceOptions options[] = { MTLAccelerationStructureInstanceOptionTriangleFrontFacingWindingCounterClockwise,
                                                                        MTLAccelerationStructureInstanceOptionDisableTriangleCulling };
            const char *names[] = { "instance-ccw", "instance-no-cull" };
            for (int k = 0; k < 2; k++) {
                id<MTLAccelerationStructure> ts = instanced(s, options[k]), tm = instanced(move, options[k]);
                rays_at(r, 0.25f, 5);
                int hits = 0;
                BOOL ok = YES;
                for (uint32_t m = 1; m <= 2; m++)   /* back and front culling */
                    ok = ok && trace(ps[@"move_inst"], tm, r, m, got, move ? @[ move ] : nil, nil) && trace(ps[@"still_inst"], ts, r, m, want, s ? @[ s ] : nil, nil) &&
                         same(got, want, &hits, names[k]);
                check(names[k], ok && hits > 20);
            }
        }
        {   /* non-opaque moving triangles go to the intersection function, as still ones do */
            id<MTLIntersectionFunctionTable> ts = nil, tm = nil;
            id<MTLComputePipelineState> ps_s = with_function(lib, @"still_ift", @"keep_low", &ts), ps_m = with_function(lib, @"move_ift", @"keep_low_moving", &tm);
            opaque_geometry = NO;
            id<MTLAccelerationStructure> s = still(0.25f), m = build(moving_descriptor(MTLMotionBorderModeClamp));
            opaque_geometry = YES;
            rays_at(r, 0.25f, 0);
            int hits = 0, kept = 0, all = 0;
            BOOL ok = trace(ps_m, m, r, 0, got, nil, tm) && trace(ps_s, s, r, 0, want, nil, ts) && same(got, want, &hits, "function");
            for (int i = 0; ok && i < RAYS; i++) kept += got[i].type == 1 && got[i].u < 0.4f;
            ok = ok && trace(ps[@"move_prim"], m, r, 0, got, nil, nil);   /* without a table: every hit */
            for (int i = 0; ok && i < RAYS; i++) all += got[i].type == 1;
            if (ok && !(kept == hits && all > hits)) printf("function: %d hits, %d under the limit, %d without a table\n", hits, kept, all);
            check("function", ok && hits > 10 && kept == hits && all > hits);
        }
        {   /* the motion structure instanced, moved up by 5 */
            id<MTLAccelerationStructure> s = still(0.75f), ts = instanced(s, 0), tm = instanced(move, 0);
            rays_at(r, 0.75f, 5);
            int hits = 0;
            BOOL ok = trace(ps[@"move_inst"], tm, r, 0, got, move ? @[ move ] : nil, nil) && trace(ps[@"still_inst"], ts, r, 0, want, s ? @[ s ] : nil, nil) &&
                      same(got, want, &hits, "instanced");
            check("instanced", ok && hits > 20);
        }
        {   /* a copy reads its own keyframes, not the source's */
            id<MTLAccelerationStructure> a = build(moving_descriptor(MTLMotionBorderModeClamp)), s = still(0.25f);
            id<MTLAccelerationStructure> copy = a ? [dev newAccelerationStructureWithSize:a.size] : nil;
            if (copy) {
                id<MTLCommandBuffer> cb = [queue commandBuffer];
                id<MTLAccelerationStructureCommandEncoder> ae = [cb accelerationStructureCommandEncoder];
                [ae copyAccelerationStructure:a toAccelerationStructure:copy];
                [ae endEncoding]; [cb commit]; [cb waitUntilCompleted];
            }
            a = nil;
            id<MTLAccelerationStructure> other = build(moving_descriptor(MTLMotionBorderModeVanish));   /* reuse the freed memory */
            rays_at(r, 0.25f, 0);
            int hits = 0;
            BOOL ok = other && trace(ps[@"move_prim"], copy, r, 0, got, nil, nil) && trace(ps[@"still_prim"], s, r, 0, want, nil, nil) && same(got, want, &hits, "copy");
            check("copy", ok && hits > 20);
        }
        for (NSString *name in @[ @"still_curve", @"move_curve" ]) {
            id<MTLFunction> f = [lib newFunctionWithName:name];
            ps[name] = f ? [dev newComputePipelineStateWithFunction:f error:&e] : nil;
            if (!ps[name]) printf("%s: %s\n", name.UTF8String, e.localizedDescription.UTF8String);
        }
        {
            id<MTLAccelerationStructure> mc = moving_curve();
            const float ct[] = { 0, 0.25f, 0.75f, 1.5f };
            const char *names[] = { "curve-t0", "curve-t0.25", "curve-t0.75", "curve-clamp" };
            for (int k = 0; k < 4; k++) {
                id<MTLAccelerationStructure> s = still_curve(ct[k] > 1 ? 1 : ct[k]);
                rays_at(r, ct[k], 0);
                int hits = 0;
                BOOL ok = trace(ps[@"move_curve"], mc, r, 0, got, nil, nil) && trace(ps[@"still_curve"], s, r, 0, want, nil, nil) && same(got, want, &hits, names[k]);
                check(names[k], ok && hits > 8);
            }
        }
        {   /* moving bounding boxes: the function sees the box where the ray's time puts it */
            id<MTLIntersectionFunctionTable> table = nil;
            id<MTLComputePipelineState> p = with_function(lib, @"move_box", @"square", &table);
            id<MTLAccelerationStructure> clamped = moving_box(MTLMotionBorderModeClamp), vanishing = moving_box(MTLMotionBorderModeVanish);
            const float bt[] = { 0, 0.5f, 1, 1.5f, -0.5f, 1.5f };
            const char *names[] = { "box-t0", "box-t0.5", "box-t1", "box-clamp", "box-vanish-before", "box-vanish-after" };
            for (int k = 0; k < 6; k++) {
                const BOOL vanish = k >= 4;
                rays_at(r, bt[k], 0);
                BOOL ok = trace(p, vanish ? vanishing : clamped, r, 0, got, nil, table);
                const float left = 4 * (bt[k] < 0 ? 0 : bt[k] > 1 ? 1 : bt[k]);
                int hits = 0, bad = 0;
                for (int i = 0; ok && i < RAYS; i++) {
                    const BOOL in = !vanish && r[i].ox >= left && r[i].ox <= left + 1 && r[i].oy >= 0 && r[i].oy <= 1;
                    hits += got[i].type != 0;
                    if ((got[i].type == 2) != in || (in && fabsf(got[i].distance - fabsf(r[i].oz)) > 1e-3f)) bad++;
                }
                if (bad) printf("%s: %d rays wrong, %d hits\n", names[k], bad, hits);
                check(names[k], ok && !bad && (vanish ? !hits : hits > 20));
            }
        }
        printf("NVGMETAL_MOTION %s %d/%d\n", passed == total ? "PASS" : "FAIL", passed, total);
    }
    return passed == total ? 0 : 1;
}
