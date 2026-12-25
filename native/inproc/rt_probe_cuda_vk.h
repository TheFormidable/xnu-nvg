/* Phase v of rt_probe: CUDA and Vulkan on the same memory and the same semaphore (the interop a renderer or an
 * encoder uses), both drivers in this process.
 *   memory     a Vulkan buffer exported as an opaque fd, imported with cuImportExternalMemory; a CUDA kernel writes
 *              it and Vulkan copies it out (checked by CPU); then Vulkan writes it and CUDA reads it back
 *   semaphore  a Vulkan semaphore exported as an opaque fd, imported with cuImportExternalSemaphore; CUDA signals
 *              and a Vulkan submit waits on it, then Vulkan signals and CUDA waits
 *   again      all of it a second time in this process (a new VkDevice, a new CUDA context, the same exchanges): the
 *              RM connections left open must be the ones the first time left
 * The first time leaves 3 more than there were (18-dic-2026 on, 620.70.06 and 620.85.02). The run of 25-dic-2026 shows
 * what they are: NVIDIA's Vulkan library allocates 2 MiB and 512 KiB of memory inside vkCreateDevice and 512 KiB more
 * at the first submit, maps the three on the CPU and never asks to free them, not in vkDestroyDevice and not in
 * vkDestroyInstance (two more blocks of 512 KiB that it does not map stay as well). Each CPU mapping holds its own
 * connection until it ends, as its file would on Linux. That is the library's state for the process, not a leak,
 * only if using it again adds nothing: this is what the second time checks. The first time's lines and marks keep
 * their names; the second time's are "RT_PROBE CUDA_VK2 ..." and "RES <mark>_2 ...". */
#include <stdarg.h>
struct v_memdesc { int type; int pad; union { int fd; struct { void *h; const void *n; } win32; const void *sci; } handle; unsigned long long size; unsigned flags; unsigned reserved[16]; };
struct v_bufdesc { unsigned long long offset, size; unsigned flags; unsigned reserved[16]; };
struct v_semdesc { int type; int pad; union { int fd; struct { void *h; const void *n; } win32; const void *sci; } handle; unsigned flags; unsigned reserved[16]; };
struct v_semparams { unsigned long long words[9]; unsigned flags; unsigned reserved[16]; };   /* signal and wait parameters: 72 bytes of unions, all zero for an opaque fd */
_Static_assert(sizeof(struct v_memdesc) == 104 && sizeof(struct v_bufdesc) == 88 && sizeof(struct v_semdesc) == 96 && sizeof(struct v_semparams) == 144, "CUDA external descriptors");

/* a result line under the name of the pass that printed it */
__attribute__((format(printf, 2, 3))) static void vk_say(const char *tag, const char *fmt, ...)
{
    va_list ap; printf("RT_PROBE %s ", tag); va_start(ap, fmt); vprintf(fmt, ap); va_end(ap);
}
static int v_submit(VkDevice dev, VkQueue q, VkCommandBuffer cmd, VkSemaphore wait, VkSemaphore signal, const char *what)
{
    PFN_vkCreateFence cf = (PFN_vkCreateFence)gdpa(dev, "vkCreateFence"); PFN_vkQueueSubmit qs = (PFN_vkQueueSubmit)gdpa(dev, "vkQueueSubmit");
    PFN_vkWaitForFences wf = (PFN_vkWaitForFences)gdpa(dev, "vkWaitForFences"); PFN_vkDestroyFence df = (PFN_vkDestroyFence)gdpa(dev, "vkDestroyFence");
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO }; VkFence f; VkResult r = cf(dev, &fci, NULL, &f);
    VkPipelineStageFlags stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, wait ? 1u : 0u, wait ? &wait : NULL, &stage, 1, &cmd, signal ? 1u : 0u, signal ? &signal : NULL };
    double t0 = now_ms();
    if (r || (r = qs(q, 1, &si, f))) { printf("RT_PROBE UNCERTAIN %s submit %d\n", what, r); fflush(stdout); _exit(3); }
    r = wf(dev, 1, &f, VK_TRUE, 5000000000ull);
    printf("%s: submit -> fence %d in %.2f ms\n", what, r, now_ms() - t0); fflush(stdout);
    if (r) _exit(3);   /* a submit that never ends leaves the queue unknown */
    df(dev, f, NULL);
    return 0;
}
/* again: 0 the first time, 1 the second. end: the resources at the pass's last mark, when it gets that far. */
static int cuda_vk_pass(int again, struct res *end)
{
    const char *const tag = again ? "CUDA_VK2" : "CUDA_VK";
#define SAY(...) vk_say(tag, __VA_ARGS__)
#define MARK(l) res_mark_fwd(again ? l "_2" : l)
    if (!g_dlopen || !g_dlsym) { SAY("FAIL facade without guest dlopen\n"); return 2; }
    static const char *const exts[] = { "VK_KHR_external_memory_fd", "VK_KHR_external_semaphore_fd" };
    VkDevice dev; VkResult r;
    gdpa = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    if (!create_device(exts, 2, NULL, &dev, &r)) { SAY("REFUSED vkCreateDevice %d\n", r); return 4; }
    D(vkGetDeviceQueue) D(vkCreateCommandPool) D(vkAllocateCommandBuffers) D(vkBeginCommandBuffer) D(vkEndCommandBuffer) D(vkCmdCopyBuffer)
    D(vkCreateBuffer) D(vkGetBufferMemoryRequirements) D(vkAllocateMemory) D(vkBindBufferMemory) D(vkGetMemoryFdKHR) D(vkCreateSemaphore)
    D(vkGetSemaphoreFdKHR) D(vkDestroySemaphore) D(vkDestroyBuffer) D(vkFreeMemory) D(vkDestroyCommandPool) D(vkDestroyDevice) D(vkResetCommandBuffer)
    MARK("vk_device_created");
    void *h = g_dlopen("libcuda.so.1");
    if (!h) { SAY("REFUSED dlopen %s\n", g_dlerror ? g_dlerror() : "?"); return 4; }
    typedef unsigned long long dptr;
    typedef int (*f_u)(unsigned); typedef int (*f_dg)(int *, int); typedef int (*f_pr)(void **, int); typedef int (*f_d)(int); typedef int (*f_p)(void *);
    typedef int (*f_ml)(void **, const void *); typedef int (*f_mf)(void **, void *, const char *); typedef int (*f_en)(int, const char **);
    typedef int (*f_lk)(void *, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, void *, void **, void **);
    typedef int (*f_dh)(void *, dptr, size_t); typedef int (*f_v)(void); typedef int (*f_im)(void **, const struct v_memdesc *);
    typedef int (*f_mb)(dptr *, void *, const struct v_bufdesc *); typedef int (*f_is)(void **, const struct v_semdesc *);
    typedef int (*f_sp)(const void **, const struct v_semparams *, unsigned, void *);
#define G(T, n) T n = (T)g_dlsym(h, #n); if (!n) { SAY("FAIL missing %s\n", #n); return 2; }
    G(f_u, cuInit) G(f_dg, cuDeviceGet) G(f_pr, cuDevicePrimaryCtxRetain) G(f_d, cuDevicePrimaryCtxRelease_v2) G(f_p, cuCtxSetCurrent)
    G(f_ml, cuModuleLoadData) G(f_mf, cuModuleGetFunction) G(f_p, cuModuleUnload) G(f_en, cuGetErrorName) G(f_lk, cuLaunchKernel)
    G(f_dh, cuMemcpyDtoH_v2) G(f_v, cuCtxSynchronize) G(f_im, cuImportExternalMemory) G(f_mb, cuExternalMemoryGetMappedBuffer)
    G(f_p, cuDestroyExternalMemory) G(f_is, cuImportExternalSemaphore) G(f_sp, cuSignalExternalSemaphoresAsync) G(f_sp, cuWaitExternalSemaphoresAsync)
    G(f_p, cuDestroyExternalSemaphore)
#undef G
#define CU(call) do { int e_ = (call); if (e_) { const char *n_ = "?"; cuGetErrorName(e_, &n_); \
        SAY("REFUSED %s = %d (%s)\n", #call, e_, n_); fflush(stdout); return 4; } } while (0)
#define TRY(call) do { if (!err) { err = (call); if (err) step = #call; } } while (0)
    int rc = 0, cdev = -1; void *ctx = NULL, *mod = NULL, *fn = NULL;
    CU(cuInit(0)); CU(cuDeviceGet(&cdev, 0)); CU(cuDevicePrimaryCtxRetain(&ctx, cdev)); CU(cuCtxSetCurrent(ctx));
    const int cubin = getenv("NVG_CUDA_CUBIN") && !strcmp(getenv("NVG_CUDA_CUBIN"), "1");
    CU(cuModuleLoadData(&mod, cubin ? (const void *)k_sm120_cubin : (const void *)k_ptx)); CU(cuModuleGetFunction(&fn, mod, "nvg_store"));
    MARK("before_vk_interop");
    enum { N = 1024 }; const VkDeviceSize bytes = N * 4;
    VkQueue q; vkGetDeviceQueue(dev, fam, 0, &q);
    VkCommandPoolCreateInfo cpci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, fam };
    VkCommandPool pool; VkCommandBuffer cmd;
    if (vkCreateCommandPool(dev, &cpci, NULL, &pool)) { SAY("FAIL command pool\n"); return 2; }
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, 0, 1 };
    if (vkAllocateCommandBuffers(dev, &cai, &cmd)) { SAY("FAIL command buffer\n"); return 2; }
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    struct buf host; if (make_buf(dev, &host, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, 1)) { SAY("FAIL host buffer\n"); return 2; }
    /* the shared buffer: device memory exportable as an opaque fd */
    VkExternalMemoryBufferCreateInfo ebi = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, &ebi, 0, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    VkBuffer sb = VK_NULL_HANDLE; VkDeviceMemory sm = VK_NULL_HANDLE; VkMemoryRequirements req; int fd = -1;
    if ((r = vkCreateBuffer(dev, &bi, NULL, &sb))) { SAY("memory REFUSED vkCreateBuffer(exportable) %d\n", r); return 4; }
    vkGetBufferMemoryRequirements(dev, sb, &req);
    VkExportMemoryAllocateInfo emi = { VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &emi, req.size, mem_type(req.memoryTypeBits, 1, 0) };
    if (mai.memoryTypeIndex == UINT32_MAX || (r = vkAllocateMemory(dev, &mai, NULL, &sm)) || (r = vkBindBufferMemory(dev, sb, sm, 0))) { SAY("memory REFUSED exportable allocation %d\n", r); return 4; }
    VkMemoryGetFdInfoKHR gfi = { VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR, NULL, sm, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    if ((r = vkGetMemoryFdKHR(dev, &gfi, &fd)) || fd < 0) { SAY("memory REFUSED vkGetMemoryFdKHR %d fd %d\n", r, fd); return 4; }
    printf("cuda vk: exportable buffer %llu bytes (allocation %llu), fd %d\n", (unsigned long long)bytes, (unsigned long long)req.size, fd);
    void *xm = NULL, *xs = NULL; dptr d = 0;
    {
        int err = 0; const char *step = ""; uint32_t base = 0x5eed0000u; void *params[2] = { &d, &base }; int g1 = 0, g2 = 0; static uint32_t back[N];
        struct v_memdesc md; memset(&md, 0, sizeof md); md.type = 1 /* CU_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD */; md.handle.fd = fd; md.size = req.size;
        struct v_bufdesc bd; memset(&bd, 0, sizeof bd); bd.size = bytes;
        TRY(cuImportExternalMemory(&xm, &md)); TRY(cuExternalMemoryGetMappedBuffer(&d, xm, &bd));
        TRY(cuLaunchKernel(fn, 4, 1, 1, 256, 1, 1, 0, NULL, params, NULL)); TRY(cuCtxSynchronize());
        if (!err) {   /* CUDA wrote: Vulkan copies the shared buffer out and the CPU checks it */
            VkBufferCopy cp = { 0, 0, bytes }; memset(host.map, 0xff, bytes);
            vkBeginCommandBuffer(cmd, &cbi); vkCmdCopyBuffer(cmd, sb, host.b, 1, &cp); vkEndCommandBuffer(cmd);
            v_submit(dev, q, cmd, VK_NULL_HANDLE, VK_NULL_HANDLE, "cuda vk: copy out");
            for (uint32_t i = 0; i < N; i++) g1 += ((uint32_t *)host.map)[i] == (i ^ base);
            /* Vulkan writes: CUDA reads the same memory back */
            for (uint32_t i = 0; i < N; i++) ((uint32_t *)host.map)[i] = i * 2654435761u + 7u;
            vkResetCommandBuffer(cmd, 0); vkBeginCommandBuffer(cmd, &cbi); vkCmdCopyBuffer(cmd, host.b, sb, 1, &cp); vkEndCommandBuffer(cmd);
            v_submit(dev, q, cmd, VK_NULL_HANDLE, VK_NULL_HANDLE, "cuda vk: copy in");
            memset(back, 0, sizeof back); TRY(cuMemcpyDtoH_v2(back, d, sizeof back));
            for (uint32_t i = 0; i < N; i++) g2 += back[i] == i * 2654435761u + 7u;
        }
        if (err) { const char *n_ = "?"; cuGetErrorName(err, &n_); SAY("memory REFUSED %s = %d (%s)\n", step, err, n_); rc = 4; }
        else { const int ok = g1 == N && g2 == N; SAY("memory %s CUDA->Vulkan %d/%d, Vulkan->CUDA %d/%d, device pointer 0x%llx\n", ok ? "PASS" : "FAIL", g1, N, g2, N, d); if (!ok && rc < 1) rc = 1; }
        fflush(stdout);
    }
    MARK("after_vk_memory");
    {
        int err = 0; const char *step = ""; int sfd = -1; VkSemaphore sem = VK_NULL_HANDLE;
        VkExportSemaphoreCreateInfo esi = { VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO, NULL, VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT };
        VkSemaphoreCreateInfo sci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &esi, 0 };
        VkSemaphoreGetFdInfoKHR sgi = { VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR, NULL, VK_NULL_HANDLE, VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT };
        if ((r = vkCreateSemaphore(dev, &sci, NULL, &sem)) || (sgi.semaphore = sem, r = vkGetSemaphoreFdKHR(dev, &sgi, &sfd)) || sfd < 0) {
            SAY("semaphore REFUSED exportable Vulkan semaphore %d fd %d\n", r, sfd); if (rc < 4) rc = 4;
        } else {
            struct v_semdesc sd; memset(&sd, 0, sizeof sd); sd.type = 1 /* CU_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD */; sd.handle.fd = sfd;
            struct v_semparams sp; memset(&sp, 0, sizeof sp); const void *one[1];
            TRY(cuImportExternalSemaphore(&xs, &sd)); one[0] = xs;
            TRY(cuSignalExternalSemaphoresAsync(one, &sp, 1, NULL)); TRY(cuCtxSynchronize());
            if (!err) {   /* Vulkan waits on what CUDA signalled, and signals it again for CUDA */
                VkBufferCopy cp = { 0, 0, bytes };
                vkResetCommandBuffer(cmd, 0); vkBeginCommandBuffer(cmd, &cbi); vkCmdCopyBuffer(cmd, sb, host.b, 1, &cp); vkEndCommandBuffer(cmd);
                v_submit(dev, q, cmd, sem, sem, "cuda vk: wait on CUDA's signal, signal back");
                TRY(cuWaitExternalSemaphoresAsync(one, &sp, 1, NULL)); TRY(cuCtxSynchronize());
            }
            if (err) { const char *n_ = "?"; cuGetErrorName(err, &n_); SAY("semaphore REFUSED %s = %d (%s)\n", step, err, n_); if (rc < 4) rc = 4; }
            else SAY("semaphore PASS CUDA signal -> Vulkan wait, Vulkan signal -> CUDA wait\n");
        }
        fflush(stdout);
        if (xs) (void)cuDestroyExternalSemaphore(xs);
        if (sem) vkDestroySemaphore(dev, sem, NULL);
    }
    MARK("after_vk_semaphore");
    if (xm) (void)cuDestroyExternalMemory(xm);
    MARK("after_vk_interop");
    free_buf(dev, &host); vkDestroyBuffer(dev, sb, NULL); vkFreeMemory(dev, sm, NULL); vkDestroyCommandPool(dev, pool, NULL);
    MARK("after_vk_buffers_freed");
    CU(cuModuleUnload(mod)); CU(cuCtxSetCurrent(NULL)); CU(cuDevicePrimaryCtxRelease_v2(cdev));
    MARK("after_vk_ctx_release");
    vkDestroyDevice(dev, NULL);
#undef CU
#undef TRY
    *end = res_mark(again ? "after_cuda_vk_2" : "after_cuda_vk");
#undef SAY
#undef MARK
    return rc;
}
static int cuda_vk_phase(void)
{
    struct res first = { -1, -1, -1, -1, -1 }, second = first;
    int rc = cuda_vk_pass(0, &first);
    if (rc) { printf("RT_PROBE CUDA_VK again SKIP the first time ended with %d\n", rc); fflush(stdout); return rc; }
    int k = cuda_vk_pass(1, &second);
    if (k) printf("RT_PROBE CUDA_VK again FAIL the second time ended with %d\n", k);
    else {
        const int same = first.rm_live >= 0 && first.rm_live == second.rm_live;
        printf("RT_PROBE CUDA_VK again %s rm_live %lld -> %lld, fds %d -> %d, threads %d -> %d\n", same ? "PASS" : "LEAK",
               first.rm_live, second.rm_live, first.fds, second.fds, first.threads, second.threads);
        if (!same) k = 1;
    }
    fflush(stdout);
    return k;
}
