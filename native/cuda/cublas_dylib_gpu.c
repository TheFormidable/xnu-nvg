/* GPU check of libcublas.dylib (NVIDIA's cuBLAS, libcublas.so.12 + libcublasLt.so.12, behind trampolines) from a
 * native program: SGEMM, SAXPY and SDOT on the GPU, each compared with the same operation done by CPU. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
int cudaMalloc(void **, size_t); int cudaFree(void *); int cudaMemcpy(void *, const void *, size_t, int); int cudaDeviceSynchronize(void);
const char *cudaGetErrorName(int);
int cublasCreate_v2(void **); int cublasDestroy_v2(void *); int cublasGetVersion_v2(void *, int *);
int cublasSgemm_v2(void *, int, int, int, int, int, const float *, const float *, int, const float *, int, const float *, float *, int);
int cublasSaxpy_v2(void *, int, const float *, const float *, int, float *, int);
int cublasSdot_v2(void *, int, const float *, int, const float *, int, float *);
int cublasDgemm_v2(void *, int, int, int, int, int, const double *, const double *, int, const double *, int, const double *, double *, int);
#define RT(call) do { int e_ = (call); if (e_) { printf("CUBLAS_DYLIB_GPU REFUSED %s = %d (%s)\n", #call, e_, cudaGetErrorName(e_)); return 4; } } while (0)
#define BL(call) do { int e_ = (call); if (e_) { printf("CUBLAS_DYLIB_GPU REFUSED %s = cuBLAS status %d\n", #call, e_); return 4; } } while (0)
enum { M = 192, K = 160, N = 224 };
static float A[M * K], B[K * N], C[M * N], R[M * N], X[M * N], Y[M * N];
static double DA[64 * 64], DB[64 * 64], DC[64 * 64], DR[64 * 64];
int main(void)
{
    void *h = NULL, *dA = NULL, *dB = NULL, *dC = NULL, *dX = NULL; int ver = 0; const float alpha = 1.25f, beta = 0.0f, ax = -0.5f; float dot = 0;
    setvbuf(stdout, NULL, _IOLBF, 0);
    uint32_t s = 12345u;
    for (int i = 0; i < M * K; i++) { s = s * 1664525u + 1013904223u; A[i] = (float)(s >> 8) / 16777216.0f - 0.5f; }
    for (int i = 0; i < K * N; i++) { s = s * 1664525u + 1013904223u; B[i] = (float)(s >> 8) / 16777216.0f - 0.5f; }
    for (int i = 0; i < M * N; i++) { s = s * 1664525u + 1013904223u; X[i] = (float)(s >> 8) / 16777216.0f - 0.5f; }
    for (int i = 0; i < 64 * 64; i++) { s = s * 1664525u + 1013904223u; DA[i] = (double)(s >> 8) / 16777216.0 - 0.5; DB[i] = DA[i] * 0.5 + 0.125; }
    BL(cublasCreate_v2(&h)); BL(cublasGetVersion_v2(h, &ver));
    printf("libcublas.dylib: cuBLAS %d\n", ver);
    RT(cudaMalloc(&dA, sizeof A)); RT(cudaMalloc(&dB, sizeof B)); RT(cudaMalloc(&dC, sizeof C)); RT(cudaMalloc(&dX, sizeof X));
    RT(cudaMemcpy(dA, A, sizeof A, 1)); RT(cudaMemcpy(dB, B, sizeof B, 1)); RT(cudaMemcpy(dX, X, sizeof X, 1));
    /* C = alpha * A * B, column major: A is M x K, B is K x N */
    BL(cublasSgemm_v2(h, 0, 0, M, N, K, &alpha, dA, M, dB, K, &beta, dC, M));
    RT(cudaMemcpy(C, dC, sizeof C, 2));
    double worst = 0; int bad = 0;
    for (int j = 0; j < N; j++) for (int i = 0; i < M; i++) {
        double acc = 0; for (int k = 0; k < K; k++) acc += (double)A[i + k * M] * (double)B[k + j * K];
        R[i + j * M] = (float)(alpha * acc);
        double d = fabs((double)C[i + j * M] - alpha * acc); if (d > worst) worst = d; if (d > 1e-3) bad++;
    }
    /* y = ax * x + y on the SGEMM result, then dot(y, x) */
    BL(cublasSaxpy_v2(h, M * N, &ax, dX, 1, dC, 1)); BL(cublasSdot_v2(h, M * N, dC, 1, dX, 1, &dot));
    RT(cudaMemcpy(Y, dC, sizeof Y, 2));
    double cdot = 0, worst2 = 0; int bad2 = 0;
    for (int i = 0; i < M * N; i++) { double y = (double)R[i] + (double)ax * (double)X[i]; double d = fabs((double)Y[i] - y); if (d > worst2) worst2 = d; if (d > 1e-3) bad2++; cdot += y * (double)X[i]; }
    const int dotok = fabs((double)dot - cdot) <= 1e-2 * (1.0 + fabs(cdot));
    /* double precision */
    void *eA = NULL, *eB = NULL, *eC = NULL; const double da = 1.0, db = 0.0; int bad3 = 0;
    RT(cudaMalloc(&eA, sizeof DA)); RT(cudaMalloc(&eB, sizeof DB)); RT(cudaMalloc(&eC, sizeof DC));
    RT(cudaMemcpy(eA, DA, sizeof DA, 1)); RT(cudaMemcpy(eB, DB, sizeof DB, 1));
    BL(cublasDgemm_v2(h, 0, 0, 64, 64, 64, &da, eA, 64, eB, 64, &db, eC, 64));
    RT(cudaMemcpy(DC, eC, sizeof DC, 2));
    for (int j = 0; j < 64; j++) for (int i = 0; i < 64; i++) { double acc = 0; for (int k = 0; k < 64; k++) acc += DA[i + k * 64] * DB[k + j * 64]; DR[i + j * 64] = acc; if (fabs(DC[i + j * 64] - acc) > 1e-10) bad3++; }
    RT(cudaFree(eA)); RT(cudaFree(eB)); RT(cudaFree(eC));
    RT(cudaFree(dA)); RT(cudaFree(dB)); RT(cudaFree(dC)); RT(cudaFree(dX)); BL(cublasDestroy_v2(h));
    const int ok = !bad && !bad2 && dotok && !bad3;
    printf("CUBLAS_DYLIB_GPU %s sgemm %dx%dx%d max err %.2e (%d bad), saxpy max err %.2e (%d bad), sdot %.4f vs CPU %.4f, dgemm 64 (%d bad)\n",
           ok ? "PASS" : "FAIL", M, K, N, worst, bad, worst2, bad2, (double)dot, cdot, bad3);
    return !ok;
}
