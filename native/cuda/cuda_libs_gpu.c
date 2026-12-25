/* GPU check of the rest of the toolkit's dylibs from a native program: cuda_libs_gpu LIB, one library per process, LIB =
 * curand | cufft | cusparse | cusolver | npp | nvjpeg | cudnn | cupti. Each result is checked by CPU. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <cuda_runtime.h>
#include <curand.h>
#include <cufft.h>
#include <cusparse.h>
#include <cusolverDn.h>
#include <npp.h>
#include <nvjpeg.h>
#include <cudnn.h>
#include "compat/nvg_cupti_cuda12.h"   /* <cupti.h>, also when it is CUPTI 13 over this CUDA 12.9 */
static const char *lib;
#define OK(call) do { long e_ = (long)(call); if (e_) { printf("CUDA_LIBS %s FAIL %s = %ld\n", lib, #call, e_); exit(4); } } while (0)
#define CHECK(c) do { if (!(c)) { printf("CUDA_LIBS %s FAIL check: %s\n", lib, #c); exit(5); } } while (0)
static void *dev(const void *host, size_t n) { void *d; OK(cudaMalloc(&d, n)); if (host) OK(cudaMemcpy(d, host, n, cudaMemcpyHostToDevice)); return d; }
static void back(void *host, const void *d, size_t n) { OK(cudaMemcpy(host, d, n, cudaMemcpyDeviceToHost)); }

static void curand(void)
{
    enum { N = 1 << 20 }; static float h[N]; float *d = dev(NULL, sizeof h); curandGenerator_t g;
    OK(curandCreateGenerator(&g, CURAND_RNG_PSEUDO_DEFAULT)); OK(curandSetPseudoRandomGeneratorSeed(g, 1234ULL));
    OK(curandGenerateUniform(g, d, N)); back(h, d, sizeof h);
    double s = 0; for (int i = 0; i < N; i++) { CHECK(h[i] > 0.0f && h[i] <= 1.0f); s += h[i]; }
    CHECK(fabs(s / N - 0.5) < 0.005); OK(curandDestroyGenerator(g));
}
static void cufft(void)
{
    enum { N = 1024 }; static cufftComplex in[N], out[N];
    for (int i = 0; i < N; i++) { in[i].x = (float)sin(0.1 * i); in[i].y = 0; }
    cufftComplex *d = dev(in, sizeof in); cufftHandle p;
    OK(cufftPlan1d(&p, N, CUFFT_C2C, 1)); OK(cufftExecC2C(p, d, d, CUFFT_FORWARD)); OK(cufftExecC2C(p, d, d, CUFFT_INVERSE)); back(out, d, sizeof out);
    for (int i = 0; i < N; i++) CHECK(fabsf(out[i].x / N - in[i].x) < 1e-4f);
    OK(cufftDestroy(p));
}
static void cusparse(void)
{
    enum { N = 256 }; static int row[N + 1], col[N]; static float val[N], x[N], y[N];
    for (int i = 0; i < N; i++) { row[i] = i; col[i] = i; val[i] = 2.0f; x[i] = (float)i; } row[N] = N;
    int *dr = dev(row, sizeof row), *dc = dev(col, sizeof col); float *dv = dev(val, sizeof val), *dx = dev(x, sizeof x), *dy = dev(y, sizeof y);
    cusparseHandle_t h; cusparseSpMatDescr_t A; cusparseDnVecDescr_t X, Y; const float one = 1, zero = 0; size_t n = 0;
    OK(cusparseCreate(&h));
    OK(cusparseCreateCsr(&A, N, N, N, dr, dc, dv, CUSPARSE_INDEX_32I, CUSPARSE_INDEX_32I, CUSPARSE_INDEX_BASE_ZERO, CUDA_R_32F));
    OK(cusparseCreateDnVec(&X, N, dx, CUDA_R_32F)); OK(cusparseCreateDnVec(&Y, N, dy, CUDA_R_32F));
    OK(cusparseSpMV_bufferSize(h, CUSPARSE_OPERATION_NON_TRANSPOSE, &one, A, X, &zero, Y, CUDA_R_32F, CUSPARSE_SPMV_ALG_DEFAULT, &n));
    void *buf = dev(NULL, n ? n : 4);
    OK(cusparseSpMV(h, CUSPARSE_OPERATION_NON_TRANSPOSE, &one, A, X, &zero, Y, CUDA_R_32F, CUSPARSE_SPMV_ALG_DEFAULT, buf));
    back(y, dy, sizeof y); for (int i = 0; i < N; i++) CHECK(y[i] == 2.0f * (float)i);
    OK(cusparseDestroy(h));
}
static void cusolver(void)
{
    enum { N = 64 }; static float a[N * N], l[N * N]; int lwork = 0, info = -1;
    for (int i = 0; i < N; i++) for (int j = 0; j < N; j++) a[i + j * N] = (i == j ? (float)N : 0) + 1.0f / (float)(1 + i + j);
    float *da = dev(a, sizeof a); int *di = dev(&info, sizeof info); cusolverDnHandle_t h;
    OK(cusolverDnCreate(&h)); OK(cusolverDnSpotrf_bufferSize(h, CUBLAS_FILL_MODE_LOWER, N, da, N, &lwork));
    float *w = dev(NULL, (size_t)lwork * sizeof(float));
    OK(cusolverDnSpotrf(h, CUBLAS_FILL_MODE_LOWER, N, da, N, w, lwork, di)); back(l, da, sizeof l); back(&info, di, sizeof info);
    CHECK(info == 0);
    for (int i = 0; i < N; i++) for (int j = 0; j <= i; j++) {
        double s = 0; for (int k = 0; k <= j; k++) s += (double)l[i + k * N] * l[j + k * N];
        CHECK(fabs(s - a[i + j * N]) < 1e-3);
    }
    OK(cusolverDnDestroy(h));
}
static void npp(void)
{
    enum { N = 4096 }; static float x[N]; float sum = 0;
    for (int i = 0; i < N; i++) x[i] = 1.0f;
    float *d = dev(x, sizeof x), *r = dev(NULL, sizeof sum);
    NppStreamContext c; memset(&c, 0, sizeof c); struct cudaDeviceProp p; OK(cudaGetDeviceProperties(&p, 0));
    c.nMultiProcessorCount = p.multiProcessorCount; c.nMaxThreadsPerBlock = p.maxThreadsPerBlock;
    c.nMaxThreadsPerMultiProcessor = p.maxThreadsPerMultiProcessor; c.nSharedMemPerBlock = (int)p.sharedMemPerBlock;
    c.nCudaDevAttrComputeCapabilityMajor = p.major; c.nCudaDevAttrComputeCapabilityMinor = p.minor;
    size_t n = 0; OK(nppsSumGetBufferSize_32f_Ctx(N, &n, c));
    Npp8u *b = dev(NULL, n); OK(nppsSum_32f_Ctx(d, N, r, b, c)); back(&sum, r, sizeof sum);
    CHECK(sum == (float)N);
}
static void nvjpeg(void)
{
    enum { W = 64, H = 64 }; static unsigned char in[W * H * 3], out[W * H * 3], jpg[1 << 16]; size_t len = sizeof jpg;
    memset(in, 128, sizeof in);
    nvjpegHandle_t h; nvjpegEncoderState_t es; nvjpegEncoderParams_t ep; nvjpegJpegState_t st;
    OK(nvjpegCreateSimple(&h)); OK(nvjpegEncoderStateCreate(h, &es, NULL)); OK(nvjpegEncoderParamsCreate(h, &ep, NULL));
    OK(nvjpegEncoderParamsSetSamplingFactors(ep, NVJPEG_CSS_444, NULL));
    nvjpegImage_t img; memset(&img, 0, sizeof img); img.channel[0] = dev(in, sizeof in); img.pitch[0] = W * 3;
    OK(nvjpegEncodeImage(h, es, ep, &img, NVJPEG_INPUT_RGBI, W, H, NULL));
    OK(nvjpegEncodeRetrieveBitstream(h, es, jpg, &len, NULL)); CHECK(len > 100 && jpg[0] == 0xff && jpg[1] == 0xd8);
    nvjpegImage_t o; memset(&o, 0, sizeof o); o.channel[0] = dev(NULL, sizeof out); o.pitch[0] = W * 3;
    OK(nvjpegJpegStateCreate(h, &st)); OK(nvjpegDecode(h, st, jpg, len, NVJPEG_OUTPUT_RGBI, &o, NULL));
    OK(cudaDeviceSynchronize()); back(out, o.channel[0], sizeof out);
    for (int i = 0; i < W * H * 3; i++) CHECK(abs(out[i] - 128) <= 3);
    OK(nvjpegDestroy(h));
}
static void cudnn(void)
{
    enum { N = 4096 }; static float x[N], y[N];
    for (int i = 0; i < N; i++) x[i] = (float)(i - N / 2);
    float *dx = dev(x, sizeof x), *dy = dev(NULL, sizeof y); const float one = 1, zero = 0;
    cudnnHandle_t h; cudnnTensorDescriptor_t t; cudnnActivationDescriptor_t a;
    printf("cuDNN %zu\n", cudnnGetVersion());
    OK(cudnnCreate(&h)); OK(cudnnCreateTensorDescriptor(&t)); OK(cudnnSetTensor4dDescriptor(t, CUDNN_TENSOR_NCHW, CUDNN_DATA_FLOAT, 1, 1, 64, 64));
    OK(cudnnCreateActivationDescriptor(&a)); OK(cudnnSetActivationDescriptor(a, CUDNN_ACTIVATION_RELU, CUDNN_NOT_PROPAGATE_NAN, 0));
    OK(cudnnActivationForward(h, a, &one, t, dx, &zero, t, dy)); back(y, dy, sizeof y);
    for (int i = 0; i < N; i++) CHECK(y[i] == (x[i] > 0 ? x[i] : 0));
    OK(cudnnDestroy(h));
}
static int copies;
static void CUPTIAPI give(uint8_t **buf, size_t *size, size_t *max) { *size = 1 << 16; *buf = aligned_alloc(8, *size); *max = 0; }
static void CUPTIAPI take(CUcontext c, uint32_t stream, uint8_t *buf, size_t size, size_t valid)
{
    CUpti_Activity *r = NULL; (void)c; (void)stream; (void)size;
    while (cuptiActivityGetNextRecord(buf, valid, &r) == CUPTI_SUCCESS) if (r->kind == CUPTI_ACTIVITY_KIND_MEMCPY) copies++;
    free(buf);
}
static void cupti(void)
{
    static float x[1 << 16];
    OK(cuptiActivityRegisterCallbacks(give, take)); OK(cuptiActivityEnable(CUPTI_ACTIVITY_KIND_MEMCPY));
    float *d = dev(x, sizeof x); back(x, d, sizeof x); OK(cudaDeviceSynchronize());
    /* say where it breaks: the asynchronous error CUPTI kept, and whether records arrived anyway */
    const char *m = "?"; CUptiResult last = cuptiGetLastError(); cuptiGetResultString(last, &m); printf("CUPTI last error before flush: %d %s\n", (int)last, m);
    CUptiResult flush = cuptiActivityFlushAll(1); cuptiGetResultString(flush, &m); printf("CUPTI forced flush: %d %s, memcpy records %d\n", (int)flush, m, copies);
    /* and NVIDIA's own answer to whether this release of CUPTI supports this card: one older than a chip does not name
     * it (12.9.79 and the GB207 of the RTX 5050: on that card it answers 0, and 13.0.85 answers 1), and then the
     * CUPTI_ERROR_INVALID_DEVICE above is what follows (docs/CUDA-UVM.md) */
    uint32_t api = 0; int ord = 0, by_capability = -1, this_card = -1; struct cudaDeviceProp p; CUdevice cu;
    OK(cuptiGetVersion(&api)); OK(cudaGetDevice(&ord)); OK(cudaGetDeviceProperties(&p, ord)); OK(cuDeviceGet(&cu, ord));
    CUptiResult rc = cuptiComputeCapabilitySupported(p.major, p.minor, &by_capability), rd = cuptiDeviceSupported(cu, &this_card);
    printf("CUPTI api %u (headers %d) on %s, compute capability %d.%d: that capability supported %d (rc %d), this card supported %d (rc %d)\n",
           (unsigned)api, (int)CUPTI_API_VERSION, p.name, p.major, p.minor, by_capability, (int)rc, this_card, (int)rd);
    if (rd == CUPTI_SUCCESS && !this_card) { printf("CUDA_LIBS cupti FAIL this release of CUPTI does not support this card\n"); exit(6); }
    OK(flush); CHECK(copies == 2);
}
int main(int argc, char **argv)
{
    static const struct { const char *n; void (*f)(void); } t[] = { { "curand", curand }, { "cufft", cufft }, { "cusparse", cusparse },
        { "cusolver", cusolver }, { "npp", npp }, { "nvjpeg", nvjpeg }, { "cudnn", cudnn }, { "cupti", cupti } };
    setvbuf(stdout, NULL, _IOLBF, 0);
    for (unsigned i = 0; argc == 2 && i < sizeof t / sizeof *t; i++)
        if (!strcmp(argv[1], t[i].n)) { lib = t[i].n; t[i].f(); printf("CUDA_LIBS %s PASS\n", lib); return 0; }
    fprintf(stderr, "uso: cuda_libs_gpu curand|cufft|cusparse|cusolver|npp|nvjpeg|cudnn|cupti\n"); return 2;
}
