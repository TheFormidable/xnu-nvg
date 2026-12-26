/* Phase i of rt_probe: CUDA the way a frame interpolator uses it. NVIDIA's Smooth Motion layer (libnvidia-present.so)
 * runs CUDA inside the Vulkan application: it takes the frames as images, works on them through textures and surfaces,
 * records its work as graphs, hands over to Vulkan and back with semaphores, and makes a context of its own with
 * cuCtxCreate_v4, the only call it imports that makes one: on the application's own queue (CUDA in Graphics, "CIG")
 * where the Vulkan driver offers VK_NV_external_compute_queue. The 51 functions it imports from libcuda are
 * tools/tanda/testdata/70-cuda/present-cuda.txt, and this phase calls every one of them (17 are in no other phase), as
 * the public headers (cuda.h, vulkan_core.h) and NVIDIA's samples describe them:
 *   misc     the device a layer has to find: cuDeviceGetCount, cuDeviceGetName, and cuDeviceGetUuid_v2 giving the
 *            UUID that Vulkan gives for its physical device; cuGetErrorString
 *   events   a kernel between two events, and cuEventElapsedTime_v2
 *   capture  two launches recorded from a stream (cuStreamBeginCapture_v2 ... cuStreamEndCapture): nothing runs while
 *            recording, and the graph, launched twice, fills both buffers each time
 *   array    a float array (cuArrayCreate_v2) filled by cuMemcpy2DAsync_v2 and read by a kernel through a texture
 *            object with the linear filter: half way between two texels it gives their average
 *   image    a Vulkan image whose memory is exported as an opaque fd and imported as a mipmapped array
 *            (cuExternalMemoryGetMappedMipmappedArray, cuMipmappedArrayGetLevel): Vulkan writes it and a kernel reads
 *            it through a texture object, cuMemcpy2DAsync_v2 copies it out (read back with cuMemcpyDtoHAsync_v2), a
 *            kernel writes it through a surface object and Vulkan reads that
 *   target   the same with an image that can be a color target, as a frame is (CUDA_ARRAY3D_COLOR_ATTACHMENT)
 *   semaphore  a Vulkan semaphore exported as an opaque fd and imported: CUDA signals it, a Vulkan submit waits on it,
 *            copies and signals it back, and CUDA waits on that (as phase v does on the primary context)
 *   again    all of it a second time in this process (a new VkDevice, a new context): the RM connections left open
 *            must be the ones the first time left
 * All of that runs first on the primary context, as any CUDA program would ("RT_PROBE CUDA_IMG <name> ...", the
 * second time "RT_PROBE CUDA_IMG2 ..."), and then on a context of its own ("RT_PROBE CUDA_OWN ...", "RT_PROBE
 * CUDA_OWN2 ..."), which has two lines more:
 *   cig      whether that context shares a queue of the VkDevice. Where the device's extensions have
 *            VK_NV_external_compute_queue: the extension gives the data of a queue, cuCtxCreate_v4 makes the context
 *            from it (CIG_DATA_TYPE_NV_BLOB) and cuCtxGetLimit says that it is a CIG context. Where they do not have it
 *            (NVIDIA's 620.85.02 for Linux does not): SKIP, and the context is made without a queue
 *   context  the context made by cuCtxCreate_v4, popped and pushed back as a layer does around its work in a thread
 *            that is not its own (cuCtxPopCurrent_v2, cuCtxPushCurrent_v2)
 * A subtest that the driver refuses is reported and the rest still run; without a context its pass ends there.
 * Marks: "RES img_<mark>" and "RES own_<mark>", the second time with "_2".
 * v_submit, the submit that waits on a semaphore and signals one, is rt_probe_cuda_vk.h's. */
#include <math.h>
#include <stdarg.h>
#include "cuda_img_kernels.h"
#include "rt_probe_cuda_img_abi.h"

/* a result line under the name of the pass that printed it */
__attribute__((format(printf, 2, 3))) static void img_say(const char *tag, const char *fmt, ...)
{
    va_list ap; printf("RT_PROBE %s ", tag); va_start(ap, fmt); vprintf(fmt, ap); va_end(ap); fflush(stdout);
}
static void img_mark(int own, int again, const char *name)
{
    char l[64]; snprintf(l, sizeof l, "%s_%s%s", own ? "own" : "img", name, again ? "_2" : ""); res_mark_fwd(l);
}
/* own: 0 on the primary context, 1 on a context of its own made by cuCtxCreate_v4, on a queue of the VkDevice where
 * the driver offers that. again: 0 the first time, 1 the second. end: the resources at the pass's last mark, when it
 * gets that far. */
static int cuda_img_pass(int own, int again, struct res *end)
{
    const char *const tag = own ? (again ? "CUDA_OWN2" : "CUDA_OWN") : (again ? "CUDA_IMG2" : "CUDA_IMG");
#define SAY(...) img_say(tag, __VA_ARGS__)
#define MARK(name) img_mark(own, again, name)
    if (!g_dlopen || !g_dlsym) { SAY("FAIL facade without guest dlopen\n"); return 2; }
    static const char *const exts[] = { "VK_KHR_external_memory_fd", "VK_KHR_external_semaphore_fd", "VK_NV_external_compute_queue" };
    VkDevice dev; VkResult r = VK_SUCCESS; uint32_t data_bytes = 0, offered = 0; int shared = 0;
    gdpa = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    PFN_vkGetPhysicalDeviceProperties2 props2 = (PFN_vkGetPhysicalDeviceProperties2)gipa(inst, "vkGetPhysicalDeviceProperties2");
    PFN_vkGetPhysicalDeviceImageFormatProperties2 format2 = (PFN_vkGetPhysicalDeviceImageFormatProperties2)gipa(inst, "vkGetPhysicalDeviceImageFormatProperties2");
    PFN_vkEnumerateDeviceExtensionProperties list = (PFN_vkEnumerateDeviceExtensionProperties)gipa(inst, "vkEnumerateDeviceExtensionProperties");
    if (!props2 || !format2 || !list) { SAY("FAIL missing vkGetPhysicalDeviceProperties2, vkGetPhysicalDeviceImageFormatProperties2 or vkEnumerateDeviceExtensionProperties\n"); return 2; }
    if (own) {   /* a queue to share is an extension of the device: the driver's list says whether it has it */
        VkExtensionProperties *ex = NULL;
        if ((r = list(pd, NULL, &offered, NULL)) == VK_SUCCESS && offered && (ex = calloc(offered, sizeof *ex))) r = list(pd, NULL, &offered, ex);
        if (r != VK_SUCCESS || !ex) { free(ex); SAY("FAIL vkEnumerateDeviceExtensionProperties %d, %u extensions\n", r, offered); return 2; }
        for (uint32_t i = 0; i < offered; i++) shared |= !strcmp(ex[i].extensionName, exts[2]);
        free(ex);
    }
    if (shared) {   /* the size of a queue's data is a property of the physical device */
        VkPhysicalDeviceExternalComputeQueuePropertiesNV qp = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_COMPUTE_QUEUE_PROPERTIES_NV };
        VkPhysicalDeviceProperties2 p2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &qp };
        props2(pd, &p2); data_bytes = qp.externalDataSize;
        if (!data_bytes || !qp.maxExternalQueues) {
            SAY("cig REFUSED the driver offers VK_NV_external_compute_queue and gives no queue: queue data %u bytes, %u queues\n", data_bytes, qp.maxExternalQueues); return 4;
        }
    }
    VkExternalComputeQueueDeviceCreateInfoNV qdi = { VK_STRUCTURE_TYPE_EXTERNAL_COMPUTE_QUEUE_DEVICE_CREATE_INFO_NV, NULL, 1 };
    if (!create_device(exts, shared ? 3 : 2, shared ? &qdi : NULL, &dev, &r)) { SAY("%sREFUSED vkCreateDevice %d\n", shared ? "cig " : "", r); return 4; }
    D(vkGetDeviceQueue) D(vkCreateCommandPool) D(vkAllocateCommandBuffers) D(vkBeginCommandBuffer) D(vkEndCommandBuffer) D(vkResetCommandBuffer)
    D(vkCreateImage) D(vkGetImageMemoryRequirements) D(vkAllocateMemory) D(vkBindImageMemory) D(vkGetMemoryFdKHR) D(vkCmdPipelineBarrier)
    D(vkCmdCopyBufferToImage) D(vkCmdCopyImageToBuffer) D(vkDestroyImage) D(vkFreeMemory) D(vkDestroyCommandPool) D(vkDestroyDevice)
    D(vkCmdCopyBuffer) D(vkCreateSemaphore) D(vkGetSemaphoreFdKHR) D(vkDestroySemaphore)
    PFN_vkCreateExternalComputeQueueNV create_queue = (PFN_vkCreateExternalComputeQueueNV)gdpa(dev, "vkCreateExternalComputeQueueNV");
    PFN_vkGetExternalComputeQueueDataNV queue_data = (PFN_vkGetExternalComputeQueueDataNV)gdpa(dev, "vkGetExternalComputeQueueDataNV");
    PFN_vkDestroyExternalComputeQueueNV destroy_queue = (PFN_vkDestroyExternalComputeQueueNV)gdpa(dev, "vkDestroyExternalComputeQueueNV");
    if (shared && (!create_queue || !queue_data || !destroy_queue)) { SAY("cig FAIL the device has VK_NV_external_compute_queue and not its functions\n"); vkDestroyDevice(dev, NULL); return 2; }
    MARK("device_created");
    void *h = g_dlopen("libcuda.so.1");
    if (!h) { SAY("REFUSED dlopen %s\n", g_dlerror ? g_dlerror() : "?"); return 4; }
    typedef unsigned long long dptr;
    typedef int (*f_u)(unsigned); typedef int (*f_dg)(int *, int); typedef int (*f_i)(int *); typedef int (*f_da)(int *, int, int); typedef int (*f_es)(int, const char **);
    typedef int (*f_pr)(void **, int); typedef int (*f_d)(int); typedef int (*f_p)(void *); typedef int (*f_v)(void);
    typedef int (*f_c4)(void **, struct i_ctxparams *, unsigned, int); typedef int (*f_gl)(size_t *, int);
    typedef int (*f_ml)(void **, const void *); typedef int (*f_mf)(void **, void *, const char *);
    typedef int (*f_ma)(dptr *, size_t); typedef int (*f_ull)(dptr); typedef int (*f_ms)(dptr, unsigned, size_t);
    typedef int (*f_dh)(void *, dptr, size_t); typedef int (*f_hd)(dptr, const void *, size_t);
    typedef int (*f_lk)(void *, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, void *, void **, void **);
    typedef int (*f_sc)(void **, unsigned); typedef int (*f_er)(void *, void *); typedef int (*f_et)(float *, void *, void *);
    typedef int (*f_bc)(void *, int); typedef int (*f_ic)(void *, int *); typedef int (*f_ec)(void *, void **);
    typedef int (*f_gi)(void **, void *, unsigned long long); typedef int (*f_gr)(void *, void *);
    typedef int (*f_ac)(void **, const struct i_arraydesc *); typedef int (*f_c2)(const struct i_copy2d *, void *);
    typedef int (*f_to)(unsigned long long *, const struct i_resdesc *, const struct i_texdesc *, const void *);
    typedef int (*f_so)(unsigned long long *, const struct i_resdesc *);
    typedef int (*f_im)(void **, const struct i_memdesc *); typedef int (*f_mm)(void **, void *, const struct i_mipdesc *); typedef int (*f_lv)(void **, void *, unsigned);
    typedef int (*f_dn)(char *, int, int); typedef int (*f_uu)(unsigned char *, int); typedef int (*f_pp)(void **); typedef int (*f_da2)(void *, dptr, size_t, void *);
    typedef int (*f_is)(void **, const struct i_semdesc *); typedef int (*f_sp)(void *const *, const struct i_semparams *, unsigned, void *);
#define G(T, n) T n = (T)g_dlsym(h, #n); if (!n) { SAY("FAIL missing %s\n", #n); return 2; }
    G(f_u, cuInit) G(f_dg, cuDeviceGet) G(f_i, cuDeviceGetCount) G(f_da, cuDeviceGetAttribute) G(f_es, cuGetErrorName) G(f_es, cuGetErrorString)
    G(f_pr, cuDevicePrimaryCtxRetain) G(f_d, cuDevicePrimaryCtxRelease_v2) G(f_p, cuCtxSetCurrent) G(f_c4, cuCtxCreate_v4) G(f_p, cuCtxDestroy_v2)
    G(f_gl, cuCtxGetLimit) G(f_v, cuCtxSynchronize) G(f_ml, cuModuleLoadData) G(f_mf, cuModuleGetFunction) G(f_p, cuModuleUnload)
    G(f_ma, cuMemAlloc_v2) G(f_ull, cuMemFree_v2) G(f_ms, cuMemsetD32_v2) G(f_dh, cuMemcpyDtoH_v2) G(f_hd, cuMemcpyHtoD_v2) G(f_lk, cuLaunchKernel)
    G(f_sc, cuStreamCreate) G(f_p, cuStreamDestroy_v2) G(f_p, cuStreamSynchronize) G(f_sc, cuEventCreate) G(f_er, cuEventRecord) G(f_p, cuEventSynchronize)
    G(f_et, cuEventElapsedTime_v2) G(f_p, cuEventDestroy_v2) G(f_bc, cuStreamBeginCapture_v2) G(f_ic, cuStreamIsCapturing) G(f_ec, cuStreamEndCapture)
    G(f_gi, cuGraphInstantiateWithFlags) G(f_gr, cuGraphLaunch) G(f_p, cuGraphExecDestroy) G(f_p, cuGraphDestroy) G(f_ac, cuArrayCreate_v2) G(f_p, cuArrayDestroy)
    G(f_c2, cuMemcpy2DAsync_v2) G(f_to, cuTexObjectCreate) G(f_ull, cuTexObjectDestroy) G(f_so, cuSurfObjectCreate) G(f_ull, cuSurfObjectDestroy)
    G(f_im, cuImportExternalMemory) G(f_mm, cuExternalMemoryGetMappedMipmappedArray) G(f_lv, cuMipmappedArrayGetLevel) G(f_p, cuMipmappedArrayDestroy)
    G(f_p, cuDestroyExternalMemory) G(f_dn, cuDeviceGetName) G(f_uu, cuDeviceGetUuid_v2) G(f_pp, cuCtxGetCurrent) G(f_pp, cuCtxPopCurrent_v2) G(f_p, cuCtxPushCurrent_v2)
    G(f_da2, cuMemcpyDtoHAsync_v2) G(f_is, cuImportExternalSemaphore) G(f_sp, cuSignalExternalSemaphoresAsync) G(f_sp, cuWaitExternalSemaphoresAsync)
    G(f_p, cuDestroyExternalSemaphore)
#undef G
#define CU(call) do { int e_ = (call); if (e_) { const char *n_ = "?"; cuGetErrorName(e_, &n_); \
        SAY("REFUSED %s = %d (%s)\n", #call, e_, n_); return 4; } } while (0)
#define TRY(call) do { if (!err) { err = (call); if (err) step = #call; } } while (0)
#define REFUSED(name) do { const char *n_ = "?"; cuGetErrorName(err, &n_); SAY("%s REFUSED %s = %d (%s)\n", name, step, err, n_); if (rc < 4) rc = 4; } while (0)
#define VERDICT(name, ok, ...) do { char v_[320]; snprintf(v_, sizeof v_, __VA_ARGS__); SAY("%s %s %s\n", name, (ok) ? "PASS" : "FAIL", v_); if (!(ok) && rc < 1) rc = 1; } while (0)
/* each subtest starts with the resource count the previous one left: a leak names its subtest */
#define STEP(name) do { char s_[48]; snprintf(s_, sizeof s_, "before_%s", name); MARK(s_); printf("cuda %s: %s\n", own ? "own" : "img", name); fflush(stdout); } while (0)
    enum { N = 1024 }; static uint32_t words[N];
/* how many of a buffer's words are the kernel's (RIGHT) or still zero (ZEROS): the buffer read back and counted by CPU */
#define RIGHT(d_, base_) ({ int g_ = 0; memset(words, 0xff, sizeof words); \
        if (!cuMemcpyDtoH_v2(words, (d_), sizeof words)) { for (uint32_t i_ = 0; i_ < N; i_++) g_ += words[i_] == (i_ ^ (base_)); } \
        g_; })
#define ZEROS(d_) ({ int g_ = 0; memset(words, 0xff, sizeof words); \
        if (!cuMemcpyDtoH_v2(words, (d_), sizeof words)) { for (uint32_t i_ = 0; i_ < N; i_++) g_ += !words[i_]; } \
        g_; })
    int rc = 0, cdev = -1; void *ctx = NULL, *mod = NULL, *imod = NULL, *fn = NULL, *fn_tex = NULL, *fn_surf = NULL, *fn_lerp = NULL;
    void *data = NULL; VkExternalComputeQueueNV xq = VK_NULL_HANDLE; VkQueue q; vkGetDeviceQueue(dev, fam, 0, &q);
    CU(cuInit(0)); CU(cuDeviceGet(&cdev, 0));
    if (own) {
        STEP("context");
        int err = 0, says = -1; const char *step = ""; size_t limit = 0; void *popped = NULL, *left = NULL, *back = NULL;
        struct i_cig blob = { I_CIG_NV_BLOB, NULL }; struct i_ctxparams cp = { NULL, 0, NULL };
        (void)cuDeviceGetAttribute(&says, I_ATTRIBUTE_VULKAN_CIG, cdev);
        if (!shared) {   /* no queue to share: the driver's decision, and a context made without one */
            SAY("cig SKIP the driver does not offer VK_NV_external_compute_queue (%u device extensions; CUDA says CIG with Vulkan %d)\n", offered, says);
            TRY(cuCtxCreate_v4(&ctx, &cp, 0, cdev));
            if (err) REFUSED("context");
        } else {
            VkExternalComputeQueueCreateInfoNV qci = { VK_STRUCTURE_TYPE_EXTERNAL_COMPUTE_QUEUE_CREATE_INFO_NV, NULL, q };
            VkExternalComputeQueueDataParamsNV qdp = { VK_STRUCTURE_TYPE_EXTERNAL_COMPUTE_QUEUE_DATA_PARAMS_NV, NULL, 0 };
            if ((r = create_queue(dev, &qci, NULL, &xq)) || !xq) { SAY("cig REFUSED vkCreateExternalComputeQueueNV %d (CUDA says CIG with Vulkan %d)\n", r, says); rc = 4; }
            else if (!(data = calloc(1, data_bytes))) { SAY("cig FAIL no memory for the queue's data\n"); rc = 2; }
            else {
                queue_data(xq, &qdp, data); blob.data = data; cp.cig = &blob;
                TRY(cuCtxCreate_v4(&ctx, &cp, 0, cdev)); TRY(cuCtxGetLimit(&limit, I_LIMIT_CIG_ENABLED));
                if (err) REFUSED("cig");
                else VERDICT("cig", limit != 0, "queue data %u bytes, CUDA says CIG with Vulkan %d, the context's CIG limit %zu", data_bytes, says, limit);
            }
        }
        if (ctx) {   /* a layer works in the application's threads: it pops its context when it is done and pushes it for its work */
            err = 0;
            TRY(cuCtxPopCurrent_v2(&popped)); TRY(cuCtxGetCurrent(&left)); TRY(cuCtxPushCurrent_v2(ctx)); TRY(cuCtxGetCurrent(&back));
#define WHOSE(c_) ((c_) == ctx ? "ours" : (c_) ? "another" : "none")
            if (err) REFUSED("context");
            else VERDICT("context", popped == ctx && !left && back == ctx, "cuCtxCreate_v4 %s, popped %s, then %s, pushed back %s",
                         shared ? "on a queue of the VkDevice" : "without a queue", WHOSE(popped), WHOSE(left), WHOSE(back));
#undef WHOSE
            (void)cuCtxSetCurrent(ctx);   /* whatever the pop and the push did, the rest runs on this context */
        } else {   /* nothing to run the rest on: what the primary context does is the other pass */
            if (xq) destroy_queue(dev, xq, NULL);
            free(data); vkDestroyDevice(dev, NULL);
            return rc;
        }
    } else { CU(cuDevicePrimaryCtxRetain(&ctx, cdev)); CU(cuCtxSetCurrent(ctx)); }
    const int cubin = getenv("NVG_CUDA_CUBIN") && !strcmp(getenv("NVG_CUDA_CUBIN"), "1");
    CU(cuModuleLoadData(&mod, cubin ? (const void *)k_sm120_cubin : (const void *)k_ptx)); CU(cuModuleGetFunction(&fn, mod, "nvg_store"));
    CU(cuModuleLoadData(&imod, cubin ? (const void *)k_img_sm120_cubin : (const void *)k_img_ptx));
    CU(cuModuleGetFunction(&fn_tex, imod, "nvg_tex_words")); CU(cuModuleGetFunction(&fn_surf, imod, "nvg_surf_words")); CU(cuModuleGetFunction(&fn_lerp, imod, "nvg_tex_lerp"));

    if (!own) {
        STEP("misc");
        int n = -1; unsigned same = 0; const char *s0 = NULL, *s2 = NULL; char name[64] = ""; unsigned char id[VK_UUID_SIZE] = { 0 };
        /* a layer looks among CUDA's devices for the one with the UUID of the VkPhysicalDevice it was given. The UUID
         * names one card: its bytes are compared and never printed */
        VkPhysicalDeviceIDProperties idp = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES };
        VkPhysicalDeviceProperties2 ip2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &idp };
        props2(pd, &ip2);
        const int e1 = cuDeviceGetCount(&n), e4 = cuDeviceGetName(name, (int)sizeof name, cdev), e5 = cuDeviceGetUuid_v2(id, cdev);
        const int e2 = cuGetErrorString(0, &s0), e3 = cuGetErrorString(2, &s2);
        name[sizeof name - 1] = 0;
        for (unsigned i = 0; i < VK_UUID_SIZE; i++) same += id[i] == idp.deviceUUID[i];
        VERDICT("misc", !e1 && n >= 1 && !e4 && *name && !e5 && same == VK_UUID_SIZE && !e2 && s0 && *s0 && !e3 && s2 && *s2 && strcmp(s0, s2),
                "devices %d (%d), device %d is \"%s\" (%d), UUID bytes that are Vulkan's %u/%u (%d), error 0 is \"%s\" (%d), error 2 is \"%s\" (%d)",
                n, e1, cdev, name, e4, same, VK_UUID_SIZE, e5, s0 ? s0 : "", e2, s2 ? s2 : "", e3);
    }
    STEP("events");
    {
        int err = 0, g = 0; const char *step = ""; void *e0 = NULL, *e1 = NULL; dptr d = 0; uint32_t base = 0xe7000000u; void *params[2] = { &d, &base }; float ms = -1.0f;
        TRY(cuMemAlloc_v2(&d, sizeof words)); TRY(cuEventCreate(&e0, 0)); TRY(cuEventCreate(&e1, 0));
        TRY(cuEventRecord(e0, NULL)); TRY(cuLaunchKernel(fn, 4, 1, 1, 256, 1, 1, 0, NULL, params, NULL)); TRY(cuEventRecord(e1, NULL));
        TRY(cuEventSynchronize(e1)); TRY(cuEventElapsedTime_v2(&ms, e0, e1));
        if (err) REFUSED("events");
        else { g = RIGHT(d, base); VERDICT("events", g == N && ms >= 0.0f && ms < 10000.0f, "words %d/%d, %.3f ms between the two events", g, N, ms); }
        if (e0) (void)cuEventDestroy_v2(e0);
        if (e1) (void)cuEventDestroy_v2(e1);
        if (d) (void)cuMemFree_v2(d);
    }
    STEP("capture");
    {
        int err = 0, recording = 0, s0 = -1, s1 = -1, s2 = -1, idle = 0, ga = 0, gb = 0, ga2 = 0, gb2 = 0; const char *step = "";
        void *st = NULL, *gr = NULL, *ex = NULL; dptr a = 0, b = 0; uint32_t ba = 0x7a000000u, bb = 0x7b000000u; void *pa[2] = { &a, &ba }, *pb[2] = { &b, &bb };
        TRY(cuMemAlloc_v2(&a, sizeof words)); TRY(cuMemAlloc_v2(&b, sizeof words)); TRY(cuMemsetD32_v2(a, 0, N)); TRY(cuMemsetD32_v2(b, 0, N));
        TRY(cuStreamCreate(&st, 0)); TRY(cuStreamIsCapturing(st, &s0));
        TRY(cuStreamBeginCapture_v2(st, I_CAPTURE_GLOBAL)); recording = st && s0 == I_CAPTURE_NONE && !err;
        TRY(cuStreamIsCapturing(st, &s1));
        TRY(cuLaunchKernel(fn, 4, 1, 1, 256, 1, 1, 0, st, pa, NULL)); TRY(cuLaunchKernel(fn, 4, 1, 1, 256, 1, 1, 0, st, pb, NULL));
        if (recording) { const int e = cuStreamEndCapture(st, &gr); if (!err && e) { err = e; step = "cuStreamEndCapture(st, &gr)"; } }   /* ended whatever happened */
        TRY(cuStreamIsCapturing(st, &s2));
        if (!err) idle = ZEROS(a) + ZEROS(b);
        TRY(cuGraphInstantiateWithFlags(&ex, gr, 0)); TRY(cuGraphLaunch(ex, st)); TRY(cuStreamSynchronize(st));
        if (!err) { ga = RIGHT(a, ba); gb = RIGHT(b, bb); }
        TRY(cuMemsetD32_v2(a, 0, N)); TRY(cuMemsetD32_v2(b, 0, N)); TRY(cuGraphLaunch(ex, st)); TRY(cuStreamSynchronize(st));
        if (err) REFUSED("capture");
        else {
            ga2 = RIGHT(a, ba); gb2 = RIGHT(b, bb);
            VERDICT("capture", s0 == I_CAPTURE_NONE && s1 == I_CAPTURE_ACTIVE && s2 == I_CAPTURE_NONE && idle == 2 * N && ga == N && gb == N && ga2 == N && gb2 == N,
                    "stream capturing %d -> %d -> %d, untouched while recording %d/%d, graph: words %d/%d and %d/%d, launched again %d/%d and %d/%d",
                    s0, s1, s2, idle, 2 * N, ga, N, gb, N, ga2, N, gb2, N);
        }
        if (ex) (void)cuGraphExecDestroy(ex);
        if (gr) (void)cuGraphDestroy(gr);
        if (st) (void)cuStreamDestroy_v2(st);
        if (a) (void)cuMemFree_v2(a);
        if (b) (void)cuMemFree_v2(b);
    }
    STEP("array");
    {
        enum { AW = 48, AH = 20, SAMPLES = (AW - 1) * AH };
        int err = 0, good = 0; const char *step = ""; void *arr = NULL, *st = NULL; unsigned long long tex = 0; dptr src = 0, out = 0;
        static float in[AW * AH], got[SAMPLES]; int w = AW, hh = AH; void *params[4] = { &out, &tex, &w, &hh };
        for (int y = 0; y < AH; y++) for (int x = 0; x < AW; x++) in[y * AW + x] = (float)((x * 7 + y * 13) % 64);
        struct i_arraydesc ad = { AW, AH, I_FORMAT_FLOAT, 1 };
        struct i_copy2d cp; memset(&cp, 0, sizeof cp);
        struct i_resdesc rd; memset(&rd, 0, sizeof rd); rd.type = I_RESOURCE_ARRAY;
        struct i_texdesc td; memset(&td, 0, sizeof td); td.address[0] = td.address[1] = td.address[2] = I_ADDRESS_CLAMP; td.filter = I_FILTER_LINEAR;
        TRY(cuArrayCreate_v2(&arr, &ad)); TRY(cuMemAlloc_v2(&src, sizeof in)); TRY(cuMemcpyHtoD_v2(src, in, sizeof in)); TRY(cuMemAlloc_v2(&out, sizeof got));
        TRY(cuStreamCreate(&st, 0));
        cp.src_type = I_MEMORY_DEVICE; cp.src_dev = src; cp.src_pitch = AW * sizeof(float);
        cp.dst_type = I_MEMORY_ARRAY; cp.dst_array = arr; cp.width_bytes = AW * sizeof(float); cp.height = AH;
        TRY(cuMemcpy2DAsync_v2(&cp, st)); TRY(cuStreamSynchronize(st));
        rd.res.array.array = arr;
        TRY(cuTexObjectCreate(&tex, &rd, &td, NULL));
        TRY(cuLaunchKernel(fn_lerp, (AW + 15) / 16, (AH + 7) / 8, 1, 16, 8, 1, 0, st, params, NULL)); TRY(cuStreamSynchronize(st));
        memset(got, 0xff, sizeof got); TRY(cuMemcpyDtoH_v2(got, out, sizeof got));
        if (err) REFUSED("array");
        else {
            for (int y = 0; y < AH; y++) for (int x = 0; x < AW - 1; x++) good += fabsf(got[y * (AW - 1) + x] - (in[y * AW + x] + in[y * AW + x + 1]) / 2) <= 0.01f;
            VERDICT("array", good == SAMPLES, "%dx%d floats copied in 2D, linear samples %d/%d, first %.2f (texels %.0f and %.0f)", AW, AH, good, SAMPLES, got[0], in[0], in[1]);
        }
        if (tex) (void)cuTexObjectDestroy(tex);
        if (arr) (void)cuArrayDestroy(arr);
        if (st) (void)cuStreamDestroy_v2(st);
        if (src) (void)cuMemFree_v2(src);
        if (out) (void)cuMemFree_v2(out);
    }
    enum { IW = 96, IH = 40, PIXELS = IW * IH };
    const VkDeviceSize bytes = PIXELS * 4;
    VkCommandPoolCreateInfo cpci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, fam };
    VkCommandPool pool; VkCommandBuffer cmd; struct buf host;
    if (vkCreateCommandPool(dev, &cpci, NULL, &pool)) { SAY("FAIL command pool\n"); return 2; }
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, 0, 1 };
    if (vkAllocateCommandBuffers(dev, &cai, &cmd)) { SAY("FAIL command buffer\n"); return 2; }
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    if (make_buf(dev, &host, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, 1)) { SAY("FAIL host buffer\n"); return 2; }
    for (int target = 0; target < 2; target++) {
        const char *const name = target ? "target" : "image";
        STEP(name);
        const VkImageUsageFlags usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | (target ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : 0);
        /* what the driver says of exporting such an image: whether it can, and whether its memory has to be its own */
        VkPhysicalDeviceExternalImageFormatInfo xfi = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
        VkPhysicalDeviceImageFormatInfo2 fi2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2, &xfi, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, usage, 0 };
        VkExternalImageFormatProperties xfp = { VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES };
        VkImageFormatProperties2 fp2 = { VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2, &xfp };
        r = format2(pd, &fi2, &fp2);
        const VkExternalMemoryFeatureFlags features = xfp.externalMemoryProperties.externalMemoryFeatures;
        const int dedicated = (features & VK_EXTERNAL_MEMORY_FEATURE_DEDICATED_ONLY_BIT) != 0;
        VkImage img = VK_NULL_HANDLE; VkDeviceMemory mem = VK_NULL_HANDLE; VkMemoryRequirements req = { 0, 0, 0 }; int fd = -1, made = 0;
        VkExternalMemoryImageCreateInfo xi = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
        VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, &xi, 0, VK_IMAGE_TYPE_2D, VK_FORMAT_R8G8B8A8_UNORM, { IW, IH, 1 }, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
                                 usage, VK_SHARING_MODE_EXCLUSIVE, 0, NULL, VK_IMAGE_LAYOUT_UNDEFINED };
        if (r || !(features & VK_EXTERNAL_MEMORY_FEATURE_EXPORTABLE_BIT)) { SAY("%s REFUSED the driver does not export such an image as an opaque fd: %d, features 0x%x\n", name, r, features); if (rc < 4) rc = 4; }
        else if ((r = vkCreateImage(dev, &ii, NULL, &img))) { SAY("%s REFUSED vkCreateImage(exportable) %d\n", name, r); if (rc < 4) rc = 4; }
        else {
            vkGetImageMemoryRequirements(dev, img, &req);
            VkMemoryDedicatedAllocateInfo own = { VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, NULL, img, VK_NULL_HANDLE };
            VkExportMemoryAllocateInfo emi = { VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, dedicated ? &own : NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
            VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &emi, req.size, mem_type(req.memoryTypeBits, 1, 0) };
            VkMemoryGetFdInfoKHR gfi = { VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR, NULL, VK_NULL_HANDLE, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
            if (mai.memoryTypeIndex == UINT32_MAX || (r = vkAllocateMemory(dev, &mai, NULL, &mem)) || (r = vkBindImageMemory(dev, img, mem, 0))) {
                SAY("%s REFUSED exportable allocation %d\n", name, r); if (rc < 4) rc = 4;
            } else if ((gfi.memory = mem, r = vkGetMemoryFdKHR(dev, &gfi, &fd)) || fd < 0) { SAY("%s REFUSED vkGetMemoryFdKHR %d fd %d\n", name, r, fd); if (rc < 4) rc = 4; }
            else made = 1;
        }
        if (made) {
            int err = 0, g1 = 0, g2 = 0, g3 = 0; const char *step = ""; void *xm = NULL, *mip = NULL, *level = NULL, *st = NULL; unsigned long long tex = 0, surf = 0; dptr out = 0, lin = 0;
            static uint32_t back[PIXELS]; int w = IW, hh = IH; uint32_t base = target ? 0x7a6e0000u : 0x1a6e0000u; void *reads[4] = { &out, &tex, &w, &hh }, *writes[4] = { &surf, &w, &hh, &base };
            const uint32_t seed = target ? 40503u : 7u; char what[64];
            const VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
            VkImageMemoryBarrier to_dst = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                            VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, img, range };
            VkImageMemoryBarrier to_src = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, img, range };
            const VkBufferImageCopy whole = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { IW, IH, 1 } };
            printf("cuda %s: exportable %s %dx%d RGBA8 (allocation %llu, %s), fd %d\n", own ? "own" : "img", name, IW, IH, (unsigned long long)req.size, dedicated ? "its own memory" : "any memory", fd);
            /* Vulkan writes the image; an R8G8B8A8 texel is one of these words as its bytes lie in memory */
            for (uint32_t i = 0; i < PIXELS; i++) ((uint32_t *)host.map)[i] = i * 2654435761u + seed;
            vkResetCommandBuffer(cmd, 0); vkBeginCommandBuffer(cmd, &cbi);
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &to_dst);
            vkCmdCopyBufferToImage(cmd, host.b, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &whole);
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &to_src);
            vkEndCommandBuffer(cmd);
            snprintf(what, sizeof what, "cuda %s: Vulkan writes the %s", own ? "own" : "img", name); submit_wait(dev, q, cmd, what);
            struct i_memdesc md; memset(&md, 0, sizeof md); md.type = I_HANDLE_OPAQUE_FD; md.handle.fd = fd; md.size = req.size; md.flags = dedicated ? I_MEMORY_DEDICATED : 0;
            struct i_mipdesc mm; memset(&mm, 0, sizeof mm); mm.array.width = IW; mm.array.height = IH; mm.array.format = I_FORMAT_UINT8; mm.array.channels = 4;
            mm.array.flags = target ? I_ARRAY_COLOR_ATTACHMENT : 0; mm.levels = 1;
            struct i_resdesc rd; memset(&rd, 0, sizeof rd); rd.type = I_RESOURCE_ARRAY;
            struct i_texdesc td; memset(&td, 0, sizeof td); td.address[0] = td.address[1] = td.address[2] = I_ADDRESS_CLAMP; td.filter = I_FILTER_POINT; td.flags = I_READ_AS_INTEGER;
            struct i_copy2d cp; memset(&cp, 0, sizeof cp);
            TRY(cuImportExternalMemory(&xm, &md)); TRY(cuExternalMemoryGetMappedMipmappedArray(&mip, xm, &mm)); TRY(cuMipmappedArrayGetLevel(&level, mip, 0));
            rd.res.array.array = level;
            TRY(cuMemAlloc_v2(&out, sizeof back)); TRY(cuMemAlloc_v2(&lin, sizeof back)); TRY(cuStreamCreate(&st, 0));
            /* CUDA reads what Vulkan wrote: through a texture object, and with a 2D copy out of the array */
            TRY(cuTexObjectCreate(&tex, &rd, &td, NULL));
            TRY(cuLaunchKernel(fn_tex, (IW + 15) / 16, (IH + 7) / 8, 1, 16, 8, 1, 0, st, reads, NULL)); TRY(cuStreamSynchronize(st));
            memset(back, 0, sizeof back); TRY(cuMemcpyDtoH_v2(back, out, sizeof back));
            if (!err) for (uint32_t i = 0; i < PIXELS; i++) g1 += back[i] == i * 2654435761u + seed;
            cp.src_type = I_MEMORY_ARRAY; cp.src_array = level; cp.dst_type = I_MEMORY_DEVICE; cp.dst_dev = lin; cp.dst_pitch = IW * 4; cp.width_bytes = IW * 4; cp.height = IH;
            memset(back, 0, sizeof back);
            TRY(cuMemcpy2DAsync_v2(&cp, st)); TRY(cuMemcpyDtoHAsync_v2(back, lin, sizeof back, st)); TRY(cuStreamSynchronize(st));
            if (!err) for (uint32_t i = 0; i < PIXELS; i++) g2 += back[i] == i * 2654435761u + seed;
            /* CUDA writes through a surface object: Vulkan copies the image out and the CPU checks it */
            TRY(cuSurfObjectCreate(&surf, &rd));
            TRY(cuLaunchKernel(fn_surf, (IW + 15) / 16, (IH + 7) / 8, 1, 16, 8, 1, 0, st, writes, NULL)); TRY(cuStreamSynchronize(st)); TRY(cuCtxSynchronize());
            if (!err) {
                memset(host.map, 0xff, bytes);
                vkResetCommandBuffer(cmd, 0); vkBeginCommandBuffer(cmd, &cbi);
                vkCmdCopyImageToBuffer(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, host.b, 1, &whole); vkEndCommandBuffer(cmd);
                snprintf(what, sizeof what, "cuda %s: Vulkan reads the %s", own ? "own" : "img", name); submit_wait(dev, q, cmd, what);
                for (uint32_t i = 0; i < PIXELS; i++) g3 += ((uint32_t *)host.map)[i] == (i ^ base);
            }
            if (err) REFUSED(name);
            else VERDICT(name, g1 == PIXELS && g2 == PIXELS && g3 == PIXELS, "%dx%d RGBA8, %s: Vulkan -> texture %d/%d, 2D copy out %d/%d, surface -> Vulkan %d/%d",
                         IW, IH, dedicated ? "its own memory" : "any memory", g1, PIXELS, g2, PIXELS, g3, PIXELS);
            if (surf) (void)cuSurfObjectDestroy(surf);
            if (tex) (void)cuTexObjectDestroy(tex);
            if (st) (void)cuStreamDestroy_v2(st);
            if (out) (void)cuMemFree_v2(out);
            if (lin) (void)cuMemFree_v2(lin);
            if (mip) (void)cuMipmappedArrayDestroy(mip);
            if (xm) (void)cuDestroyExternalMemory(xm);
        }
        if (img) vkDestroyImage(dev, img, NULL);
        if (mem) vkFreeMemory(dev, mem, NULL);
    }
    STEP("semaphore");
    {
        enum { HALF = PIXELS / 2 };
        int err = 0, sfd = -1, good = 0; const char *step = ""; void *xs = NULL; VkSemaphore sem = VK_NULL_HANDLE;
        VkExportSemaphoreCreateInfo esi = { VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO, NULL, VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT };
        VkSemaphoreCreateInfo sci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &esi, 0 };
        VkSemaphoreGetFdInfoKHR sgi = { VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR, NULL, VK_NULL_HANDLE, VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT };
        if ((r = vkCreateSemaphore(dev, &sci, NULL, &sem)) || (sgi.semaphore = sem, r = vkGetSemaphoreFdKHR(dev, &sgi, &sfd)) || sfd < 0) {
            SAY("semaphore REFUSED exportable Vulkan semaphore %d fd %d\n", r, sfd); if (rc < 4) rc = 4;
        } else {
            struct i_semdesc sd; memset(&sd, 0, sizeof sd); sd.type = I_SEMAPHORE_OPAQUE_FD; sd.handle.fd = sfd;
            struct i_semparams sp; memset(&sp, 0, sizeof sp); void *one[1] = { NULL }; char what[80];
            TRY(cuImportExternalSemaphore(&xs, &sd)); one[0] = xs;
            TRY(cuSignalExternalSemaphoresAsync(one, &sp, 1, NULL)); TRY(cuCtxSynchronize());
            if (!err) {   /* Vulkan waits on what CUDA signalled, copies one half of the host buffer onto the other and signals back */
                const VkBufferCopy halves = { 0, bytes / 2, bytes / 2 };
                for (uint32_t i = 0; i < HALF; i++) { ((uint32_t *)host.map)[i] = i * 2654435761u + 11u; ((uint32_t *)host.map)[HALF + i] = 0; }
                vkResetCommandBuffer(cmd, 0); vkBeginCommandBuffer(cmd, &cbi); vkCmdCopyBuffer(cmd, host.b, host.b, 1, &halves); vkEndCommandBuffer(cmd);
                snprintf(what, sizeof what, "cuda %s: Vulkan waits on CUDA's signal and signals back", own ? "own" : "img"); v_submit(dev, q, cmd, sem, sem, what);
                for (uint32_t i = 0; i < HALF; i++) good += ((uint32_t *)host.map)[HALF + i] == i * 2654435761u + 11u;
                TRY(cuWaitExternalSemaphoresAsync(one, &sp, 1, NULL)); TRY(cuCtxSynchronize());
            }
            if (err) REFUSED("semaphore");
            else VERDICT("semaphore", good == HALF, "CUDA signal -> Vulkan wait (its copy %d/%d words), Vulkan signal -> CUDA wait", good, (int)HALF);
        }
        if (xs) (void)cuDestroyExternalSemaphore(xs);
        if (sem) vkDestroySemaphore(dev, sem, NULL);
    }
    MARK("after_interop");
    free_buf(dev, &host); vkDestroyCommandPool(dev, pool, NULL);
    MARK("buffers_freed");
    CU(cuModuleUnload(imod)); CU(cuModuleUnload(mod));
    if (own) CU(cuCtxDestroy_v2(ctx));
    else { CU(cuCtxSetCurrent(NULL)); CU(cuDevicePrimaryCtxRelease_v2(cdev)); }
    MARK("ctx_destroyed");
    if (xq) destroy_queue(dev, xq, NULL);
    free(data);
    vkDestroyDevice(dev, NULL);
#undef CU
#undef TRY
#undef REFUSED
#undef VERDICT
#undef STEP
#undef RIGHT
#undef ZEROS
    *end = res_mark(own ? (again ? "after_cuda_own_2" : "after_cuda_own") : (again ? "after_cuda_img_2" : "after_cuda_img"));
#undef SAY
#undef MARK
    return rc;
}
/* one context kind, twice: the second time must leave the RM connections the first left */
static int cuda_img_pair(int own)
{
    const char *const tag = own ? "CUDA_OWN" : "CUDA_IMG";
    struct res first = { -1, -1, -1, -1, -1 }, second = first;
    int rc = cuda_img_pass(own, 0, &first);
    if (rc) { printf("RT_PROBE %s again SKIP the first time ended with %d\n", tag, rc); fflush(stdout); return rc; }
    int k = cuda_img_pass(own, 1, &second);
    if (k) printf("RT_PROBE %s again FAIL the second time ended with %d\n", tag, k);
    else {
        const int same = first.rm_live >= 0 && first.rm_live == second.rm_live;
        printf("RT_PROBE %s again %s rm_live %lld -> %lld, fds %d -> %d, sockets %d -> %d, threads %d -> %d\n", tag, same ? "PASS" : "LEAK",
               first.rm_live, second.rm_live, first.fds, second.fds, first.sockets, second.sockets, first.threads, second.threads);
        if (!same) k = 1;
    }
    fflush(stdout);
    return k;
}
static int cuda_img_phase(void)
{
    const int plain = cuda_img_pair(0), mine = cuda_img_pair(1);
    return mine > plain ? mine : plain;
}
