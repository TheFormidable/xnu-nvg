/* GPU check of CUDA IPC through libcuda.dylib, with two native processes: this one fills device memory with a kernel
 * and exports it (cuIpcGetMemHandle); a second copy of itself, started with the handle, opens it
 * (cuIpcOpenMemHandle), reads the memory and checks every word by CPU. */
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "nvg_store_image.h"
extern char **environ;
typedef unsigned long long dptr;
typedef struct { char reserved[64]; } ipc_handle;
int cuInit(unsigned); int cuDeviceGet(int *, int); int cuDeviceGetAttribute(int *, int, int); int cuDevicePrimaryCtxRetain(void **, int); int cuDevicePrimaryCtxRelease_v2(int);
int cuCtxSetCurrent(void *); int cuCtxSynchronize(void); int cuModuleLoadData(void **, const void *); int cuModuleGetFunction(void **, void *, const char *);
int cuModuleUnload(void *); int cuMemAlloc_v2(dptr *, size_t); int cuMemFree_v2(dptr); int cuMemcpyDtoH_v2(void *, dptr, size_t);
int cuGetErrorName(int, const char **); int cuIpcGetMemHandle(ipc_handle *, dptr); int cuIpcOpenMemHandle_v2(dptr *, ipc_handle, unsigned); int cuIpcCloseMemHandle(dptr);
int cuLaunchKernel(void *, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, void *, void **, void **);
#define CU(call) do { int e_ = (call); if (e_) { const char *n_ = "?"; cuGetErrorName(e_, &n_); printf("CUDA_DYLIB_IPC %s REFUSED %s = %d (%s)\n", who, #call, e_, n_); return 4; } } while (0)
enum { N = 1024 };
static const uint32_t BASE = 0x1bc00000u;
static int child(const char *hex)
{
    const char *who = "importer"; ipc_handle h; int dev = -1, good = 0; void *ctx = NULL; dptr d = 0; static uint32_t words[N];
    if (strlen(hex) != 128) { printf("CUDA_DYLIB_IPC importer FAIL handle text\n"); return 2; }
    for (int i = 0; i < 64; i++) { unsigned v = 0; sscanf(hex + 2 * i, "%2x", &v); h.reserved[i] = (char)v; }
    CU(cuInit(0)); CU(cuDeviceGet(&dev, 0)); CU(cuDevicePrimaryCtxRetain(&ctx, dev)); CU(cuCtxSetCurrent(ctx));
    CU(cuIpcOpenMemHandle_v2(&d, h, 1 /* CU_IPC_HANDLE_LAZY_ENABLE_PEER_ACCESS */)); CU(cuMemcpyDtoH_v2(words, d, sizeof words));
    for (uint32_t i = 0; i < N; i++) good += words[i] == (i ^ BASE);
    CU(cuIpcCloseMemHandle(d)); CU(cuCtxSetCurrent(NULL)); CU(cuDevicePrimaryCtxRelease_v2(dev));
    printf("CUDA_DYLIB_IPC importer %s words %d/%d read from the other process's memory\n", good == N ? "PASS" : "FAIL", good, N);
    return good != N;
}
int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc > 2 && !strcmp(argv[1], "import")) return child(argv[2]);
    const char *who = "exporter"; int dev = -1, st = -1; void *ctx = NULL, *mod = NULL, *fn = NULL; dptr d = 0; uint32_t base = BASE; void *params[2] = { &d, &base };
    ipc_handle h; char hex[129]; pid_t pid = 0;
    int ma = 0, mi = 0;
    CU(cuInit(0)); CU(cuDeviceGet(&dev, 0)); CU(cuDevicePrimaryCtxRetain(&ctx, dev)); CU(cuCtxSetCurrent(ctx));
    CU(cuDeviceGetAttribute(&ma, 75 /* COMPUTE_CAPABILITY_MAJOR */, dev)); CU(cuDeviceGetAttribute(&mi, 76 /* _MINOR */, dev));
    CU(cuModuleLoadData(&mod, nvg_store_image(ma, mi, NULL))); CU(cuModuleGetFunction(&fn, mod, "nvg_store")); CU(cuMemAlloc_v2(&d, N * 4));
    CU(cuLaunchKernel(fn, 4, 1, 1, 256, 1, 1, 0, NULL, params, NULL)); CU(cuCtxSynchronize());
    memset(&h, 0, sizeof h); CU(cuIpcGetMemHandle(&h, d));
    for (int i = 0; i < 64; i++) snprintf(hex + 2 * i, 3, "%02x", (unsigned char)h.reserved[i]);
    char *av[] = { argv[0], "import", hex, NULL };
    if (posix_spawn(&pid, argv[0], NULL, NULL, av, environ)) { printf("CUDA_DYLIB_IPC exporter FAIL posix_spawn\n"); return 2; }
    if (waitpid(pid, &st, 0) != pid) st = -1;
    CU(cuMemFree_v2(d)); CU(cuModuleUnload(mod)); CU(cuCtxSetCurrent(NULL)); CU(cuDevicePrimaryCtxRelease_v2(dev));
    const int ok = WIFEXITED(st) && !WEXITSTATUS(st);
    printf("CUDA_DYLIB_IPC %s exporter and importer (importer status %d)\n", ok ? "PASS" : "FAIL", WIFEXITED(st) ? WEXITSTATUS(st) : -1);
    return !ok;
}
