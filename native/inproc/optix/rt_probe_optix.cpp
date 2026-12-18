/* OptiX device programs of rt_probe's phase o: one orthographic ray per pixel along +z; the payload says what it met.
 * Built to PTX in the cloud by gen_optix_ptx.sh (clang's NVPTX back end, no CUDA toolkit); the PTX is rt_probe_optix_ptx.h. */
#include "device_shim.h"
#include <optix_device.h>
struct Params { unsigned long long out; unsigned w, h; OptixTraversableHandle gas; };
/* OptiX wants its launch parameters in constant memory (__constant__ with the CUDA toolkit). clang has no spelling
 * for that on a C++ object, so gen_optix_ptx.sh moves this one symbol from .global to .const in the PTX text. */
extern "C" { Params params; }
extern "C" void __raygen__rg() {
  const uint3 idx = optixGetLaunchIndex();
  float3 o = { (idx.x + 0.5f) / params.w * 2.f - 1.f, (idx.y + 0.5f) / params.h * 2.f - 1.f, -1.f };
  float3 d = { 0.f, 0.f, 1.f };
  unsigned p0 = 0;
  optixTrace(params.gas, o, d, 0.f, 1e16f, 0.f, OptixVisibilityMask(255), OPTIX_RAY_FLAG_NONE, 0, 1, 0, p0);
  ((unsigned *)params.out)[idx.y * params.w + idx.x] = p0;
}
extern "C" void __miss__ms() { optixSetPayload_0(1u); }
extern "C" void __closesthit__ch() { optixSetPayload_0(0x100u + optixGetPrimitiveIndex()); }
