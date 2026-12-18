// GPU check of the CUDA build chain on macOS: this file is compiled by clang (-x cuda) against the toolkit tree
// native/cuda/build_cuda_dylib.sh assembles, its device code packed by NVIDIA's libnvfatbin and registered with
// NVIDIA's CUDA runtime (libcudart.dylib) like any CUDA program; the kernel's result is checked by CPU.
#include <cuda_runtime.h>
#include <cstdio>
#include <cmath>
#include <vector>
template <typename T> __global__ void axpy(T a, const T *x, T *y, int n)
{
    int i = blockIdx.x * blockDim.x + threadIdx.x;
    if (i < n) y[i] = a * x[i] + sqrt(y[i]);
}
#define RT(call) do { cudaError_t e_ = (call); if (e_ != cudaSuccess) { printf("CUDA_SDK_GPU REFUSED %s = %d (%s)\n", #call, (int)e_, cudaGetErrorString(e_)); return 4; } } while (0)
int main()
{
    const int n = 1 << 20; std::vector<float> x(n), y(n), r(n); float *dx = nullptr, *dy = nullptr; int bad = 0;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    for (int i = 0; i < n; i++) { x[i] = (float)(i % 977) * 0.25f; y[i] = (float)(i % 331); }
    RT(cudaMalloc(&dx, n * sizeof(float))); RT(cudaMalloc(&dy, n * sizeof(float)));
    RT(cudaMemcpy(dx, x.data(), n * sizeof(float), cudaMemcpyHostToDevice)); RT(cudaMemcpy(dy, y.data(), n * sizeof(float), cudaMemcpyHostToDevice));
    axpy<float><<<(n + 255) / 256, 256>>>(3.0f, dx, dy, n);
    RT(cudaGetLastError()); RT(cudaDeviceSynchronize());
    RT(cudaMemcpy(r.data(), dy, n * sizeof(float), cudaMemcpyDeviceToHost));
    for (int i = 0; i < n; i++) if (std::fabs(r[i] - (3.0f * x[i] + std::sqrt(y[i]))) > 1e-3f) bad++;
    RT(cudaFree(dx)); RT(cudaFree(dy));
    printf("CUDA_SDK_GPU %s kernel compiled by clang on this Mac, %d of %d values right\n", bad ? "FAIL" : "PASS", n - bad, n);
    return bad != 0;
}
