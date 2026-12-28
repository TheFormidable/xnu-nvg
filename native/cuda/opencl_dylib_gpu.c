// SPDX-License-Identifier: GPL-3.0-only
/* OpenCL through libOpenCL.dylib (NVIDIA's ICD loader over NVIDIA's ICD): one GPU, one kernel, every result checked by
 * the CPU. Linked against our libOpenCL, not Apple's OpenCL.framework (only its headers). */
#define CL_TARGET_OPENCL_VERSION 120
#ifdef __APPLE__
#include <OpenCL/opencl.h>
#else
#include <CL/cl.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#define N (1u << 20)
#define CHECK(x) do { cl_int e_ = (x); if (e_ != CL_SUCCESS) { printf("OPENCL_API FAIL linea %d: %s = %d\n", __LINE__, #x, e_); return 1; } } while (0)
static const char *src = "__kernel void f(__global uint *b) { size_t i = get_global_id(0); b[i] = b[i] * 3u + 7u; }";
int main(void)
{
    cl_platform_id p; cl_device_id d; cl_uint n = 0; cl_int err; char name[256] = "", ver[128] = "";
    setvbuf(stdout, NULL, _IONBF, 0);   /* the guest's compiler may end the process without flushing ours */
    CHECK(clGetPlatformIDs(1, &p, &n));
    CHECK(clGetDeviceIDs(p, CL_DEVICE_TYPE_GPU, 1, &d, NULL));
    CHECK(clGetDeviceInfo(d, CL_DEVICE_NAME, sizeof name, name, NULL));
    CHECK(clGetDeviceInfo(d, CL_DEVICE_VERSION, sizeof ver, ver, NULL));
    printf("OPENCL_API device=\"%s\" version=\"%s\"\n", name, ver);
    cl_context c = clCreateContext(NULL, 1, &d, NULL, NULL, &err); CHECK(err);
    cl_command_queue q = clCreateCommandQueue(c, d, 0, &err); CHECK(err);
    cl_program prog = clCreateProgramWithSource(c, 1, &src, NULL, &err); CHECK(err);
    err = clBuildProgram(prog, 1, &d, "", NULL, NULL);
    if (err != CL_SUCCESS) {   /* the compiler's own words */
        static char log[8192];
        clGetProgramBuildInfo(prog, d, CL_PROGRAM_BUILD_LOG, sizeof log - 1, log, NULL);
        printf("OPENCL_API build log: %s\n", log);
    }
    CHECK(err);
    cl_kernel k = clCreateKernel(prog, "f", &err); CHECK(err);
    unsigned *h = malloc(N * sizeof *h);
    if (!h) return 1;
    for (unsigned i = 0; i < N; i++) h[i] = i;
    cl_mem b = clCreateBuffer(c, CL_MEM_READ_WRITE | CL_MEM_COPY_HOST_PTR, N * sizeof *h, h, &err); CHECK(err);
    CHECK(clSetKernelArg(k, 0, sizeof b, &b));
    const size_t g = N;
    CHECK(clEnqueueNDRangeKernel(q, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CHECK(clEnqueueReadBuffer(q, b, CL_TRUE, 0, N * sizeof *h, h, 0, NULL, NULL));
    unsigned bad = 0;
    for (unsigned i = 0; i < N; i++) bad += h[i] != i * 3u + 7u;
    clReleaseMemObject(b); clReleaseKernel(k); clReleaseProgram(prog); clReleaseCommandQueue(q); clReleaseContext(c); free(h);
    printf("OPENCL_API %s kernel %u/%u\n", bad ? "FAIL" : "PASS", N - bad, N);
    return bad != 0;
}
