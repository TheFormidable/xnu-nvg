/* GPU check of libcudart.dylib (NVIDIA's CUDA runtime, libcudart.so.12, behind trampolines) from a native program:
 * device memory through the runtime API, filled by the GPU, copied back and checked by CPU. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
int cudaGetDeviceCount(int *); int cudaRuntimeGetVersion(int *); int cudaDriverGetVersion(int *); int cudaSetDevice(int);
int cudaMalloc(void **, size_t); int cudaFree(void *); int cudaMemset(void *, int, size_t); int cudaMemcpy(void *, const void *, size_t, int);
int cudaMemGetInfo(size_t *, size_t *); int cudaDeviceSynchronize(void); const char *cudaGetErrorName(int);
int cudaStreamCreate(void **); int cudaStreamDestroy(void *); int cudaMemcpyAsync(void *, const void *, size_t, int, void *); int cudaStreamSynchronize(void *);
int cudaMallocHost(void **, size_t); int cudaFreeHost(void *);
#define RT(call) do { int e_ = (call); if (e_) { printf("CUDART_DYLIB_GPU REFUSED %s = %d (%s)\n", #call, e_, cudaGetErrorName(e_)); return 4; } } while (0)
int main(void)
{
    enum { N = 1 << 20 }; int n = 0, rtv = 0, drv = 0, good = 0, good2 = 0; void *d = NULL, *d2 = NULL, *st = NULL, *pin = NULL; size_t fr = 0, tot = 0; static unsigned char back[N];
    setvbuf(stdout, NULL, _IOLBF, 0);
    RT(cudaGetDeviceCount(&n)); RT(cudaRuntimeGetVersion(&rtv)); RT(cudaDriverGetVersion(&drv)); RT(cudaSetDevice(0)); RT(cudaMemGetInfo(&fr, &tot));
    printf("libcudart.dylib: runtime %d, driver %d, %d device(s), %zu of %zu MiB free\n", rtv, drv, n, fr >> 20, tot >> 20);
    RT(cudaMalloc(&d, N)); RT(cudaMalloc(&d2, N)); RT(cudaMemset(d, 0x5a, N)); RT(cudaMemcpy(d2, d, N, 3 /* cudaMemcpyDeviceToDevice */));
    RT(cudaMemcpy(back, d2, N, 2 /* cudaMemcpyDeviceToHost */)); RT(cudaDeviceSynchronize());
    for (int i = 0; i < N; i++) good += back[i] == 0x5a;
    RT(cudaStreamCreate(&st)); RT(cudaMallocHost(&pin, N)); memset(pin, 0, N);
    for (int i = 0; i < N; i++) back[i] = (unsigned char)(i * 7 + 3);
    RT(cudaMemcpy(d, back, N, 1 /* cudaMemcpyHostToDevice */)); RT(cudaMemcpyAsync(pin, d, N, 2, st)); RT(cudaStreamSynchronize(st));
    for (int i = 0; i < N; i++) good2 += ((unsigned char *)pin)[i] == (unsigned char)(i * 7 + 3);
    RT(cudaFreeHost(pin)); RT(cudaStreamDestroy(st)); RT(cudaFree(d)); RT(cudaFree(d2));
    const int ok = n >= 1 && good == N && good2 == N;
    printf("CUDART_DYLIB_GPU %s memset+copies %d/%d, host->device->pinned (async) %d/%d\n", ok ? "PASS" : "FAIL", good, N, good2, N);
    return !ok;
}
