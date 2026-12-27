/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of native/inproc/rt_probe_cuda_vk.h (phase v of rt_probe: CUDA and Vulkan on the same memory and the same
 * semaphore). The phase itself is the real file; Vulkan, libcuda and the resource marks are stand-ins that keep just
 * enough state for it: the shared buffer's words, and a count of RM connections that goes up and down with the device
 * and the context as it did on the RTX 5050 (25-dic-2026: 46, +44 with the VkDevice, +30 with the CUDA context, and 3
 * that NVIDIA's Vulkan library opens for the first device and keeps for the process). No GPU and no NVIDIA code.
 *   test_rt_probe_cuda_vk same       the second time leaves the count where the first left it
 *   test_rt_probe_cuda_vk leak       every VkDevice leaves one connection more
 *   test_rt_probe_cuda_vk refused2   cuImportExternalMemory fails the second time
 *   test_rt_probe_cuda_vk refused1   it fails the first time: there is no second time
 * The phase's result is this program's exit status; native/tests/test_rt_probe_cuda_vk.sh checks the lines. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

/* ---- what test_rt_probe.c gives the phase ---- */
typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);
static PFN_icd_gipa gipa;
static VkInstance inst;
static PFN_vkGetDeviceProcAddr gdpa;
static uint32_t fam;
static double now_ms(void) { static double t; return t += 0.125; }
static void *(*g_dlopen)(const char *); static void *(*g_dlsym)(void *, const char *); static const char *(*g_dlerror)(void);
#define D(name) PFN_##name name = (PFN_##name)gdpa(dev, #name); if (!name) { printf("RT_PROBE FAIL missing %s\n", #name); return 2; }
static uint32_t mem_type(uint32_t bits, VkMemoryPropertyFlags want_f, VkMemoryPropertyFlags avoid) { (void)want_f; (void)avoid; return bits ? 0 : UINT32_MAX; }
struct buf { VkBuffer b; VkDeviceMemory m; void *map; VkDeviceAddress addr; VkDeviceSize size; };
static int make_buf(VkDevice dev, struct buf *o, VkDeviceSize size, VkBufferUsageFlags usage, int host);
static void free_buf(VkDevice dev, struct buf *o);
static int create_device(const char *const *exts, uint32_t n, const void *features, VkDevice *out, VkResult *res);
static const char k_ptx[] = "stand-in";
static const unsigned char k_sm120_cubin[8] = { 0 };
struct res { int fds, sockets, threads; long long rm_live; double rss_mb; };
static struct res res_mark(const char *label);
static void res_mark_fwd(const char *label) { (void)res_mark(label); }

#include "rt_probe_cuda_vk.h"

/* ---- the stand-ins ---- */
#define H(type, id) ((type)(uintptr_t)(id))
enum { WORDS = 1024, HOST_BUFFER = 0x10, SHARED_BUFFER = 0x20 };
static struct {
    int scenario;                      /* 0 same, 1 leak, 2 refused2, 3 refused1 */
    int devices_made, devices, contexts, host_maps, once, leaked;
    int copy_src, copy_dst;            /* the copy the command buffer holds */
    uint32_t shared[WORDS], host[WORDS];
} w;
static struct res res_mark(const char *label) {
    struct res r = { 29 + 3 * w.devices + 15 * w.contexts, 5 + 9 * w.contexts, 3 + 5 * w.devices + 3 * w.contexts,
                     46 + 3 * w.once + 44 * w.devices + 30 * w.contexts + w.host_maps + w.leaked, 480.0 };
    printf("RES %s fds=%d sockets=%d rm_live=%lld threads=%d rss_mb=%.1f\n", label, r.fds, r.sockets, r.rm_live, r.threads, r.rss_mb);
    return r;
}
static int create_device(const char *const *exts, uint32_t n, const void *features, VkDevice *out, VkResult *res) {
    (void)exts; (void)features;
    w.devices_made++; w.devices++; w.once = 1;
    *out = H(VkDevice, 0x1000 + w.devices_made); *res = VK_SUCCESS;
    printf("vkCreateDevice(%u extensions) -> 0 in 98.9 ms\n", n);
    return 1;
}
static int make_buf(VkDevice dev, struct buf *o, VkDeviceSize size, VkBufferUsageFlags usage, int host) {
    (void)dev; (void)usage;
    if (!host || size != sizeof w.host) return 2;
    memset(o, 0, sizeof *o); o->b = H(VkBuffer, HOST_BUFFER); o->m = H(VkDeviceMemory, HOST_BUFFER); o->map = w.host; o->size = size; w.host_maps++;
    return 0;
}
static void free_buf(VkDevice dev, struct buf *o) { (void)dev; if (o->map) w.host_maps--; memset(o, 0, sizeof *o); }

static VKAPI_ATTR void VKAPI_CALL f_GetDeviceQueue(VkDevice d, uint32_t f, uint32_t i, VkQueue *q) { (void)d; (void)f; (void)i; *q = H(VkQueue, 0x2000); }
static VKAPI_ATTR VkResult VKAPI_CALL f_CreateCommandPool(VkDevice d, const VkCommandPoolCreateInfo *c, const VkAllocationCallbacks *a, VkCommandPool *p) { (void)d; (void)c; (void)a; *p = H(VkCommandPool, 0x30); return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL f_AllocateCommandBuffers(VkDevice d, const VkCommandBufferAllocateInfo *c, VkCommandBuffer *b) { (void)d; (void)c; *b = H(VkCommandBuffer, 0x3000); return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL f_BeginCommandBuffer(VkCommandBuffer b, const VkCommandBufferBeginInfo *i) { (void)b; (void)i; w.copy_src = w.copy_dst = 0; return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL f_EndCommandBuffer(VkCommandBuffer b) { (void)b; return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL f_ResetCommandBuffer(VkCommandBuffer b, VkCommandBufferResetFlags f) { (void)b; (void)f; w.copy_src = w.copy_dst = 0; return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL f_CmdCopyBuffer(VkCommandBuffer b, VkBuffer s, VkBuffer d, uint32_t n, const VkBufferCopy *r) {
    (void)b; (void)n; (void)r; w.copy_src = (int)(uintptr_t)s; w.copy_dst = (int)(uintptr_t)d;
}
static VKAPI_ATTR VkResult VKAPI_CALL f_CreateBuffer(VkDevice d, const VkBufferCreateInfo *c, const VkAllocationCallbacks *a, VkBuffer *b) { (void)d; (void)c; (void)a; *b = H(VkBuffer, SHARED_BUFFER); return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL f_GetBufferMemoryRequirements(VkDevice d, VkBuffer b, VkMemoryRequirements *r) { (void)d; (void)b; r->size = 4096; r->alignment = 4096; r->memoryTypeBits = 1; }
static VKAPI_ATTR VkResult VKAPI_CALL f_AllocateMemory(VkDevice d, const VkMemoryAllocateInfo *c, const VkAllocationCallbacks *a, VkDeviceMemory *m) { (void)d; (void)c; (void)a; *m = H(VkDeviceMemory, SHARED_BUFFER); return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL f_BindBufferMemory(VkDevice d, VkBuffer b, VkDeviceMemory m, VkDeviceSize o) { (void)d; (void)b; (void)m; (void)o; return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL f_GetMemoryFdKHR(VkDevice d, const VkMemoryGetFdInfoKHR *i, int *fd) { (void)d; (void)i; *fd = 67; return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL f_CreateSemaphore(VkDevice d, const VkSemaphoreCreateInfo *c, const VkAllocationCallbacks *a, VkSemaphore *s) { (void)d; (void)c; (void)a; *s = H(VkSemaphore, 0x40); return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL f_GetSemaphoreFdKHR(VkDevice d, const VkSemaphoreGetFdInfoKHR *i, int *fd) { (void)d; (void)i; *fd = 67; return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL f_DestroySemaphore(VkDevice d, VkSemaphore s, const VkAllocationCallbacks *a) { (void)d; (void)s; (void)a; }
static VKAPI_ATTR void VKAPI_CALL f_DestroyBuffer(VkDevice d, VkBuffer b, const VkAllocationCallbacks *a) { (void)d; (void)b; (void)a; }
static VKAPI_ATTR void VKAPI_CALL f_FreeMemory(VkDevice d, VkDeviceMemory m, const VkAllocationCallbacks *a) { (void)d; (void)m; (void)a; }
static VKAPI_ATTR void VKAPI_CALL f_DestroyCommandPool(VkDevice d, VkCommandPool p, const VkAllocationCallbacks *a) { (void)d; (void)p; (void)a; }
static VKAPI_ATTR void VKAPI_CALL f_DestroyDevice(VkDevice d, const VkAllocationCallbacks *a) { (void)d; (void)a; w.devices--; if (w.scenario == 1) w.leaked++; }
static VKAPI_ATTR VkResult VKAPI_CALL f_CreateFence(VkDevice d, const VkFenceCreateInfo *c, const VkAllocationCallbacks *a, VkFence *f) { (void)d; (void)c; (void)a; *f = H(VkFence, 0x50); return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL f_QueueSubmit(VkQueue q, uint32_t n, const VkSubmitInfo *s, VkFence f) {
    (void)q; (void)n; (void)s; (void)f;
    if (w.copy_src == SHARED_BUFFER && w.copy_dst == HOST_BUFFER) memcpy(w.host, w.shared, sizeof w.host);
    if (w.copy_src == HOST_BUFFER && w.copy_dst == SHARED_BUFFER) memcpy(w.shared, w.host, sizeof w.shared);
    return VK_SUCCESS;
}
static VKAPI_ATTR VkResult VKAPI_CALL f_WaitForFences(VkDevice d, uint32_t n, const VkFence *f, VkBool32 all, uint64_t t) { (void)d; (void)n; (void)f; (void)all; (void)t; return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL f_DestroyFence(VkDevice d, VkFence f, const VkAllocationCallbacks *a) { (void)d; (void)f; (void)a; }

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL f_gdpa(VkDevice d, const char *name) {
    (void)d;
#define V(n) if (!strcmp(name, "vk" #n)) return (PFN_vkVoidFunction)f_##n;
    V(GetDeviceQueue) V(CreateCommandPool) V(AllocateCommandBuffers) V(BeginCommandBuffer) V(EndCommandBuffer) V(ResetCommandBuffer) V(CmdCopyBuffer)
    V(CreateBuffer) V(GetBufferMemoryRequirements) V(AllocateMemory) V(BindBufferMemory) V(GetMemoryFdKHR) V(CreateSemaphore) V(GetSemaphoreFdKHR)
    V(DestroySemaphore) V(DestroyBuffer) V(FreeMemory) V(DestroyCommandPool) V(DestroyDevice) V(CreateFence) V(QueueSubmit) V(WaitForFences) V(DestroyFence)
#undef V
    return NULL;
}
static PFN_vkVoidFunction f_gipa(VkInstance i, const char *name) { (void)i; return strcmp(name, "vkGetDeviceProcAddr") ? NULL : (PFN_vkVoidFunction)f_gdpa; }

typedef unsigned long long dptr;
static int c_Init(unsigned f) { (void)f; return 0; }
static int c_DeviceGet(int *d, int n) { (void)n; *d = 0; return 0; }
static int c_PrimaryCtxRetain(void **c, int d) { (void)d; w.contexts++; *c = &w; return 0; }
static int c_PrimaryCtxRelease(int d) { (void)d; w.contexts--; return 0; }
static int c_Pointer(void *p) { (void)p; return 0; }                                   /* cuCtxSetCurrent, cuModuleUnload, cuDestroyExternal* */
static int c_ModuleLoadData(void **m, const void *image) { (void)image; *m = &w; return 0; }
static int c_ModuleGetFunction(void **f, void *m, const char *name) { (void)m; (void)name; *f = &w; return 0; }
static int c_GetErrorName(int e, const char **n) { (void)e; *n = "CUDA_ERROR_UNKNOWN"; return 0; }
static int c_LaunchKernel(void *f, unsigned gx, unsigned gy, unsigned gz, unsigned bx, unsigned by, unsigned bz, unsigned sh, void *st, void **params, void **extra) {
    (void)f; (void)gx; (void)gy; (void)gz; (void)bx; (void)by; (void)bz; (void)sh; (void)st; (void)extra;
    const uint32_t base = *(const uint32_t *)params[1];
    for (uint32_t i = 0; i < WORDS; i++) w.shared[i] = i ^ base;                        /* what the nvg_store kernel writes */
    return 0;
}
static int c_MemcpyDtoH(void *dst, dptr src, size_t n) { (void)src; if (n > sizeof w.shared) return 1; memcpy(dst, w.shared, n); return 0; }
static int c_Void(void) { return 0; }
static int c_ImportExternalMemory(void **x, const struct v_memdesc *m) {
    if (m->type != 1 || m->handle.fd != 67 || m->size != 4096) return 1;
    if ((w.scenario == 2 && w.devices_made == 2) || w.scenario == 3) return 999;
    *x = &w; return 0;
}
static int c_MappedBuffer(dptr *d, void *x, const struct v_bufdesc *b) { (void)x; if (b->size != sizeof w.shared) return 1; *d = 0x333000000ull; return 0; }
static int c_ImportExternalSemaphore(void **x, const struct v_semdesc *s) { if (s->type != 1 || s->handle.fd != 67) return 1; *x = &w; return 0; }
static int c_SemaphoresAsync(const void **x, const struct v_semparams *p, unsigned n, void *stream) { (void)x; (void)p; (void)stream; return n == 1 ? 0 : 1; }

static void *f_dlopen(const char *name) { return strcmp(name, "libcuda.so.1") ? NULL : (void *)&w; }
static const char *f_dlerror(void) { return "stand-in"; }
static void *f_dlsym(void *h, const char *name) {
    (void)h;
#define C(n, f) if (!strcmp(name, #n)) return (void *)(uintptr_t)f;
    C(cuInit, c_Init) C(cuDeviceGet, c_DeviceGet) C(cuDevicePrimaryCtxRetain, c_PrimaryCtxRetain) C(cuDevicePrimaryCtxRelease_v2, c_PrimaryCtxRelease)
    C(cuCtxSetCurrent, c_Pointer) C(cuModuleLoadData, c_ModuleLoadData) C(cuModuleGetFunction, c_ModuleGetFunction) C(cuModuleUnload, c_Pointer)
    C(cuGetErrorName, c_GetErrorName) C(cuLaunchKernel, c_LaunchKernel) C(cuMemcpyDtoH_v2, c_MemcpyDtoH) C(cuCtxSynchronize, c_Void)
    C(cuImportExternalMemory, c_ImportExternalMemory) C(cuExternalMemoryGetMappedBuffer, c_MappedBuffer) C(cuDestroyExternalMemory, c_Pointer)
    C(cuImportExternalSemaphore, c_ImportExternalSemaphore) C(cuSignalExternalSemaphoresAsync, c_SemaphoresAsync)
    C(cuWaitExternalSemaphoresAsync, c_SemaphoresAsync) C(cuDestroyExternalSemaphore, c_Pointer)
#undef C
    return NULL;
}

int main(int argc, char **argv) {
    static const char *const names[] = { "same", "leak", "refused2", "refused1" };
    w.scenario = -1;
    for (int i = 0; i < 4; i++) if (argc == 2 && !strcmp(argv[1], names[i])) w.scenario = i;
    if (w.scenario < 0) { fprintf(stderr, "usage: %s same|leak|refused2|refused1\n", argv[0]); return 64; }
    gipa = f_gipa; g_dlopen = f_dlopen; g_dlsym = f_dlsym; g_dlerror = f_dlerror; inst = H(VkInstance, 0x1); fam = 0;
    res_mark_fwd("after_cuda_api");
    int rc = cuda_vk_phase();
    res_mark_fwd("done");
    printf("RT_PROBE DONE rc=%d\n", rc);
    return rc;
}
