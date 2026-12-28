/* SPDX-License-Identifier: GPL-3.0-only */
/* GPU probe of NVGMetal's emulated motion blur (nvg_rt.h: NVG_AS_GEOM_MOTION_TRIANGLES, mathlib/motion_rt.c): keyframed
 * triangles traced at several times must give what a static structure built at the interpolated positions gives
 * (distance, barycentrics, facing, primitive, geometry), which the hardware intersects; moving curves against static
 * curves the same way; moving bounding boxes through an intersection function that reads the ray's time; moving
 * instances against a static instance structure with the transforms of that time. Usage:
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
/* over instances: which one was hit (index + 1, user id << 8) */
#define INST_BODY(intersect)                                                                              \
    "  ray r(float3(in[i].ox, in[i].oy, in[i].oz), float3(0.0f, 0.0f, in[i].dz), 0.001f, 20.0f);\n"      \
    "  if (mode == 1) s.set_triangle_cull_mode(triangle_cull_mode::back);\n"                             \
    "  if (mode == 2) s.set_triangle_cull_mode(triangle_cull_mode::front);\n"                            \
    "  uint mask = mode == 4 ? 1u : 0xffu;\n"                                                            \
    "  auto h = " intersect ";\n"                                                                         \
    "  bool t = h.type == intersection_type::triangle;\n"                                                \
    "  o[i].type = uint(h.type); o[i].distance = t ? h.distance : 0.0f;\n"                               \
    "  o[i].u = t ? h.triangle_barycentric_coord.x : 0.0f; o[i].v = t ? h.triangle_barycentric_coord.y : 0.0f;\n" \
    "  o[i].front = t && h.triangle_front_facing ? 1u : 0u;\n"                                           \
    "  o[i].prim = t ? h.primitive_id : 0u; o[i].geom = t ? h.geometry_id : 0u;\n"                       \
    "  o[i].pad = t ? h.instance_id + 1u + (h.user_instance_id << 8) : 0u; }\n"
/* world space data: the two matrices of the hit instance */
#define WORLD_BODY(intersect)                                                                             \
    "  ray r(float3(in[i].ox, in[i].oy, in[i].oz), float3(0.0f, 0.0f, in[i].dz), 0.001f, 20.0f);\n"      \
    "  auto h = " intersect ";\n"                                                                         \
    "  bool t = h.type == intersection_type::triangle;\n"                                                \
    "  o[i].type = uint(h.type); o[i].distance = t ? h.distance : 0.0f;\n"                               \
    "  o[i].u = t ? h.world_to_object_transform[3].x + 3.0f * h.object_to_world_transform[0].y : 0.0f;\n" \
    "  o[i].v = t ? h.world_to_object_transform[1].x + 3.0f * h.object_to_world_transform[3].x : 0.0f;\n" \
    "  o[i].front = 0u; o[i].prim = 0u; o[i].geom = 0u; o[i].pad = 0u; }\n"
/* [[primitive_data]] of the hit */
#define DATA_BODY(intersect)                                                                              \
    "  ray r(float3(in[i].ox, in[i].oy, in[i].oz), float3(0.0f, 0.0f, in[i].dz), 0.001f, 20.0f);\n"      \
    "  auto h = " intersect ";\n"                                                                         \
    "  bool t = h.type == intersection_type::triangle;\n"                                                \
    "  o[i].type = uint(h.type); o[i].distance = t ? h.distance : 0.0f; o[i].u = 0.0f; o[i].v = 0.0f;\n" \
    "  o[i].front = 0u; o[i].prim = 0u; o[i].geom = 0u; o[i].pad = t ? *(const device uint *)h.primitive_data : 0u; }\n"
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
    "kernel void sinst" ARGS("instance_acceleration_structure")
    "  intersector<triangle_data, instancing> s;\n" INST_BODY("s.intersect(r, a, mask)")
    "kernel void minst" ARGS("acceleration_structure<instancing, instance_motion>")
    "  intersector<triangle_data, instancing, instance_motion> s;\n" INST_BODY("s.intersect(r, a, mask, in[i].time)")
    "kernel void mboth" ARGS("acceleration_structure<instancing, primitive_motion, instance_motion>")
    "  intersector<triangle_data, instancing, primitive_motion, instance_motion> s;\n" INST_BODY("s.intersect(r, a, mask, in[i].time)")
    "kernel void sworld" ARGS("instance_acceleration_structure")
    "  intersector<triangle_data, instancing, world_space_data> s;\n" WORLD_BODY("s.intersect(r, a, 0xffu)")
    "kernel void mworld" ARGS("acceleration_structure<instancing, instance_motion>")
    "  intersector<triangle_data, instancing, instance_motion, world_space_data> s;\n" WORLD_BODY("s.intersect(r, a, 0xffu, in[i].time)")
    "kernel void sdata" ARGS("instance_acceleration_structure")
    "  intersector<triangle_data, instancing> s;\n" DATA_BODY("s.intersect(r, a)")
    "kernel void mdata" ARGS("acceleration_structure<instancing, primitive_motion, instance_motion>")
    "  intersector<triangle_data, instancing, primitive_motion, instance_motion> s;\n" DATA_BODY("s.intersect(r, a, 0xffu, in[i].time)")
    "[[intersection(triangle, triangle_data, instancing)]] bool keep_low_inst(float2 b [[barycentric_coord]], uint id [[instance_id]]) {\n"
    "  return b.x < 0.4f && id < 8; }\n"
    "[[intersection(triangle, triangle_data, instancing, instance_motion)]] bool keep_low_minst(float2 b [[barycentric_coord]], uint id [[instance_id]]) {\n"
    "  return b.x < 0.4f && id < 8; }\n"
    "kernel void sinst_ift" ARGS_F("instance_acceleration_structure", "intersection_function_table<triangle_data, instancing>")
    "  intersector<triangle_data, instancing> s;\n" INST_BODY("s.intersect(r, a, mask, f)")
    "kernel void minst_ift" ARGS_F("acceleration_structure<instancing, instance_motion>", "intersection_function_table<triangle_data, instancing, instance_motion>")
    "  intersector<triangle_data, instancing, instance_motion> s;\n" INST_BODY("s.intersect(r, a, mask, in[i].time, f)")
    "kernel void sinst_curve" ARGS("instance_acceleration_structure")
    "  intersector<curve_data, instancing> s; s.assume_geometry_type(geometry_type::curve);\n" CURVE_BODY("s.intersect(r, a)")
    "kernel void minst_curve" ARGS("acceleration_structure<instancing, instance_motion>")
    "  intersector<curve_data, instancing, instance_motion> s; s.assume_geometry_type(geometry_type::curve);\n" CURVE_BODY("s.intersect(r, a, 0xffu, in[i].time)")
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
static BOOL opaque_geometry = YES, primitive_data = NO;
/* a word per triangle: geometry 0 {100, 101}, geometry 1 {200} */
static void attach_data(MTLAccelerationStructureGeometryDescriptor *g0, MTLAccelerationStructureGeometryDescriptor *g1)
{
    static const uint32_t words[2][2] = { { 100, 101 }, { 200, 0 } };
    MTLAccelerationStructureGeometryDescriptor *g[2] = { g0, g1 };
    for (int i = 0; primitive_data && i < 2; i++) {
        g[i].primitiveDataBuffer = [dev newBufferWithBytes:words[i] length:8 options:MTLResourceStorageModeShared];
        g[i].primitiveDataStride = g[i].primitiveDataElementSize = 4;
    }
}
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
    attach_data(g0, g1);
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
    attach_data(g0, g1);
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

/* moving instances: 0 still (one transform), 1 turning and stretching over three, 2 sliding under them over two with
 * counterclockwise winding, from 0.25 to 0.75 and not there before */
#define NI 3
static const int inst_keys[NI] = { 1, 3, 2 };
static const float inst_start[NI] = { 0, 0, 0.25f }, inst_end[NI] = { 1, 1, 0.75f };
static const uint32_t inst_user[NI] = { 7, 8, 9 }, inst_mask[NI] = { 1, 3, 2 };
static MTLPackedFloat4x3 matrix(float angle, float sx, float tx, float ty, float tz)
{
    MTLPackedFloat4x3 m;
    memset(&m, 0, sizeof m);
    m.columns[0].x = cosf(angle) * sx; m.columns[0].y = sinf(angle) * sx;
    m.columns[1].x = -sinf(angle); m.columns[1].y = cosf(angle);
    m.columns[2].z = 1;
    m.columns[3].x = tx; m.columns[3].y = ty; m.columns[3].z = tz;
    return m;
}
static MTLPackedFloat4x3 key_of(int i, int k)
{
    if (i == 0) return matrix(0, 1, 0, 5, 0);
    if (i == 1) return k == 0 ? matrix(0, 1, 1, 5, 0.5f) : k == 1 ? matrix(0.05f, 0.9f, 2, 5, -0.5f) : matrix(-0.08f, 1.1f, 3, 5.1f, 0.7f);
    return k == 0 ? matrix(0, 1, 6, 5, 0.3f) : matrix(0.04f, 1, -1, 5, -0.8f);
}
static BOOL parts_at(int i, float time, MTLPackedFloat4x3 *out);
/* instance i at the ray's time; NO: not there (before its start, for the vanishing one) */
static BOOL instance_at(int i, float time, MTLPackedFloat4x3 *out)
{
    if (i == 2 && time < inst_start[i]) return NO;
    if (inst_keys[i] == 1) { *out = key_of(i, 0); return YES; }
    float t = (time - inst_start[i]) / (inst_end[i] - inst_start[i]);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const float pos = t * (inst_keys[i] - 1);
    const int k = pos >= inst_keys[i] - 2 ? inst_keys[i] - 2 : (int)pos;
    const MTLPackedFloat4x3 a = key_of(i, k), b = key_of(i, k + 1);
    const float *fa = (const float *)&a, *fb = (const float *)&b;
    float *o = (float *)out;
    for (int j = 0; j < 12; j++) o[j] = fa[j] + (fb[j] - fa[j]) * (pos - k);
    return YES;
}

static BOOL (*scene_at)(int, float, MTLPackedFloat4x3 *);   /* NULL: instance_at */
static id<MTLAccelerationStructure> still_scene(id<MTLAccelerationStructure> blas, float time)
{
    if (!blas) return nil;
    MTLAccelerationStructureUserIDInstanceDescriptor d[NI];
    memset(d, 0, sizeof d);
    for (int i = 0; i < NI; i++) {
        d[i].mask = (scene_at ? scene_at : instance_at)(i, time, &d[i].transformationMatrix) ? inst_mask[i] : 0;
        d[i].options = i == 2 ? MTLAccelerationStructureInstanceOptionTriangleFrontFacingWindingCounterClockwise : 0;
        d[i].userID = inst_user[i];
    }
    MTLInstanceAccelerationStructureDescriptor *a = [MTLInstanceAccelerationStructureDescriptor descriptor];
    a.instancedAccelerationStructures = @[ blas ];
    a.instanceCount = NI;
    a.instanceDescriptorType = MTLAccelerationStructureInstanceDescriptorTypeUserID;
    a.instanceDescriptorStride = sizeof d[0];
    a.instanceDescriptorBuffer = bytes(d, sizeof d);
    return build(a);
}

static id<MTLBuffer> motion_transforms(uint32_t first[NI])
{
    MTLPackedFloat4x3 m[8];
    uint32_t n = 0;
    for (int i = 0; i < NI; i++) { first[i] = n; for (int k = 0; k < inst_keys[i]; k++) m[n++] = key_of(i, k); }
    return bytes(m, n * sizeof m[0]);
}

static MTLInstanceAccelerationStructureDescriptor *moving_scene(id<MTLAccelerationStructure> blas)
{
    MTLAccelerationStructureMotionInstanceDescriptor d[NI];
    uint32_t first[NI];
    id<MTLBuffer> transforms = motion_transforms(first);
    memset(d, 0, sizeof d);
    for (int i = 0; i < NI; i++) {
        d[i].mask = inst_mask[i];
        d[i].options = i == 2 ? MTLAccelerationStructureInstanceOptionTriangleFrontFacingWindingCounterClockwise : 0;
        d[i].userID = inst_user[i];
        d[i].motionTransformsStartIndex = first[i]; d[i].motionTransformsCount = inst_keys[i];
        d[i].motionStartTime = inst_start[i]; d[i].motionEndTime = inst_end[i];
        d[i].motionStartBorderMode = i == 2 ? MTLMotionBorderModeVanish : MTLMotionBorderModeClamp;
        d[i].motionEndBorderMode = MTLMotionBorderModeClamp;
    }
    MTLInstanceAccelerationStructureDescriptor *a = [MTLInstanceAccelerationStructureDescriptor descriptor];
    a.instancedAccelerationStructures = blas ? @[ blas ] : @[];
    a.instanceCount = NI;
    a.instanceDescriptorType = MTLAccelerationStructureInstanceDescriptorTypeMotion;
    a.instanceDescriptorStride = sizeof d[0];
    a.instanceDescriptorBuffer = bytes(d, sizeof d);
    a.motionTransformBuffer = transforms;
    a.motionTransformCount = first[NI - 1] + inst_keys[NI - 1];
    return a;
}

/* the same kind of scene by components: instance i's keys, {scale, shear, pivot, rotation about an axis, translation} */
struct parts { float scale[3], shear[3], pivot[3], q[4], move[3]; };
static struct parts parts_of(int i, int k)
{
    struct parts p = { { 1, 1, 1 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0, 1 }, { 0, 5, 0 } };
    float angle = 0, ax = 0, ay = 0, az = 1;
    if (i == 1) {
        static const float x[3] = { 1, 2, 3 }, z[3] = { 0.5f, -0.5f, 0.7f }, a[3] = { 0, 0.12f, -0.1f };
        p.move[0] = x[k]; p.move[2] = z[k]; angle = a[k];
        p.scale[0] = 1 - 0.1f * k; p.shear[0] = 0.08f * k; p.shear[1] = 0.03f * k; p.pivot[0] = 0.2f * k; p.move[0] -= 0.2f * k;
    } else if (i == 2) {
        p.move[0] = k ? -1 : 6; p.move[2] = k ? -0.8f : 0.3f; p.pivot[1] = -0.5f; p.move[1] = 5.5f;
        angle = k ? 0.15f : -0.05f; ax = 0.6f; ay = 0; az = 0.8f;
    }
    const float s = sinf(angle / 2);
    p.q[0] = ax * s; p.q[1] = ay * s; p.q[2] = az * s; p.q[3] = cosf(angle / 2);
    return p;
}
static MTLPackedFloat4x3 compose(struct parts p)
{
    const float x = p.q[0], y = p.q[1], z = p.q[2], w = p.q[3];
    const float rot[3][3] = { { 1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w) },     /* by rows */
                              { 2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w) },
                              { 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y) } };
    const float lin[3][4] = { { p.scale[0], p.shear[0], p.shear[1], p.pivot[0] },
                              { 0, p.scale[1], p.shear[2], p.pivot[1] },
                              { 0, 0, p.scale[2], p.pivot[2] } };
    float m[12];
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 3; r++)
            m[c * 3 + r] = rot[r][0] * lin[0][c] + rot[r][1] * lin[1][c] + rot[r][2] * lin[2][c] + (c == 3 ? p.move[r] : 0);
    MTLPackedFloat4x3 out;
    memcpy(&out, m, sizeof out);
    return out;
}
/* instance i at the ray's time: everything linear, the rotation at constant angular speed */
static BOOL parts_at(int i, float time, MTLPackedFloat4x3 *out)
{
    if (i == 2 && time < inst_start[i]) return NO;
    if (inst_keys[i] == 1) { *out = compose(parts_of(i, 0)); return YES; }
    float t = (time - inst_start[i]) / (inst_end[i] - inst_start[i]);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const float pos = t * (inst_keys[i] - 1);
    const int k = pos >= inst_keys[i] - 2 ? inst_keys[i] - 2 : (int)pos;
    const float s = pos - k;
    struct parts a = parts_of(i, k), b = parts_of(i, k + 1), m;
    const float *fa = (const float *)&a, *fb = (const float *)&b;
    float *fm = (float *)&m;
    for (int j = 0; j < 16; j++) fm[j] = fa[j] + (fb[j] - fa[j]) * s;
    float d = 0;
    for (int j = 0; j < 4; j++) d += a.q[j] * b.q[j];
    const float th = acosf(d > 1 ? 1 : d);
    for (int j = 0; j < 4; j++)
        m.q[j] = th > 1e-4f ? (sinf((1 - s) * th) * a.q[j] + sinf(s * th) * b.q[j]) / sinf(th) : a.q[j] + (b.q[j] - a.q[j]) * s;
    *out = compose(m);
    return YES;
}

/* the same scene by resource ID, the count in a buffer */
static MTLIndirectInstanceAccelerationStructureDescriptor *indirect_scene(id<MTLAccelerationStructure> blas)
{
    MTLIndirectAccelerationStructureMotionInstanceDescriptor d[NI];
    uint32_t first[NI];
    const uint32_t n = NI;
    id<MTLBuffer> transforms = motion_transforms(first);
    memset(d, 0, sizeof d);
    for (int i = 0; i < NI; i++) {
        d[i].mask = inst_mask[i];
        d[i].options = i == 2 ? MTLAccelerationStructureInstanceOptionTriangleFrontFacingWindingCounterClockwise : 0;
        d[i].userID = inst_user[i];
        d[i].accelerationStructureID = blas.gpuResourceID;
        d[i].motionTransformsStartIndex = first[i]; d[i].motionTransformsCount = inst_keys[i];
        d[i].motionStartTime = inst_start[i]; d[i].motionEndTime = inst_end[i];
        d[i].motionStartBorderMode = i == 2 ? MTLMotionBorderModeVanish : MTLMotionBorderModeClamp;
        d[i].motionEndBorderMode = MTLMotionBorderModeClamp;
    }
    MTLIndirectInstanceAccelerationStructureDescriptor *a = [MTLIndirectInstanceAccelerationStructureDescriptor descriptor];
    a.instanceDescriptorType = MTLAccelerationStructureInstanceDescriptorTypeIndirectMotion;
    a.instanceDescriptorStride = sizeof d[0];
    a.instanceDescriptorBuffer = bytes(d, sizeof d);
    a.instanceCountBuffer = bytes(&n, sizeof n);
    a.maxInstanceCount = NI;
    a.motionTransformBuffer = transforms;
    a.maxMotionTransformCount = first[NI - 1] + inst_keys[NI - 1];
    return a;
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
            a[i].front != b[i].front || a[i].prim != b[i].prim || a[i].geom != b[i].geom || a[i].pad != b[i].pad) {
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
        check("announced", dev.supportsPrimitiveMotionBlur);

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
        for (NSString *name in @[ @"sinst", @"minst", @"mboth", @"sdata", @"mdata", @"sworld", @"mworld", @"sinst_curve", @"minst_curve" ]) {
            id<MTLFunction> f = [lib newFunctionWithName:name];
            ps[name] = f ? [dev newComputePipelineStateWithFunction:f error:&e] : nil;
            if (!ps[name]) printf("%s: %s\n", name.UTF8String, e.localizedDescription.UTF8String);
        }
        {   /* moving instances: at each time, what a static structure with that time's transforms gives */
            id<MTLAccelerationStructure> blas = still(0), scene = build(moving_scene(blas));
            check("instances-build", scene != nil);
            const float it[] = { 0, 0.1f, 0.25f, 0.4f, 0.5f, 0.75f, 0.9f, 1, -0.5f, 1.5f };
            for (int k = 0; k < 10; k++) {
                id<MTLAccelerationStructure> s = still_scene(blas, it[k]);
                rays_at(r, it[k], 5);
                char name[32];
                snprintf(name, sizeof name, "instances-t%g", it[k]);
                int hits = 0;
                BOOL ok = trace(ps[@"minst"], scene, r, 0, got, blas ? @[ blas ] : nil, nil) && trace(ps[@"sinst"], s, r, 0, want, blas ? @[ blas ] : nil, nil) &&
                          same(got, want, &hits, name);
                check(name, ok && hits > 20);
            }
            id<MTLAccelerationStructure> s = still_scene(blas, 0.4f);
            rays_at(r, 0.4f, 5);
            const char *modes[] = { "instances-cull-back", "instances-cull-front", "instances-mask" };
            const uint32_t mode[] = { 1, 2, 4 };
            for (int k = 0; k < 3; k++) {
                int hits = 0;
                BOOL ok = trace(ps[@"minst"], scene, r, mode[k], got, blas ? @[ blas ] : nil, nil) && trace(ps[@"sinst"], s, r, mode[k], want, blas ? @[ blas ] : nil, nil) &&
                          same(got, want, &hits, modes[k]);
                check(modes[k], ok && hits > 20);
            }
            {
                int hits = 0;
                BOOL ok = trace(ps[@"mworld"], scene, r, 0, got, blas ? @[ blas ] : nil, nil) && trace(ps[@"sworld"], s, r, 0, want, blas ? @[ blas ] : nil, nil) &&
                          same(got, want, &hits, "instances-world");
                check("instances-world", ok && hits > 20);
            }
            {
                id<MTLAccelerationStructure> indirect = build(indirect_scene(blas));
                int hits = 0;
                BOOL ok = trace(ps[@"minst"], indirect, r, 0, got, blas ? @[ blas ] : nil, nil) && trace(ps[@"sinst"], s, r, 0, want, blas ? @[ blas ] : nil, nil) &&
                          same(got, want, &hits, "instances-indirect");
                check("instances-indirect", ok && hits > 20);
            }
            {
                id<MTLAccelerationStructure> copy = scene ? [dev newAccelerationStructureWithSize:scene.size] : nil;
                if (copy) {
                    id<MTLCommandBuffer> cb = [queue commandBuffer];
                    id<MTLAccelerationStructureCommandEncoder> ae = [cb accelerationStructureCommandEncoder];
                    [ae copyAccelerationStructure:scene toAccelerationStructure:copy];
                    [ae endEncoding]; [cb commit]; [cb waitUntilCompleted];
                }
                int hits = 0;
                BOOL ok = copy && trace(ps[@"minst"], copy, r, 0, got, blas ? @[ blas ] : nil, nil) && trace(ps[@"sinst"], s, r, 0, want, blas ? @[ blas ] : nil, nil) &&
                          same(got, want, &hits, "instances-copy");
                check("instances-copy", ok && hits > 20);
            }
        }
        if (@available(macos 15.0, *)) {   /* motion transforms by components */
            id<MTLAccelerationStructure> blas = still(0);
            MTLInstanceAccelerationStructureDescriptor *d = moving_scene(blas);
            struct parts keys[8];
            uint32_t n = 0;
            for (int i = 0; i < NI; i++) for (int k = 0; k < inst_keys[i]; k++) keys[n++] = parts_of(i, k);
            _Static_assert(sizeof(struct parts) == sizeof(MTLComponentTransform), "component transform layout");
            d.motionTransformBuffer = bytes(keys, n * sizeof keys[0]);
            d.motionTransformType = MTLTransformTypeComponent;
            d.motionTransformStride = sizeof keys[0];
            id<MTLAccelerationStructure> scene = build(d);
            const float it[] = { 0, 0.25f, 0.4f, 0.6f, 1 };
            for (int k = 0; k < 5; k++) {
                scene_at = parts_at;
                id<MTLAccelerationStructure> s = still_scene(blas, it[k]);
                scene_at = NULL;
                rays_at(r, it[k], 5);
                char name[32];
                snprintf(name, sizeof name, "components-t%g", it[k]);
                int hits = 0;
                BOOL ok = trace(ps[@"minst"], scene, r, 0, got, blas ? @[ blas ] : nil, nil) && trace(ps[@"sinst"], s, r, 0, want, blas ? @[ blas ] : nil, nil) &&
                          same(got, want, &hits, name);
                check(name, ok && hits > 20);
            }
        }
        {   /* moving triangles inside moving instances */
            id<MTLAccelerationStructure> scene = build(moving_scene(move));
            const float it[] = { 0.25f, 0.6f };
            const char *names[] = { "both-t0.25", "both-t0.6" };
            for (int k = 0; k < 2; k++) {
                id<MTLAccelerationStructure> b = still(it[k]), s = still_scene(b, it[k]);
                rays_at(r, it[k], 5);
                int hits = 0;
                BOOL ok = trace(ps[@"mboth"], scene, r, 0, got, move ? @[ move ] : nil, nil) && trace(ps[@"sinst"], s, r, 0, want, b ? @[ b ] : nil, nil) &&
                          same(got, want, &hits, names[k]);
                check(names[k], ok && hits > 20);
            }
        }
        if (@available(macos 13.0, *)) {   /* primitive data: still and moving instances of moving geometry, instance 2 with its options */
            primitive_data = YES;
            id<MTLAccelerationStructure> m = build(moving_descriptor(MTLMotionBorderModeClamp)), b = still(0.4f);
            primitive_data = NO;
            id<MTLAccelerationStructure> scene = build(moving_scene(m)), s = still_scene(b, 0.4f);
            rays_at(r, 0.4f, 5);
            int hits = 0, second = 0;
            BOOL ok = trace(ps[@"mdata"], scene, r, 0, got, m ? @[ m ] : nil, nil) && trace(ps[@"sdata"], s, r, 0, want, b ? @[ b ] : nil, nil) &&
                      same(got, want, &hits, "instances-data");
            for (int i = 0; ok && i < RAYS; i++) second += got[i].pad == 200;
            if (ok && !second) printf("instances-data: no ray hit the second geometry\n");
            check("instances-data", ok && hits > 20 && second);
        }
        {   /* non-opaque triangles under moving instances go to the function */
            id<MTLIntersectionFunctionTable> ts = nil, tm = nil;
            id<MTLComputePipelineState> ps_s = with_function(lib, @"sinst_ift", @"keep_low_inst", &ts), ps_m = with_function(lib, @"minst_ift", @"keep_low_minst", &tm);
            opaque_geometry = NO;
            id<MTLAccelerationStructure> blas = still(0);
            opaque_geometry = YES;
            id<MTLAccelerationStructure> s = still_scene(blas, 0.4f), m = build(moving_scene(blas));
            rays_at(r, 0.4f, 5);
            int hits = 0;
            BOOL ok = trace(ps_m, m, r, 0, got, blas ? @[ blas ] : nil, tm) && trace(ps_s, s, r, 0, want, blas ? @[ blas ] : nil, ts) &&
                      same(got, want, &hits, "instances-function");
            for (int i = 0; ok && i < RAYS; i++) if (got[i].type == 1 && got[i].u >= 0.4f) ok = NO;
            check("instances-function", ok && hits > 10);
        }
        {   /* curves under moving instances */
            id<MTLAccelerationStructure> blas = still_curve(0), scene = build(moving_scene(blas)), s = still_scene(blas, 0.4f);
            rays_at(r, 0.4f, 5);
            int hits = 0;
            BOOL ok = trace(ps[@"minst_curve"], scene, r, 0, got, blas ? @[ blas ] : nil, nil) && trace(ps[@"sinst_curve"], s, r, 0, want, blas ? @[ blas ] : nil, nil) &&
                      same(got, want, &hits, "instances-curve");
            check("instances-curve", ok && hits > 8);
        }
        printf("NVGMETAL_MOTION %s %d/%d\n", passed == total ? "PASS" : "FAIL", passed, total);
    }
    return passed == total ? 0 : 1;
}
