// SPDX-License-Identifier: Apache-2.0
// What the card does with floating point in code built by the tree's CUDA compiler, next to the CPU doing the same
// arithmetic: how many results are, or are not, the same bits. test_fast_math.sh gpu builds it each way (as it comes,
// -use_fast_math, --fmad=false) and reads the counts. Every input is a normal number. The CPU side is host code,
// which those options leave alone.
#include <cuda_runtime.h>
#include <math.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#define AT int i = blockIdx.x * blockDim.x + threadIdx.x; if (i >= n) return
__global__ void k_sqrt(const float *a, float *o, int n) { AT; o[i] = sqrtf(a[i]); }
__global__ void k_div(const float *a, const float *b, float *o, int n) { AT; o[i] = a[i] / b[i]; }
__global__ void k_fma(const float *a, const float *b, const float *c, float *o, int n) { AT; o[i] = a[i] * b[i] + c[i]; }
__global__ void k_tiny(const float *t, float f, float *o, int n) { AT; o[i] = t[i] * f; }
__global__ void k_kahan(const float *c, float *o, int n, int w) {   // a compensated sum of each row of w
  AT;
  float s = 0.f, e = 0.f;
  for (int j = 0; j < w; ++j) { float y = c[i * w + j] - e; float t = s + y; e = (t - s) - y; s = t; }
  o[i] = s;
}

static bool same(float x, float y) { return std::memcmp(&x, &y, sizeof x) == 0; }
#define OK(call) do { cudaError_t r_ = (call); if (r_ != cudaSuccess) { std::printf("FP_PROBE not measured: %s\n", cudaGetErrorString(r_)); return 4; } } while (0)

int main() {
  const int N = 1 << 20, W = 64, ROWS = N / W, B = 256;
  const float F = 1e-20f;
  std::vector<float> a(N), b(N), c(N), t(N), o(N);
  uint32_t s = 12345u;
  auto next = [&s] { s = s * 1664525u + 1013904223u; return (int) (s >> 8); };   // 0 .. 2^24 - 1
  for (int i = 0; i < N; ++i) {
    a[i] = (float) (next() + 1) * (1000.0f / 16777216.0f);     // 6e-5 .. 1000
    b[i] = (float) (next() + 1) * (3.0f / 16777216.0f);        // 2e-7 .. 3
    c[i] = (float) (next() - (1 << 23)) * (1.0f / 16777216.0f); // -0.5 .. 0.5, in steps of 2^-24
    t[i] = (1.0f + (float) next() * (1.0f / 16777216.0f)) * F;  // 1e-20 .. 2e-20: times F it is a denormal, not zero
  }
  float *da, *db, *dc, *dt, *dout;
  const size_t bytes = N * sizeof(float);
  OK(cudaMalloc(&da, bytes)); OK(cudaMalloc(&db, bytes)); OK(cudaMalloc(&dc, bytes)); OK(cudaMalloc(&dt, bytes)); OK(cudaMalloc(&dout, bytes));
  OK(cudaMemcpy(da, a.data(), bytes, cudaMemcpyHostToDevice)); OK(cudaMemcpy(db, b.data(), bytes, cudaMemcpyHostToDevice));
  OK(cudaMemcpy(dc, c.data(), bytes, cudaMemcpyHostToDevice)); OK(cudaMemcpy(dt, t.data(), bytes, cudaMemcpyHostToDevice));
#define BACK(count) OK(cudaGetLastError()); OK(cudaMemcpy(o.data(), dout, (count) * sizeof(float), cudaMemcpyDeviceToHost))
  const int G = (N + B - 1) / B;

  k_sqrt<<<G, B>>>(da, dout, N); BACK(N);
  int differ = 0;
  for (int i = 0; i < N; ++i) differ += !same(o[i], sqrtf(a[i]));
  std::printf("n %d\nrows %d\nsqrt_differ %d\n", N, ROWS, differ);

  k_div<<<G, B>>>(da, db, dout, N); BACK(N);
  differ = 0;
  for (int i = 0; i < N; ++i) { volatile float q = a[i] / b[i]; differ += !same(o[i], q); }
  std::printf("div_differ %d\n", differ);

  k_fma<<<G, B>>>(da, db, dc, dout, N); BACK(N);
  int fused = 0, apart = 0;
  for (int i = 0; i < N; ++i) {
    volatile float p = a[i] * b[i];   // the product, rounded, and then the sum
    fused += same(o[i], fmaf(a[i], b[i], c[i])); apart += same(o[i], p + c[i]);
  }
  std::printf("fma_fused %d\nfma_apart %d\n", fused, apart);

  k_tiny<<<G, B>>>(dt, F, dout, N); BACK(N);
  int zero = 0, kept = 0;
  for (int i = 0; i < N; ++i) { volatile float p = t[i] * F; zero += o[i] == 0.0f; kept += same(o[i], p); }
  std::printf("tiny_zero %d\ntiny_same %d\n", zero, kept);

  k_kahan<<<(ROWS + B - 1) / B, B>>>(dc, dout, ROWS, W); BACK(ROWS);
  int compensated = 0, plain = 0;
  for (int r = 0; r < ROWS; ++r) {
    volatile float sum = 0.f, e = 0.f, y, u, flat = 0.f;
    for (int j = 0; j < W; ++j) { y = c[r * W + j] - e; u = sum + y; e = (u - sum) - y; sum = u; }
    for (int j = 0; j < W; ++j) flat = flat + c[r * W + j];
    compensated += same(o[r], sum); plain += same(o[r], flat);
  }
  std::printf("kahan_compensated %d\nkahan_plain %d\nFP_PROBE measured\n", compensated, plain);
  return 0;
}
