// The example's device code and the host code that launches it. Plain CUDA: a template kernel, a __device__ function,
// a lambda that runs on the device (nvcc needs --extended-lambda for it) and the CUDA runtime.
#include "kernels.h"
#include <cuda_runtime.h>
#include <cstdio>
template <typename F> __global__ void each(int n, F f)
{
    int i = blockIdx.x * blockDim.x + threadIdx.x;
    if (i < n) f(i);
}
__device__ float root(float v) { return sqrtf(v); }
#define RT(call) do { cudaError_t e_ = (call); if (e_ != cudaSuccess) { snprintf(why, cap, "%s = %d (%s)", #call, (int)e_, cudaGetErrorString(e_)); cudaFree(dx); cudaFree(dy); return (int)e_; } } while (0)
int example_axpy(float a, const float *x, float *y, int n, char *why, size_t cap)
{
    float *dx = nullptr, *dy = nullptr;
    RT(cudaMalloc(&dx, n * sizeof(float))); RT(cudaMalloc(&dy, n * sizeof(float)));
    RT(cudaMemcpy(dx, x, n * sizeof(float), cudaMemcpyHostToDevice)); RT(cudaMemcpy(dy, y, n * sizeof(float), cudaMemcpyHostToDevice));
    each<<<(n + 255) / 256, 256>>>(n, [=] __device__ (int i) { dy[i] = a * dx[i] + root(dy[i]); });
    RT(cudaGetLastError()); RT(cudaDeviceSynchronize());
    RT(cudaMemcpy(y, dy, n * sizeof(float), cudaMemcpyDeviceToHost));
    cudaFree(dx); cudaFree(dy);
    return 0;
}
const char *example_device()
{
    static cudaDeviceProp p; int d = 0;
    if (cudaGetDevice(&d) != cudaSuccess || cudaGetDeviceProperties(&p, d) != cudaSuccess) return "";
    return p.name;
}
