/* Minimal stand-ins for what the CUDA toolkit headers give OptiX device code (no toolkit in this build). */
#define __forceinline__ __attribute__((always_inline)) inline
#define __device__
#define __host__
#define __inline__ inline
#include <stddef.h>
#include <stdint.h>
struct float2 { float x, y; }; struct float3 { float x, y, z; }; struct float4 { float x, y, z, w; };
struct uint2 { unsigned x, y; }; struct uint3 { unsigned x, y, z; }; struct uint4 { unsigned x, y, z, w; };
struct int2 { int x, y; }; struct int3 { int x, y, z; };
static __forceinline__ float2 make_float2(float x, float y) { float2 r = { x, y }; return r; }
static __forceinline__ float3 make_float3(float x, float y, float z) { float3 r = { x, y, z }; return r; }
static __forceinline__ float4 make_float4(float x, float y, float z, float w) { float4 r = { x, y, z, w }; return r; }
static __forceinline__ uint3 make_uint3(unsigned x, unsigned y, unsigned z) { uint3 r = { x, y, z }; return r; }
static __forceinline__ uint2 make_uint2(unsigned x, unsigned y) { uint2 r = { x, y }; return r; }
#define __align__(n) __attribute__((aligned(n)))
static __forceinline__ float sqrtf(float x) { return __builtin_sqrtf(x); }
static __forceinline__ float sqrt(float x) { return __builtin_sqrtf(x); }
static __forceinline__ float floorf(float x) { return __builtin_floorf(x); }
static __forceinline__ float __fdividef(float a, float b) { return a / b; }
static __forceinline__ float fminf(float a, float b) { return a < b ? a : b; }
static __forceinline__ float min(float a, float b) { return a < b ? a : b; }
static __forceinline__ float max(float a, float b) { return a > b ? a : b; }
static __forceinline__ unsigned __float_as_uint(float f) { return __builtin_bit_cast(unsigned, f); }
static __forceinline__ float __uint_as_float(unsigned u) { return __builtin_bit_cast(float, u); }
static __forceinline__ int __float_as_int(float f) { return __builtin_bit_cast(int, f); }
static __forceinline__ float __int_as_float(int u) { return __builtin_bit_cast(float, u); }
