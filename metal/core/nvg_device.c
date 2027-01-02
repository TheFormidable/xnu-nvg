/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core device layer (nvg_device.h). */
#include "nvg_device_internal.h"
#include "nvg_place.h"
#include "nvg_memmgr.h"
#include "nvg_vramgate.h"
#include "nvg_facade_flush.h"
#include "nvg_game_priority.h"
#include "../../include/nvg_binding_abi.h"
/* the textures package's levels table (address-table entry 31); weak: the core's own tests link without it */
uint32_t nvg_texture_levels_gen(struct nvg_cmd *, int) __attribute__((weak));
int nvg_texture_levels_table(struct nvg_cmd *, int, uint64_t *) __attribute__((weak));
#include <pthread.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include "../../include/nvg_log.h"
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#endif
#include "../../native/nvg_note.h"   /* notes never block on a full stderr pipe */
#endif

/* types shared with the other nvg-core files: nvg_device_internal.h */

/* ---- small helpers ------------------------------------------------------------------------------------------------ */
void nvg_say(char *why, size_t n, const char *fmt, ...)
{
    if (!why || !n) return;
    va_list a; va_start(a, fmt); vsnprintf(why, n, fmt, a); va_end(a);
}
void nvg_cmd_fail(struct nvg_cmd *c, int err, const char *fmt, ...)
{
    if (c->error) return;
    c->error = err ? err : -1;
    va_list a; va_start(a, fmt); vsnprintf(c->text, sizeof c->text, fmt, a); va_end(a);
}
int nvg_grow(void **p, size_t *cap, size_t need, size_t elem)
{
    if (need <= *cap) return 0;
    size_t n = *cap ? *cap * 2 : 16;
    while (n < need) n *= 2;
    void *q = realloc(*p, n * elem);
    if (!q) return -1;
    *p = q; *cap = n;
    return 0;
}

static void buf_unlist(struct nvg_device *d, struct nvg_buffer *b);
static uint64_t mono_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
}
#include "nvg_device_mem.inc"
/* ---- device -------------------------------------------------------------------------------------------------------- */
static int has_ext(const VkExtensionProperties *e, uint32_t n, const char *name)
{
    for (uint32_t i = 0; i < n; i++) if (!strcmp(e[i].extensionName, name)) return 1;
    return 0;
}

/* audit 14-dic: A8Unorm on VK_FORMAT_A8_UNORM_KHR (render target, shader write) when the device has it. One GPU per
 * process: the last device made decides. Read by nvg_texture_fmt.c and nvg_render_fmt.c (weak references). */
static _Atomic int a8_native;
static _Atomic uint32_t a8_feats;
int nvg_texfmt_a8_native(uint32_t *features);
int nvg_texfmt_a8_native(uint32_t *features)
{
    if (features && atomic_load(&a8_native)) *features = atomic_load(&a8_feats);
    return atomic_load(&a8_native);
}
/* nvg_rules.c (nvg_core.h, which cannot meet nvg_device.h in one unit); a build without it keeps no format table */
size_t nvg_format_from_driver(uint32_t (*features_of)(void *ctx, uint32_t vk), void *ctx, char *diff, size_t diff_len)
    __attribute__((weak));
struct fmt_query { PFN_vkGetPhysicalDeviceFormatProperties get; VkPhysicalDevice phys; };
static uint32_t fmt_features(void *ctx, uint32_t vk)
{
    const struct fmt_query *q = ctx;
    VkFormatProperties fp = { 0, 0, 0 };
    q->get(q->phys, (VkFormat)vk, &fp);
    return (uint32_t)fp.optimalTilingFeatures;
}
#define IPA(name) (d->vk.name = (PFN_vk##name)info->gipa(d->instance, "vk" #name))
#define DPA(name) (d->vk.name = (PFN_vk##name)d->gdpa(d->dev, "vk" #name))
#define QPA(name) (d->qf.name = (PFN_vk##name)d->gdpa(d->dev, "vk" #name))

/* ---- B5 gate (nvg_device_internal.h) ---------------------------------------------------------------------------------- */
#define GATE_CLOSE_S 2    /* a rebuild waits this long for the creators inside */
#define GATE_WAIT_S 10    /* a creator waits this long for the rebuild */
static __thread int gate_depth;
static struct timespec gate_deadline(int s)
{
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_sec += s;
    return t;
}
struct nvg_device *nvg_gate_enter(struct nvg_device *d)
{
    if (!d || !d->recover || gate_depth) { gate_depth++; return NULL; }   /* NULL: nothing to give back but the depth */
    gate_depth++;
    pthread_mutex_lock(&d->gm);
    const struct timespec until = gate_deadline(GATE_WAIT_S);
    while (d->gate_closed && !pthread_cond_timedwait(&d->gcv, &d->gm, &until)) ;
    d->gate_active++;
    pthread_mutex_unlock(&d->gm);
    return d;
}
void nvg_gate_leave(struct nvg_device **g)
{
    gate_depth--;
    struct nvg_device *d = *g;
    if (!d) return;
    pthread_mutex_lock(&d->gm);
    d->gate_active--;
    pthread_cond_broadcast(&d->gcv);
    pthread_mutex_unlock(&d->gm);
}
int nvg_gate_close(struct nvg_device *d)
{
    pthread_mutex_lock(&d->gm);
    d->gate_closed = 1;
    const struct timespec until = gate_deadline(GATE_CLOSE_S);
    while (d->gate_active && !pthread_cond_timedwait(&d->gcv, &d->gm, &until)) ;
    const int busy = d->gate_active;
    if (busy) { d->gate_closed = 0; pthread_cond_broadcast(&d->gcv); }
    else gate_depth++;
    pthread_mutex_unlock(&d->gm);
    return busy ? -1 : 0;
}
void nvg_gate_open(struct nvg_device *d)
{
    gate_depth--;
    pthread_mutex_lock(&d->gm);
    d->gate_closed = 0;
    pthread_cond_broadcast(&d->gcv);
    pthread_mutex_unlock(&d->gm);
}

/* ---- idle release (nvg_memmgr.h NVG_MM_IDLE_*) ------------------------------------------------------------------------ */
/* one tick: the packages' parked memory first (it goes back to the allocator), then the allocator's pool if idle */
static void idle_tick(struct nvg_device *d)
{
    pthread_mutex_lock(&d->smu);
    if (d->pq && !nvg_pq_lost(d->pq)) {
        for (int i = 0; i < NVG_EXT_SLOTS; i++) {
            pthread_mutex_lock(&d->mu);
            void *p = d->ext[i];
            void (*fn)(struct nvg_device *, void *) = d->ext_idle[i];
            pthread_mutex_unlock(&d->mu);
            if (p && fn) fn(d, p);
        }
        const uint64_t now = mono_ms(), last = atomic_load_explicit(&d->mem_ms, memory_order_relaxed);
        pthread_mutex_lock(&d->mu);
        const struct nvg_alloc_stats st = nvg_alloc_stats(d->alloc);
        const uint64_t held = st.pooled_bytes + st.kept_dedicated_bytes;
        const uint32_t n = nvg_mm_idle_due(now, last, held) ? nvg_alloc_trim(d->alloc) : 0;
        pthread_mutex_unlock(&d->mu);
#ifdef __APPLE__
        if (n) nvg_log("NVGMetal: idle %llu ms: %u kept memories given back (%llu MiB)",
                       (unsigned long long)(now - last), n, (unsigned long long)(held >> 20));   /* once per idle spell */
#else
        (void)n; (void)held;
#endif
    }
    pthread_mutex_unlock(&d->smu);
}
static void *idle_main(void *arg)
{
    struct nvg_device *d = arg;
    pthread_mutex_lock(&d->imu);
    while (!d->idle_stop) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += NVG_MM_IDLE_TICK_MS / 1000;
        pthread_cond_timedwait(&d->icv, &d->imu, &ts);
        if (d->idle_stop) break;
        pthread_mutex_unlock(&d->imu);
        idle_tick(d);
        pthread_mutex_lock(&d->imu);
    }
    pthread_mutex_unlock(&d->imu);
    return NULL;
}
static void idle_start(struct nvg_device *d)
{
    const char *e = getenv("NVG_IDLE_RELEASE");
    if (e && e[0] == '0') return;
    atomic_store(&d->mem_ms, mono_ms());
    if (!pthread_create(&d->idle_thr, NULL, idle_main, d)) d->idle_started = 1;
}
static void idle_stop(struct nvg_device *d)
{
    if (!d->idle_started) return;
    pthread_mutex_lock(&d->imu);
    d->idle_stop = 1;
    pthread_cond_signal(&d->icv);
    pthread_mutex_unlock(&d->imu);
    pthread_join(d->idle_thr, NULL);
    d->idle_started = 0;
}
void nvg_dev_ext_idle(struct nvg_device *d, int slot, void (*idle)(struct nvg_device *, void *))
{
    if (slot < 0 || slot >= NVG_EXT_SLOTS) return;
    pthread_mutex_lock(&d->mu); d->ext_idle[slot] = idle; pthread_mutex_unlock(&d->mu);
}

/* B5: the rebuild's new device is made on the lost device's instance (set only around that nvg_device_create). The
 * instance is the facade's RM client: destroying it frees what the exported fds name (K1 16-dic rebuild_core_probe: same
 * addresses, the bytes gone), so it outlives the lost device. */
static __thread VkInstance rebuild_instance;
struct nvg_device *nvg_device_create(const struct nvg_device_info *info, char *why, size_t why_len)
{
    nvg_say(why, why_len, "ok");
    if (!info || !info->gipa) { nvg_say(why, why_len, "no vkGetInstanceProcAddr"); return NULL; }
    struct nvg_device *d = calloc(1, sizeof *d);
    if (!d) { nvg_say(why, why_len, "out of memory"); return NULL; }
    pthread_mutex_init(&d->mu, NULL);
    pthread_mutex_init(&d->rmu, NULL);
    pthread_mutex_init(&d->smu, NULL);
    pthread_mutex_init(&d->gm, NULL);
    pthread_cond_init(&d->gcv, NULL);
    pthread_mutex_init(&d->imu, NULL);
    pthread_cond_init(&d->icv, NULL);
    d->gipa = info->gipa;
    d->info = *info;
    if (info->app) {
        size_t al = strlen(info->app) + 1;
        if (!(d->info_app = malloc(al))) { nvg_say(why, why_len, "out of memory"); goto fail; }
        memcpy(d->info_app, info->app, al);
    }
    d->info.app = d->info_app;
    PFN_vkCreateInstance CreateInstance = (PFN_vkCreateInstance)info->gipa(NULL, "vkCreateInstance");
    PFN_vkEnumerateInstanceVersion EnumerateInstanceVersion =
        (PFN_vkEnumerateInstanceVersion)info->gipa(NULL, "vkEnumerateInstanceVersion");
    /* an ICD reached without a loader may not answer vkEnumerateInstanceVersion; the device's apiVersion decides */
    uint32_t iv = VK_API_VERSION_1_3;
    if (!CreateInstance || (EnumerateInstanceVersion && (EnumerateInstanceVersion(&iv) || iv < VK_API_VERSION_1_3))) {
        nvg_say(why, why_len, "the driver offers no Vulkan 1.3 instance (version 0x%x)", iv);
        goto fail;
    }
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, info->app ? info->app : "nvgmetal", 1, "nvgmetal", 1,
                              VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &app, 0, NULL, 0, NULL };
    VkResult r = VK_SUCCESS;
    if (rebuild_instance) { d->instance = rebuild_instance; d->instance_borrowed = 1; }
    else if ((r = CreateInstance(&ici, NULL, &d->instance))) { nvg_say(why, why_len, "vkCreateInstance: %d", r); d->instance = VK_NULL_HANDLE; goto fail; }
    IPA(DestroyInstance); IPA(EnumeratePhysicalDevices); IPA(GetPhysicalDeviceProperties); IPA(GetPhysicalDeviceFeatures2); IPA(GetPhysicalDeviceProperties2);
    IPA(GetPhysicalDeviceMemoryProperties); IPA(GetPhysicalDeviceQueueFamilyProperties); IPA(EnumerateDeviceExtensionProperties);
    IPA(CreateDevice); IPA(GetDeviceProcAddr);
    if (!d->vk.DestroyInstance || !d->vk.EnumeratePhysicalDevices || !d->vk.CreateDevice || !d->vk.GetDeviceProcAddr ||
        !d->vk.GetPhysicalDeviceFeatures2 || !d->vk.GetPhysicalDeviceProperties2) {
        nvg_say(why, why_len, "the driver's instance lacks a core entry point"); goto fail;
    }
    uint32_t np = 0;
    d->vk.EnumeratePhysicalDevices(d->instance, &np, NULL);
    VkPhysicalDevice pds[16];
    if (np > 16) np = 16;
    if (!np || d->vk.EnumeratePhysicalDevices(d->instance, &np, pds) < 0) { nvg_say(why, why_len, "no physical device"); goto fail; }
    for (uint32_t i = 0; i < np && !d->phys; i++) {
        VkPhysicalDeviceProperties p;
        d->vk.GetPhysicalDeviceProperties(pds[i], &p);
        if ((!info->require_vendor || p.vendorID == info->require_vendor) && p.apiVersion >= VK_API_VERSION_1_3) {
            d->phys = pds[i]; d->caps.props = p;
        }
    }
    if (!d->phys) { nvg_say(why, why_len, "no Vulkan 1.3 device of vendor 0x%04x", info->require_vendor); goto fail; }

    uint32_t ne = 0;
    d->vk.EnumerateDeviceExtensionProperties(d->phys, NULL, &ne, NULL);
    VkExtensionProperties *ext = calloc(ne ? ne : 1, sizeof *ext);
    if (!ext || d->vk.EnumerateDeviceExtensionProperties(d->phys, NULL, &ne, ext) < 0) { free(ext); nvg_say(why, why_len, "extensions"); goto fail; }
    const char *want[48]; uint32_t nw = 0;
    if ((d->caps.pipeline_binary = has_ext(ext, ne, "VK_KHR_pipeline_binary"))) want[nw++] = "VK_KHR_pipeline_binary";
    if ((d->caps.external_memory_fd = has_ext(ext, ne, "VK_KHR_external_memory_fd"))) want[nw++] = "VK_KHR_external_memory_fd";
    if (has_ext(ext, ne, "VK_KHR_external_semaphore_fd")) {
        /* only when a timeline semaphore (the only kind nvg-core makes) can be exported and imported as OPAQUE_FD:
         * some implementations have the extension for binary semaphores alone */
        PFN_vkGetPhysicalDeviceExternalSemaphoreProperties esp = (PFN_vkGetPhysicalDeviceExternalSemaphoreProperties)
            info->gipa(d->instance, "vkGetPhysicalDeviceExternalSemaphoreProperties");
        VkSemaphoreTypeCreateInfo ty = { VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, NULL, VK_SEMAPHORE_TYPE_TIMELINE, 0 };
        VkPhysicalDeviceExternalSemaphoreInfo ei = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_SEMAPHORE_INFO, &ty,
                                                     VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT };
        VkExternalSemaphoreProperties ep = { .sType = VK_STRUCTURE_TYPE_EXTERNAL_SEMAPHORE_PROPERTIES };
        if (esp) esp(d->phys, &ei, &ep);
        const VkExternalSemaphoreFeatureFlags both = VK_EXTERNAL_SEMAPHORE_FEATURE_EXPORTABLE_BIT | VK_EXTERNAL_SEMAPHORE_FEATURE_IMPORTABLE_BIT;
        if ((ep.externalSemaphoreFeatures & both) == both && (ep.exportFromImportedHandleTypes & VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT)) {
            d->caps.external_semaphore_fd = 1;
            want[nw++] = "VK_KHR_external_semaphore_fd";
        }
    }
    if ((d->caps.external_memory_host = has_ext(ext, ne, "VK_EXT_external_memory_host"))) want[nw++] = "VK_EXT_external_memory_host";
    if ((d->caps.drm_format_modifier = has_ext(ext, ne, "VK_EXT_image_drm_format_modifier"))) want[nw++] = "VK_EXT_image_drm_format_modifier";
    if ((d->caps.memory_budget = has_ext(ext, ne, "VK_EXT_memory_budget"))) want[nw++] = "VK_EXT_memory_budget";
    /* SEL-003: the card's SM count (MTLDevice's gpuCoreCount) is a property of VK_NV_shader_sm_builtins; reading it needs
     * the extension listed, not enabled */
    const int sm_builtins = has_ext(ext, ne, "VK_NV_shader_sm_builtins");
    const int cuda_launch = has_ext(ext, ne, "VK_NV_cuda_kernel_launch");
    if (info->ngx_exts && info->n_ngx_exts && info->n_ngx_exts <= 12) {
        /* NGX's list, all or nothing (repeats are dropped before vkCreateDevice) */
        uint32_t have = 0;
        for (uint32_t i = 0; i < info->n_ngx_exts; i++) have += info->ngx_exts[i] && has_ext(ext, ne, info->ngx_exts[i]);
        if (have == info->n_ngx_exts) {
            d->caps.ngx = 1;
            for (uint32_t i = 0; i < info->n_ngx_exts; i++) want[nw++] = info->ngx_exts[i];
        } else fprintf(stderr, "nvg: NGX asks for %u device extensions and the driver has %u: no NGX on this device\n",
                       info->n_ngx_exts, have);
    }
    /* the driver's own memory manager: with these it pages device-local allocations out to system memory by priority
     * under pressure, so nothing of ours has to (see nvg_memmgr.h) */
    /* Opt-in (NVG_PAGEABLE=1). With the two extensions on, the driver asks the RM for device-local memory with a profile
     * (flags 0xc10d, attr 0xa3000000, attr2 0x4) that the native heap layer has not been validated for and refuses
     * (errno 95); the driver then dereferences the missing object (K1 24H241 16:41: WindowServer, EXC_BAD_ACCESS at 0x43, a
     * login loop every 5 s). The native layer now admits that profile (native/rm_heap_profile.h, test_heap_profile.c) but no K1 has run
     * it since, so this stays opt-in: NVG_PAGEABLE=1 for the K1 that tries it. */
    /* K1 13-12: MetalTest with NVG_PAGEABLE=1 passes as without it and no NVG_HEAP32_*_REFUSED was logged, so the driver pages
     * by default in the apps (a user account, not WindowServer: the login loop of 24H241 16:41 was WindowServer's, and the
     * compositor keeps the memory it was validated with); NVG_PAGEABLE=1 / =0 forces it on / off anywhere. */
    const char *pg_env = getenv("NVG_PAGEABLE");
    const int pg_on = pg_env ? pg_env[0] == '1'
                    : info->require_vendor == 0x10de && getuid() >= 500 && !(info->app && !strcmp(info->app, "WindowServer"));
    const int pageable_ext = pg_on && d->caps.memory_budget &&
                             has_ext(ext, ne, "VK_EXT_memory_priority") &&
                             has_ext(ext, ne, "VK_EXT_pageable_device_local_memory");
    if (has_ext(ext, ne, "VK_KHR_calibrated_timestamps")) { d->caps.calibrated_timestamps = 1; want[nw++] = "VK_KHR_calibrated_timestamps"; }
    else if (has_ext(ext, ne, "VK_EXT_calibrated_timestamps")) { d->caps.calibrated_timestamps = 2; want[nw++] = "VK_EXT_calibrated_timestamps"; }
    int want_rt = (info->flags & NVG_DEV_RAY_TRACING) && has_ext(ext, ne, "VK_KHR_acceleration_structure") &&
                  has_ext(ext, ne, "VK_KHR_ray_query") && has_ext(ext, ne, "VK_KHR_deferred_host_operations");
    /* texture buffers (MTLTextureTypeTextureBuffer): a [[texture(n)]] reads its descriptor from set 0 (32+n, 480+n), which holds images, so the
     * bands become VK_EXT_mutable_descriptor_type bindings of {image, texel buffer}. pb47 (K1 24H241) measured the layout's resolved words
     * equal to the fixed layout's with this change (same fingerprints). K1 12-12: texture_buffer_offsets passes on the GPU, also together with
     * NVG_TESSELLATION=1, so it is the default where the driver has VK_EXT_mutable_descriptor_type; NVG_TEXEL_BUFFER=0 turns it off */
    const char *tb_env = getenv("NVG_TEXEL_BUFFER");
    const int texel_env = !(tb_env && tb_env[0] == '0');
    const int probe_mut = ((info->flags & NVG_DEV_PROBE) || texel_env) && has_ext(ext, ne, "VK_EXT_mutable_descriptor_type");
    /* ICB by GPU, phase 2 (README-icb.md): only the oracle (NVG_DEV_PROBE) turns VK_EXT_device_generated_commands on, to measure it (pb54) */
    const int want_a8 = has_ext(ext, ne, "VK_KHR_maintenance5");   /* A8Unorm on VK_FORMAT_A8_UNORM_KHR (see the feature query) */
    const int probe_dgc = (info->flags & NVG_DEV_PROBE) && has_ext(ext, ne, "VK_EXT_device_generated_commands") &&
                          has_ext(ext, ne, "VK_KHR_maintenance5");
    /* framebuffer fetch ([[color(n)]]) without copies (docs/ADAPTADORES.md): the attachment itself is read in a feedback loop
     * (VK_EXT_attachment_feedback_loop_layout, enabled per pipeline by VK_EXT_attachment_feedback_loop_dynamic_state) and the draws
     * are ordered by a by-region barrier inside the pass (VK_KHR_dynamic_rendering_local_read). The 620.70.06 driver has the three.
     * K1 13-12 (tools/k1_rendimiento.sh): WindowServer's 258 functions on the GPU give the same runs with it as without (205 OK, the
     * same one hang) and MetalTest the same passes, so it is the default where the driver has the three; NVG_FETCH_LOCAL=0 keeps
     * the copies (nvg_render.c fetch_prepare). Host tests (require_vendor 0) stay opt-in: NVG_FETCH_LOCAL=1. */
    const char *fl_env = getenv("NVG_FETCH_LOCAL");
    /* K1 14-dic (NVGFB 0642): Launchpad's background came out transparent instead of blurred, first K1 with this default in
     * WindowServer. ws_gpu proves runs, not pixels (audit 14-dic, 2508c38b:docs/historico/AUDITORIA-VISUAL.md #5), and a feedback loop gives no
     * order between overlapping fragments of one draw, which Metal's fetch has: WindowServer keeps the copies until a pixel
     * comparison shows both the same; the apps keep it. NVG_FETCH_LOCAL=1 forces it on, =0 off. */
    const int fl_ws = info->app && !strcmp(info->app, "WindowServer");
    d->ws = fl_ws;
    const int fl_on = fl_env ? fl_env[0] == '1' : info->require_vendor == 0x10de && !fl_ws;
    /* PA8: fill mode and depth clip as dynamic state (the driver's VK_EXT_extended_dynamic_state3) instead of pipeline
     * variants; NVG_DYN_FILL_CLAMP=0 keeps the variants */
    const char *dfc_env = getenv("NVG_DYN_FILL_CLAMP");
    const int want_eds3 = !(dfc_env && dfc_env[0] == '0') && has_ext(ext, ne, "VK_EXT_extended_dynamic_state3");
    const int want_floop = fl_on && has_ext(ext, ne, "VK_EXT_attachment_feedback_loop_layout") &&
                           has_ext(ext, ne, "VK_EXT_attachment_feedback_loop_dynamic_state") &&
                           has_ext(ext, ne, "VK_KHR_dynamic_rendering_local_read");
    /* Metal 3 mesh pipelines ([object +] mesh + fragment) on the driver's VK_EXT_mesh_shader. The mesh stage widens the graphics
     * layout and its fingerprint (as tessellation did, pb48/pb50); mesh with resources, indirect, ICB and object functions pass on
     * the GPU (AUDITORIA-REFERENCIA M11/M40, render 250/250 with it). On by default as tessellation is: NVGMetal's own processes
     * except the compositor and system accounts (WindowServer keeps the layout it was validated on and draws no mesh);
     * NVG_MESH=0 / =1 forces it off / on anywhere. Host tests (require_vendor 0) stay opt-in. */
    const char *mesh_env = getenv("NVG_MESH");
    int mesh_on = mesh_env && mesh_env[0] == '1';
    if (!mesh_env && info->require_vendor == 0x10de && getuid() >= 500 && !(info->app && !strcmp(info->app, "WindowServer"))) mesh_on = 1;
    const int want_mesh = mesh_on && has_ext(ext, ne, "VK_EXT_mesh_shader");
    /* [[barycentric_coord]] (AIR S7): the driver's VK_KHR_fragment_shader_barycentric, enabled where it is offered */
    const int want_bary = has_ext(ext, ne, "VK_KHR_fragment_shader_barycentric");
    /* raster order groups (AIR S6): fragment shader interlock, pixel ordered, as NVIDIA's compiler lowers it (begin/end.psi) */
    const int want_fsi = has_ext(ext, ne, "VK_EXT_fragment_shader_interlock");
    /* programmable sample positions (Metal's setSamplePositions:count:): VK_EXT_sample_locations (no feature struct) */
    const int want_sloc = has_ext(ext, ne, "VK_EXT_sample_locations");
    uint32_t divisor = has_ext(ext, ne, "VK_KHR_vertex_attribute_divisor") ? 1 : has_ext(ext, ne, "VK_EXT_vertex_attribute_divisor") ? 2 : 0;
    const int gp_khr = has_ext(ext, ne, "VK_KHR_global_priority"), gp_ext = has_ext(ext, ne, "VK_EXT_global_priority");
    free(ext);
    if ((info->flags & NVG_DEV_EXPORTABLE_TIMELINE) && !d->caps.external_semaphore_fd) {
        nvg_say(why, why_len, "an exportable timeline was asked for and the device lacks VK_KHR_external_semaphore_fd"); goto fail;
    }

    /* features, as the driver reports them: the required ones, then the optional ones it has */
    VkPhysicalDeviceVertexAttributeDivisorFeaturesEXT fdiv = {   /* same layout and sType as the KHR struct */
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_FEATURES_EXT };
    /* ray tracing (nvg_rt.h) is opt-in: the proprietary driver loads its CUDA module for a device that enables it */
    VkPhysicalDeviceAccelerationStructureFeaturesKHR fas = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR };
    VkPhysicalDeviceRayQueryFeaturesKHR frq = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR };
    VkPhysicalDevicePageableDeviceLocalMemoryFeaturesEXT fpg = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PAGEABLE_DEVICE_LOCAL_MEMORY_FEATURES_EXT };
    VkPhysicalDeviceMemoryPriorityFeaturesEXT fmp = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PRIORITY_FEATURES_EXT };
    VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT fmut = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT };
    void *ftail = divisor ? (void *)&fdiv : NULL;
    if (probe_mut) { fmut.pNext = ftail; ftail = &fmut; }
    if (pageable_ext) { fpg.pNext = ftail; fmp.pNext = &fpg; ftail = &fmp; }
    if (want_rt) { frq.pNext = ftail; fas.pNext = &frq; ftail = &fas; }
    /* VkPhysicalDeviceDeviceGeneratedCommandsFeaturesEXT and ...Maintenance5FeaturesKHR, spelled out so older headers build them too */
    struct { VkStructureType sType; void *pNext; VkBool32 dgc, dynamic_layout; } fdgc = { (VkStructureType)1000572000, NULL, 0, 0 };
    struct { VkStructureType sType; void *pNext; VkBool32 m5; } fm5 = { (VkStructureType)1000470000, NULL, 0 };
    /* A8Unorm as a render target and shader-written (audit 14-dic: CoreAnimation's text and badge masks): the driver's
     * VK_FORMAT_A8_UNORM_KHR (VK_KHR_maintenance5) with color attachment and blending */
    if (probe_dgc) { fdgc.pNext = ftail; fm5.pNext = &fdgc; ftail = &fm5; }
    else if (want_a8) { fm5.pNext = ftail; ftail = &fm5; }
    /* the three feature structs of the fetch without copies, spelled out (local_read is newer than some headers) */
    struct { VkStructureType sType; void *pNext; VkBool32 on; } ffl = { (VkStructureType)1000339000, NULL, 0 },   /* ..._ATTACHMENT_FEEDBACK_LOOP_LAYOUT_FEATURES_EXT */
        ffd = { (VkStructureType)1000524000, NULL, 0 },   /* ..._ATTACHMENT_FEEDBACK_LOOP_DYNAMIC_STATE_FEATURES_EXT */
        flr = { (VkStructureType)1000232000, NULL, 0 };   /* ..._DYNAMIC_RENDERING_LOCAL_READ_FEATURES_KHR */
    if (want_floop) { ffl.pNext = ftail; ffd.pNext = &ffl; flr.pNext = &ffd; ftail = &flr; }
    VkPhysicalDeviceExtendedDynamicState3FeaturesEXT feds3 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT };
    if (want_eds3) { feds3.pNext = ftail; ftail = &feds3; }
    VkPhysicalDeviceMeshShaderFeaturesEXT fmesh = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT };
    if (want_mesh) { fmesh.pNext = ftail; ftail = &fmesh; }
    /* VkPhysicalDeviceFragmentShaderBarycentricFeaturesKHR, spelled out for older headers */
    struct { VkStructureType sType; void *pNext; VkBool32 on; } fbary = { (VkStructureType)1000203000, NULL, 0 };
    if (want_bary) { fbary.pNext = ftail; ftail = &fbary; }
    struct { VkStructureType sType; void *pNext; VkBool32 sample, pixel, rate; } ffsi = { (VkStructureType)1000251000, NULL, 0, 0, 0 };
    if (want_fsi) { ffsi.pNext = ftail; ftail = &ffsi; }
    /* multiview (core 1.1): Metal's vertex amplification (M10) */
    VkPhysicalDeviceMultiviewFeatures fmv = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES, .pNext = ftail };
    ftail = &fmv;
    VkPhysicalDeviceVulkan13Features f13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .pNext = ftail };
    VkPhysicalDeviceVulkan12Features f12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &f13 };
    VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f12 };
    d->vk.GetPhysicalDeviceFeatures2(d->phys, &f2);
    /* the heap (set 2) needs descriptor indexing with update after bind on every band it has */
    const char *missing = !f12.timelineSemaphore ? "timelineSemaphore" : !f13.synchronization2 ? "synchronization2"
                        : !f12.bufferDeviceAddress ? "bufferDeviceAddress" : !f2.features.shaderInt64 ? "shaderInt64"
                        : !f13.dynamicRendering ? "dynamicRendering"
                        : !f12.runtimeDescriptorArray ? "runtimeDescriptorArray"
                        : !f12.descriptorBindingPartiallyBound ? "descriptorBindingPartiallyBound"
                        : !f12.descriptorBindingUpdateUnusedWhilePending ? "descriptorBindingUpdateUnusedWhilePending"
                        : !f12.descriptorBindingSampledImageUpdateAfterBind ? "descriptorBindingSampledImageUpdateAfterBind"
                        : !f12.descriptorBindingStorageImageUpdateAfterBind ? "descriptorBindingStorageImageUpdateAfterBind"
                        : !f12.descriptorBindingUniformTexelBufferUpdateAfterBind ? "descriptorBindingUniformTexelBufferUpdateAfterBind"
                        : !f12.descriptorBindingStorageTexelBufferUpdateAfterBind ? "descriptorBindingStorageTexelBufferUpdateAfterBind"
                        : !f12.shaderSampledImageArrayNonUniformIndexing ? "shaderSampledImageArrayNonUniformIndexing"
                        : !f12.shaderStorageImageArrayNonUniformIndexing ? "shaderStorageImageArrayNonUniformIndexing" : NULL;
    if (missing) { nvg_say(why, why_len, "the device lacks %s", missing); goto fail; }
    {   /* the heap's counts against the update-after-bind limits (the bands of set 0/1 count in the same stage) */
        VkPhysicalDeviceVulkan12Properties p12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES };
        VkPhysicalDeviceExternalMemoryHostPropertiesEXT ph = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT };
        VkPhysicalDeviceVulkan13Properties p13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES };
        VkPhysicalDeviceVulkan11Properties p11 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES, .pNext = &p13 };
        p12.pNext = &p11;
        if (d->caps.external_memory_host) p13.pNext = &ph;
        VkPhysicalDeviceAccelerationStructurePropertiesKHR pas = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR };
        if (want_rt && fas.accelerationStructure && frq.rayQuery) { pas.pNext = p13.pNext; p13.pNext = &pas; }
        VkPhysicalDeviceShaderSMBuiltinsPropertiesNV psm = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_SM_BUILTINS_PROPERTIES_NV };
        if (sm_builtins) { psm.pNext = p13.pNext; p13.pNext = &psm; }
        /* VK_NV_cuda_kernel_launch's properties live in vulkan_beta.h, which not every Vulkan SDK ships: the same layout,
         * by its registry number (VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CUDA_KERNEL_LAUNCH_PROPERTIES_NV = 1000307004) */
        struct { VkStructureType sType; void *pNext; uint32_t computeCapabilityMinor, computeCapabilityMajor; } pcc =
            { .sType = (VkStructureType)1000307004 };
        if (cuda_launch) { pcc.pNext = p13.pNext; p13.pNext = &pcc; }
        VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &p12 };
        d->vk.GetPhysicalDeviceProperties2(d->phys, &p2);
        d->caps.sm_count = sm_builtins ? psm.shaderSMCount : 0;
        if (cuda_launch) { d->caps.cc_major = pcc.computeCapabilityMajor; d->caps.cc_minor = pcc.computeCapabilityMinor; }
        if (want_rt && fas.accelerationStructure && frq.rayQuery) {
            d->caps.as_scratch_align = pas.minAccelerationStructureScratchOffsetAlignment ? pas.minAccelerationStructureScratchOffsetAlignment : 1;
            d->caps.as_max_geometries = pas.maxGeometryCount > UINT32_MAX ? UINT32_MAX : (uint32_t)pas.maxGeometryCount;
            d->caps.as_max_primitives = pas.maxPrimitiveCount; d->caps.as_max_instances = pas.maxInstanceCount;
        }
        d->caps.host_pointer_alignment = d->caps.external_memory_host ? ph.minImportedHostPointerAlignment : 0;
        d->caps.max_buffer_size = p13.maxBufferSize;
        d->caps.max_allocation_size = p11.maxMemoryAllocationSize;
        const uint64_t sampled = NVG_BIND_TEXTURE_COUNT + (uint64_t)NVG_HEAP_SAMPLED_IMAGES + NVG_HEAP_UNIFORM_TEXELS;
        const uint64_t storage = NVG_BIND_STORAGE_COUNT + (uint64_t)NVG_HEAP_STORAGE_IMAGES + NVG_HEAP_STORAGE_TEXELS;
        const uint64_t samplers = NVG_BIND_SAMPLER_COUNT + (uint64_t)NVG_HEAP_SAMPLERS;
        const char *lim = p12.maxPerStageDescriptorUpdateAfterBindSampledImages < sampled ? "sampled images"
                        : p12.maxPerStageDescriptorUpdateAfterBindStorageImages < storage ? "storage images"
                        : p12.maxPerStageDescriptorUpdateAfterBindSamplers < samplers ? "samplers"
                        : p12.maxPerStageUpdateAfterBindResources < sampled + storage + samplers + 1 ? "resources" : NULL;
        if (lim) {
            nvg_say(why, why_len, "the heap's %s pass the device's update-after-bind limits", lim); goto fail;
        }
        d->caps.uab_sampled_images = p12.maxPerStageDescriptorUpdateAfterBindSampledImages;
        d->caps.uab_storage_images = p12.maxPerStageDescriptorUpdateAfterBindStorageImages;
        d->caps.uab_samplers = p12.maxPerStageDescriptorUpdateAfterBindSamplers;
        d->caps.uab_resources = p12.maxPerStageUpdateAfterBindResources;
    }
    d->caps.sampler_anisotropy = f2.features.samplerAnisotropy;
    d->caps.image_cube_array = f2.features.imageCubeArray;
    d->caps.texture_bc = f2.features.textureCompressionBC;
    d->caps.storage_read_without_format = f2.features.shaderStorageImageReadWithoutFormat;
    d->caps.storage_write_without_format = f2.features.shaderStorageImageWriteWithoutFormat;
    d->caps.storage_multisample = f2.features.shaderStorageImageMultisample;
    d->caps.mirror_clamp_to_edge = f12.samplerMirrorClampToEdge;
    d->caps.filter_minmax = f12.samplerFilterMinmax;
    d->caps.independent_blend = f2.features.independentBlend;
    d->caps.dual_src_blend = f2.features.dualSrcBlend;
    d->caps.fill_mode_non_solid = f2.features.fillModeNonSolid;
    d->caps.depth_clamp = f2.features.depthClamp;
    d->caps.depth_bias_clamp = f2.features.depthBiasClamp;
    d->caps.depth_bounds = f2.features.depthBounds;
    d->caps.alpha_to_one = f2.features.alphaToOne;
    d->caps.multi_viewport = f2.features.multiViewport;
    d->caps.occlusion_query_precise = f2.features.occlusionQueryPrecise;
    d->caps.draw_indirect_first_instance = f2.features.drawIndirectFirstInstance;
    d->caps.multi_draw_indirect = f2.features.multiDrawIndirect;   /* M12 phase 2: one indirect draw per ICB candidate */
    d->caps.fragment_stores = f2.features.fragmentStoresAndAtomics;
    d->caps.vertex_stores = f2.features.vertexPipelineStoresAndAtomics;
    if (want_rt && fas.accelerationStructure && frq.rayQuery && f12.bufferDeviceAddress) {
        d->caps.accel_struct = d->caps.ray_query = 1;
        want[nw++] = "VK_KHR_acceleration_structure"; want[nw++] = "VK_KHR_ray_query"; want[nw++] = "VK_KHR_deferred_host_operations";
        d->extra_usage |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR |
                         VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
    }
    if (pageable_ext && fpg.pageableDeviceLocalMemory && fmp.memoryPriority) {
        d->caps.pageable = 1;
        want[nw++] = "VK_EXT_memory_priority"; want[nw++] = "VK_EXT_pageable_device_local_memory";
    }
    if (divisor && fdiv.vertexAttributeInstanceRateDivisor) {
        d->caps.vertex_divisor = divisor;
        d->caps.vertex_divisor_zero = fdiv.vertexAttributeInstanceRateZeroDivisor;
        want[nw++] = divisor == 1 ? "VK_KHR_vertex_attribute_divisor" : "VK_EXT_vertex_attribute_divisor";
    }

    /* one queue that does graphics and compute (Metal's queues are logical: nvg_cq) */
    uint32_t nq = 0, family = UINT32_MAX;
    d->vk.GetPhysicalDeviceQueueFamilyProperties(d->phys, &nq, NULL);
    VkQueueFamilyProperties qp[16];
    if (nq > 16) nq = 16;
    d->vk.GetPhysicalDeviceQueueFamilyProperties(d->phys, &nq, qp);
    for (uint32_t i = 0; i < nq && family == UINT32_MAX; i++)
        if ((qp[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT))
            family = i;
    if (family == UINT32_MAX) { nvg_say(why, why_len, "no graphics and compute queue family"); goto fail; }
    d->caps.queue_family = family;
    /* placement sparse resources (nvg_psparse.c): the driver binds 64 KiB tiles on this queue */
    d->caps.sparse = (qp[family].queueFlags & VK_QUEUE_SPARSE_BINDING_BIT) && f2.features.sparseBinding &&
                     f2.features.sparseResidencyBuffer && f2.features.sparseResidencyImage2D && f2.features.sparseResidencyAliased;
    d->caps.sparse_3d = d->caps.sparse && f2.features.sparseResidencyImage3D;
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, family, 1, &prio };
    /* M33 Game Mode: ask the driver for a high-priority queue; it decides what that is on the GPU (nvg_game_priority.h) */
    VkDeviceQueueGlobalPriorityCreateInfoKHR gpri = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_GLOBAL_PRIORITY_CREATE_INFO_KHR };
    {
        const int khr = gp_khr, ext_gp = !khr && gp_ext;
        const char *genv = getenv("NVG_GAME_GPU_PRIORITY");
        if (genv && (khr || ext_gp)) {
            uint32_t sup[VK_MAX_GLOBAL_PRIORITY_SIZE_KHR], nsup = 0;
            PFN_vkGetPhysicalDeviceQueueFamilyProperties2 q2 =
                (PFN_vkGetPhysicalDeviceQueueFamilyProperties2)nvg_dev_iproc(d, "vkGetPhysicalDeviceQueueFamilyProperties2");
            if (khr && q2 && nq) {
                VkQueueFamilyGlobalPriorityPropertiesKHR gp[16];
                VkQueueFamilyProperties2 qp2[16];
                for (uint32_t i = 0; i < nq; i++) {
                    gp[i] = (VkQueueFamilyGlobalPriorityPropertiesKHR){ .sType = VK_STRUCTURE_TYPE_QUEUE_FAMILY_GLOBAL_PRIORITY_PROPERTIES_KHR };
                    qp2[i] = (VkQueueFamilyProperties2){ .sType = VK_STRUCTURE_TYPE_QUEUE_FAMILY_PROPERTIES_2, .pNext = &gp[i] };
                }
                uint32_t n2 = nq;
                q2(d->phys, &n2, qp2);
                if (family < n2)
                    for (uint32_t i = 0; i < gp[family].priorityCount && i < VK_MAX_GLOBAL_PRIORITY_SIZE_KHR; i++)
                        sup[nsup++] = (uint32_t)gp[family].priorities[i];
            }
            const uint32_t want_p = nvg_game_priority_pick(genv, (info->flags & NVG_DEV_GAME) != 0, info->app, sup, nsup);
            if (want_p) {
                gpri.globalPriority = (VkQueueGlobalPriorityKHR)want_p;
                qci.pNext = &gpri;
                want[nw++] = khr ? "VK_KHR_global_priority" : "VK_EXT_global_priority";
                d->caps.global_priority = want_p;
            } else if (nvg_game_priority_pick(genv, (info->flags & NVG_DEV_GAME) != 0, info->app, NULL, 0)) fprintf(stderr, "nvg: Game Mode: no queue priority asked (%u offered by the driver for family %u)\n", nsup, family);
        } else if (nvg_game_priority_pick(genv, (info->flags & NVG_DEV_GAME) != 0, info->app, NULL, 0)) fprintf(stderr, "nvg: Game Mode: the driver offers no global_priority extension\n");
    }
    VkPhysicalDeviceVertexAttributeDivisorFeaturesEXT ediv = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_FEATURES_EXT,
        .vertexAttributeInstanceRateDivisor = VK_TRUE, .vertexAttributeInstanceRateZeroDivisor = fdiv.vertexAttributeInstanceRateZeroDivisor };
    VkPhysicalDeviceVulkan13Features e13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
                                             .pNext = d->caps.vertex_divisor ? &ediv : NULL, .synchronization2 = VK_TRUE,
                                             .dynamicRendering = VK_TRUE };
    VkPhysicalDeviceAccelerationStructureFeaturesKHR eas = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR,
                                                             .accelerationStructure = VK_TRUE };
    VkPhysicalDeviceRayQueryFeaturesKHR erq = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR, .rayQuery = VK_TRUE };
    if (d->caps.accel_struct) { eas.pNext = e13.pNext; erq.pNext = &eas; e13.pNext = &erq; }
    VkPhysicalDevicePageableDeviceLocalMemoryFeaturesEXT epg = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PAGEABLE_DEVICE_LOCAL_MEMORY_FEATURES_EXT,
                                                                 .pageableDeviceLocalMemory = VK_TRUE };
    VkPhysicalDeviceMemoryPriorityFeaturesEXT emp = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PRIORITY_FEATURES_EXT,
                                                      .memoryPriority = VK_TRUE };
    if (d->caps.pageable) { epg.pNext = e13.pNext; emp.pNext = &epg; e13.pNext = &emp; }
    VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT emut = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT,
                                                              .mutableDescriptorType = VK_TRUE };
    if (probe_mut && fmut.mutableDescriptorType) {
        d->caps.mutable_descriptors = 1;
        emut.pNext = e13.pNext; e13.pNext = &emut;
        want[nw++] = "VK_EXT_mutable_descriptor_type";
        if (texel_env) {
            d->caps.texel_buffers = 1;
            d->extra_usage |= VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT;
        }
    }
    struct { VkStructureType sType; void *pNext; VkBool32 dgc, dynamic_layout; } edgc = { (VkStructureType)1000572000, NULL, VK_TRUE,
                                                                                        fdgc.dynamic_layout };
    struct { VkStructureType sType; void *pNext; VkBool32 m5; } em5 = { (VkStructureType)1000470000, NULL, VK_TRUE };
    const int m5_on = (probe_dgc && fdgc.dgc && fm5.m5) || (want_a8 && fm5.m5);
    if (probe_dgc && fdgc.dgc && fm5.m5) {
        d->caps.dgc = 1;
        edgc.pNext = e13.pNext; em5.pNext = &edgc; e13.pNext = &em5;
        want[nw++] = "VK_EXT_device_generated_commands";
        want[nw++] = "VK_KHR_maintenance5";
    } else if (m5_on) {
        em5.pNext = e13.pNext; e13.pNext = &em5;
        want[nw++] = "VK_KHR_maintenance5";
    }
    struct { VkStructureType sType; void *pNext; VkBool32 on; } efl = { (VkStructureType)1000339000, NULL, VK_TRUE },
        efd = { (VkStructureType)1000524000, NULL, VK_TRUE }, elr = { (VkStructureType)1000232000, NULL, VK_TRUE };
    VkPhysicalDeviceExtendedDynamicState3FeaturesEXT eeds3 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT };
    if (want_eds3 && feds3.extendedDynamicState3PolygonMode && feds3.extendedDynamicState3DepthClampEnable) {
        d->caps.dyn_fill_clamp = 1;
        eeds3.extendedDynamicState3PolygonMode = VK_TRUE; eeds3.extendedDynamicState3DepthClampEnable = VK_TRUE;
        eeds3.pNext = e13.pNext; e13.pNext = &eeds3;
        want[nw++] = "VK_EXT_extended_dynamic_state3";
        fprintf(stderr, "nvg: fill mode and depth clamp as dynamic state (extended_dynamic_state3)\n");
    }
    if (want_floop && ffl.on && ffd.on && flr.on) {
        d->caps.fetch_local = 1;
        efl.pNext = e13.pNext; efd.pNext = &efl; elr.pNext = &efd; e13.pNext = &elr;
        want[nw++] = "VK_EXT_attachment_feedback_loop_layout";
        want[nw++] = "VK_EXT_attachment_feedback_loop_dynamic_state";
        want[nw++] = "VK_KHR_dynamic_rendering_local_read";
        fprintf(stderr, "nvg: framebuffer fetch without copies (feedback loop + dynamic_rendering_local_read)\n");
    } else if (fl_on) {
        fprintf(stderr, "nvg: fetch without copies asked but the device lacks %s: framebuffer fetch by copies\n",
                !want_floop ? "one of the three extensions" : "a feature of them");
    }
    /* mesh shaders: the mesh stage, and the task stage for Metal's object functions (set 3 of the object layout) when the
     * device has it */
    VkPhysicalDeviceMeshShaderFeaturesEXT emesh = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT, .meshShader = VK_TRUE };
    if (want_mesh && fmesh.meshShader) {
        d->caps.mesh_layout = 1;
        d->caps.task_stage = fmesh.taskShader ? 1 : 0;
        emesh.taskShader = fmesh.taskShader;
        emesh.pNext = e13.pNext; e13.pNext = &emesh;
        want[nw++] = "VK_EXT_mesh_shader";
        VkPhysicalDeviceMeshShaderPropertiesEXT mp = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_PROPERTIES_EXT };
        VkPhysicalDeviceProperties2 mp2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &mp };
        PFN_vkGetPhysicalDeviceProperties2 gp2 = (PFN_vkGetPhysicalDeviceProperties2)nvg_dev_iproc(d, "vkGetPhysicalDeviceProperties2");
        if (gp2) {
            gp2(d->phys, &mp2);
            d->caps.max_mesh_invocations = mp.maxMeshWorkGroupInvocations;
            memcpy(d->caps.max_mesh_groups, mp.maxMeshWorkGroupCount, sizeof d->caps.max_mesh_groups);
            d->caps.max_task_invocations = mp.maxTaskWorkGroupInvocations;
            memcpy(d->caps.max_task_groups, mp.maxTaskWorkGroupCount, sizeof d->caps.max_task_groups);
            d->caps.max_task_shared = mp.maxTaskSharedMemorySize;
        }
    } else if (mesh_env && mesh_env[0] == '1') fprintf(stderr, "nvg: NVG_MESH=1 but the device lacks VK_EXT_mesh_shader or meshShader\n");
    struct { VkStructureType sType; void *pNext; VkBool32 on; } ebary = { (VkStructureType)1000203000, NULL, VK_TRUE };
    struct { VkStructureType sType; void *pNext; VkBool32 sample, pixel, rate; } efsi = { (VkStructureType)1000251000, NULL, VK_FALSE, VK_TRUE, VK_FALSE };
    if (want_sloc) {
        PFN_vkGetPhysicalDeviceProperties2 sp2 = (PFN_vkGetPhysicalDeviceProperties2)nvg_dev_iproc(d, "vkGetPhysicalDeviceProperties2");
        /* VkPhysicalDeviceSampleLocationsPropertiesEXT, spelled out */
        struct { VkStructureType sType; void *pNext; VkSampleCountFlags counts; VkExtent2D grid; float range[2]; uint32_t bits; VkBool32 variable; }
            slp = { (VkStructureType)1000143003, NULL, 0, { 0, 0 }, { 0, 0 }, 0, 0 };
        VkPhysicalDeviceProperties2 pp2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &slp };
        if (sp2) {
            sp2(d->phys, &pp2);
            if (slp.counts && slp.range[1] >= 0.9375f) {
                d->caps.sample_locations = slp.counts;
                want[nw++] = "VK_EXT_sample_locations";
            }
        }
    }
    if (want_fsi && ffsi.pixel) {
        d->caps.fs_interlock = 1;
        efsi.pNext = e13.pNext; e13.pNext = &efsi;
        want[nw++] = "VK_EXT_fragment_shader_interlock";
    }
    VkPhysicalDeviceMultiviewFeatures emv = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES, .multiview = VK_TRUE };
    if (fmv.multiview) {
        VkPhysicalDeviceMultiviewProperties mvp = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_PROPERTIES };
        VkPhysicalDeviceProperties2 mvp2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &mvp };
        PFN_vkGetPhysicalDeviceProperties2 vp2 = (PFN_vkGetPhysicalDeviceProperties2)nvg_dev_iproc(d, "vkGetPhysicalDeviceProperties2");
        if (vp2) vp2(d->phys, &mvp2);
        d->caps.multiview = mvp.maxMultiviewViewCount > 32 ? 32 : mvp.maxMultiviewViewCount;
        if (d->caps.multiview > 1) { emv.pNext = e13.pNext; e13.pNext = &emv; }
        else d->caps.multiview = 0;
    }
    if (want_bary && fbary.on) {
        d->caps.barycentrics = 1;
        ebary.pNext = e13.pNext; e13.pNext = &ebary;
        want[nw++] = "VK_KHR_fragment_shader_barycentric";
    }
    /* B5: device rebuild after a loss: every allocation exportable as OPAQUE_FD and, with bufferDeviceAddressCaptureReplay,
     * made again at the same GPU addresses. Validated on the GPU (K1 17-dic G1: a real Xid 109 in one process, rebuilt at the
     * same addresses, bytes kept, WindowServer untouched; reinicio35 26-dic: a real Xid in WindowServer itself, rebuilt with
     * the session kept), so on by default in every process where the driver has NVIDIA's device, the compositor included, as
     * the reference brings its recovery (nvg_recover_wanted). NVG_RECOVER=0 / =1 forces it off / on anywhere.
     * NVG_RECOVER_TEST=1 (host tests: lavapipe has no capture replay) rebuilds with moved addresses. */
    {
        const char *rec = getenv("NVG_RECOVER"), *rtest = getenv("NVG_RECOVER_TEST");
        if (nvg_recover_wanted(rec, info->require_vendor) && d->caps.external_memory_fd)
            d->recover = f12.bufferDeviceAddressCaptureReplay ? 1 : rtest && rtest[0] == '1' ? 2 : 0;
        /* the rebuild's own device: the mode of the one it replaces, whatever the environment says now */
        if (info->flags & NVG_DEV_REBUILT_SAME) d->recover = d->caps.external_memory_fd && f12.bufferDeviceAddressCaptureReplay ? 1 : 0;
        if (info->flags & NVG_DEV_REBUILT_MOVED) d->recover = d->caps.external_memory_fd ? 2 : 0;
    }
    VkPhysicalDeviceVulkan12Features e12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &e13,
                                             .timelineSemaphore = VK_TRUE, .bufferDeviceAddress = VK_TRUE,
                                             .descriptorIndexing = f12.descriptorIndexing,
                                             .runtimeDescriptorArray = VK_TRUE, .descriptorBindingPartiallyBound = VK_TRUE,
                                             .descriptorBindingUpdateUnusedWhilePending = VK_TRUE,
                                             .descriptorBindingSampledImageUpdateAfterBind = VK_TRUE,
                                             .descriptorBindingStorageImageUpdateAfterBind = VK_TRUE,
                                             .descriptorBindingUniformTexelBufferUpdateAfterBind = VK_TRUE,
                                             .descriptorBindingStorageTexelBufferUpdateAfterBind = VK_TRUE,
                                             .shaderSampledImageArrayNonUniformIndexing = VK_TRUE,
                                             .shaderStorageImageArrayNonUniformIndexing = VK_TRUE,
                                             .samplerMirrorClampToEdge = f12.samplerMirrorClampToEdge,
                                             .samplerFilterMinmax = f12.samplerFilterMinmax,
                                             /* [[render_target_array_index]] and [[viewport_array_index]] from a vertex function */
                                             .shaderOutputViewportIndex = f12.shaderOutputViewportIndex,
                                             .shaderOutputLayer = f12.shaderOutputLayer };
    e12.bufferDeviceAddressCaptureReplay = d->recover == 1;
    /* VkPhysicalDevicePipelineBinaryFeaturesKHR, spelled out so older headers build it too */
    struct { VkStructureType sType; void *pNext; VkBool32 pipelineBinaries; } epb = {
        (VkStructureType)1000483000 /* VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_BINARY_FEATURES_KHR */, &e12, VK_TRUE };
    VkPhysicalDeviceFeatures2 e2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
                                     .pNext = d->caps.pipeline_binary ? (void *)&epb : (void *)&e12 };
    e2.features.shaderInt64 = VK_TRUE;
    if (d->caps.sparse) {
        e2.features.sparseBinding = e2.features.sparseResidencyBuffer = VK_TRUE;
        e2.features.sparseResidencyImage2D = e2.features.sparseResidencyAliased = VK_TRUE;
        e2.features.sparseResidencyImage3D = d->caps.sparse_3d ? VK_TRUE : VK_FALSE;
    }
    e2.features.samplerAnisotropy = f2.features.samplerAnisotropy;
    e2.features.imageCubeArray = f2.features.imageCubeArray;
    e2.features.textureCompressionBC = f2.features.textureCompressionBC;
    e2.features.shaderStorageImageReadWithoutFormat = f2.features.shaderStorageImageReadWithoutFormat;
    e2.features.shaderStorageImageWriteWithoutFormat = f2.features.shaderStorageImageWriteWithoutFormat;
    e2.features.shaderStorageImageMultisample = f2.features.shaderStorageImageMultisample;
    e2.features.independentBlend = f2.features.independentBlend;
    e2.features.dualSrcBlend = f2.features.dualSrcBlend;
    e2.features.fillModeNonSolid = f2.features.fillModeNonSolid;
    e2.features.depthClamp = f2.features.depthClamp;
    e2.features.depthBiasClamp = f2.features.depthBiasClamp;
    e2.features.depthBounds = f2.features.depthBounds;
    e2.features.alphaToOne = f2.features.alphaToOne;
    e2.features.multiViewport = f2.features.multiViewport;
    e2.features.occlusionQueryPrecise = f2.features.occlusionQueryPrecise;
    e2.features.drawIndirectFirstInstance = f2.features.drawIndirectFirstInstance;
    e2.features.multiDrawIndirect = f2.features.multiDrawIndirect;
    e2.features.fragmentStoresAndAtomics = f2.features.fragmentStoresAndAtomics;
    e2.features.vertexPipelineStoresAndAtomics = f2.features.vertexPipelineStoresAndAtomics;
    /* tessellation (drawPatches, MTLTessellation*): the graphics layout is widened to the control and evaluation stages (set 0's bands, the heap, the
     * push range), which changes its fingerprint (pb48: aaa9e14284127e48 against 539be6755f7e8500); pb50/pb51 measured the widened one, and the
     * full MetalTest pass on the GPU (K1 12-12, empty pipeline cache, 41 PASS 0 FAIL with it, 40 PASS and the tessellation test without) is the
     * validation. On by default in NVGMetal's own processes except the compositor and system accounts (WindowServer keeps the layout it was
     * validated on and never tessellates); NVG_TESSELLATION=0 / =1 forces it off / on anywhere. Host tests (require_vendor 0) stay opt-in. */
    const char *tess_env = getenv("NVG_TESSELLATION");
    int tess_on = tess_env && tess_env[0] == '1';
    if (!tess_env && info->require_vendor == 0x10de && getuid() >= 500 && !(info->app && !strcmp(info->app, "WindowServer"))) tess_on = 1;
    if (((info->flags & NVG_DEV_PROBE) || tess_on) && f2.features.tessellationShader) {
        e2.features.tessellationShader = VK_TRUE; d->caps.tessellation = 1;
        if (tess_on) d->caps.tess_layout = 1;
    }
    {   /* NGX's extensions may repeat one asked for above or below (push descriptors, maintenance): each name once */
        uint32_t n = 0;
        for (uint32_t i = 0; i < nw; i++) {
            int dup = 0;
            for (uint32_t k = 0; k < n; k++) dup |= !strcmp(want[k], want[i]);
            if (!dup) want[n++] = want[i];
        }
        nw = n;
    }
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &e2, 0, 1, &qci, 0, NULL, nw, want, NULL };
    r = d->vk.CreateDevice(d->phys, &dci, NULL, &d->dev);
    if (r == VK_ERROR_NOT_PERMITTED_KHR && qci.pNext == &gpri) {   /* the driver keeps that priority for privileged processes */
        fprintf(stderr, "nvg: queue priority %u not permitted by the driver; default priority\n", d->caps.global_priority);
        qci.pNext = NULL;
        d->caps.global_priority = 0;
        r = d->vk.CreateDevice(d->phys, &dci, NULL, &d->dev);
    } else if (!r && qci.pNext == &gpri) fprintf(stderr, "nvg: Game Mode: queue priority %u (driver's choice on the GPU)\n", d->caps.global_priority);
    if (r) { nvg_say(why, why_len, "vkCreateDevice: %d", r); d->dev = VK_NULL_HANDLE; goto fail; }
    d->gdpa = d->vk.GetDeviceProcAddr;
    if (d->recover) {
        d->mem_capture = (PFN_vkGetDeviceMemoryOpaqueCaptureAddress)d->gdpa(d->dev, "vkGetDeviceMemoryOpaqueCaptureAddress");
        d->buf_capture = (PFN_vkGetBufferOpaqueCaptureAddress)d->gdpa(d->dev, "vkGetBufferOpaqueCaptureAddress");
        if (d->recover == 1 && (!d->mem_capture || !d->buf_capture)) d->recover = 0;
        fprintf(stderr, "nvg: device rebuild armed (%s)\n", d->recover == 1 ? "same GPU addresses" : d->recover ? "test: addresses move" : "off: no capture entry points");
#ifdef __APPLE__
        /* WindowServer's stderr goes nowhere: that it is armed there is only seen in the unified log */
        if (!strcmp(getprogname(), "WindowServer")) nvg_log("NVGMetal: recovery after a GPU fault %s", d->recover ? "armed" : "off: no capture entry points");
#endif
    }
    {   /* A8Unorm natively once VK_KHR_maintenance5 is on (queried after: the format is the extension's) */
        int on = 0; uint32_t feats = 0;
        PFN_vkGetPhysicalDeviceFormatProperties gfp = m5_on && want_a8
            ? (PFN_vkGetPhysicalDeviceFormatProperties)info->gipa(d->instance, "vkGetPhysicalDeviceFormatProperties") : NULL;
        if (gfp) {
            VkFormatProperties fp = { 0 };
            gfp(d->phys, (VkFormat)1000470001 /* VK_FORMAT_A8_UNORM_KHR */, &fp);
            const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
                                              VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT |
                                              VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
            if ((fp.optimalTilingFeatures & need) == need) { on = 1; feats = (uint32_t)fp.optimalTilingFeatures; }
        }
        atomic_store(&a8_feats, feats); atomic_store(&a8_native, on);
    }
    if (nvg_format_from_driver) {   /* every format's features from this GPU's driver, not from the table of one card */
        struct fmt_query fq = { (PFN_vkGetPhysicalDeviceFormatProperties)info->gipa(d->instance, "vkGetPhysicalDeviceFormatProperties"), d->phys };
        char diff[512];
        size_t n = fq.get ? nvg_format_from_driver(fmt_features, &fq, diff, sizeof diff) : 0;
        if (!fq.get) fprintf(stderr, "nvg: formats: no vkGetPhysicalDeviceFormatProperties; the measured table stands\n");
        else if (n) {
            fprintf(stderr, "nvg: formats: %zu differ from the table measured on the RTX 5050, the driver's answer is used: %s\n", n, diff);
#ifdef __APPLE__
            if (!strcmp(getprogname(), "WindowServer")) nvg_log("NVGMetal: formats: %zu differ from the RTX 5050 table, driver's answer used: %s", n, diff);
#endif
        }
    }
    DPA(DestroyDevice); DPA(DeviceWaitIdle); DPA(GetDeviceQueue); DPA(AllocateMemory); DPA(FreeMemory); DPA(MapMemory);
    DPA(CreateBuffer); DPA(DestroyBuffer); DPA(GetBufferMemoryRequirements); DPA(GetDeviceBufferMemoryRequirements); DPA(BindBufferMemory); DPA(GetBufferDeviceAddress);
    DPA(CreateDescriptorSetLayout); DPA(DestroyDescriptorSetLayout); DPA(CreatePipelineLayout); DPA(DestroyPipelineLayout);
    DPA(CreateDescriptorPool); DPA(DestroyDescriptorPool); DPA(AllocateDescriptorSets); DPA(UpdateDescriptorSets); DPA(ResetDescriptorPool);
    DPA(DestroyPipeline); DPA(CmdBindPipeline); DPA(CmdBindDescriptorSets); DPA(CmdPushConstants); DPA(CmdDispatch);
    DPA(CmdCopyBuffer); DPA(CmdFillBuffer);
    QPA(CreateSemaphore); QPA(DestroySemaphore); QPA(GetSemaphoreCounterValue); QPA(WaitSemaphores); QPA(QueueSubmit2);
    QPA(CreateCommandPool); QPA(DestroyCommandPool); QPA(AllocateCommandBuffers); QPA(ResetCommandBuffer);
    QPA(BeginCommandBuffer); QPA(EndCommandBuffer); QPA(CmdPipelineBarrier2); QPA(ResetCommandPool);
    for (void **p = (void **)&d->vk; p < (void **)(&d->vk + 1); p++)
        if (!*p) { nvg_say(why, why_len, "the device lacks a core entry point"); goto fail; }
    for (void **p = (void **)&d->qf; p < (void **)(&d->qf + 1); p++)
        if (!*p) { nvg_say(why, why_len, "the device lacks a core entry point"); goto fail; }

    VkQueue q;
    d->vk.GetDeviceQueue(d->dev, family, 0, &q);
    d->pq = nvg_pq_create(d->dev, &d->qf, q, family, (info->flags & NVG_DEV_EXPORTABLE_TIMELINE) ? NVG_PQ_EXPORTABLE : 0, &r);
    if (!d->pq) { nvg_say(why, why_len, "physical queue: %d", r); goto fail; }
    if (d->caps.sparse && nvg_pq_set_sparse(d->pq, (PFN_vkQueueBindSparse)nvg_dev_iproc(d, "vkQueueBindSparse"))) d->caps.sparse = d->caps.sparse_3d = 0;

    /* memory: limits and the three kinds of buffer memory */
    d->vk.GetPhysicalDeviceMemoryProperties(d->phys, &d->mem);
    for (uint32_t i = 0; i < d->mem.memoryHeapCount; i++) {
        if (d->mem.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) d->caps.device_local_bytes += d->mem.memoryHeaps[i].size;
    }
    for (uint32_t i = 0; i < d->mem.memoryTypeCount; i++)
        if ((d->mem.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) &&
            !(d->mem.memoryHeaps[d->mem.memoryTypes[i].heapIndex].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)) {
            d->caps.host_visible_bytes = d->mem.memoryHeaps[d->mem.memoryTypes[i].heapIndex].size;
            break;
        }
    const VkPhysicalDeviceLimits *lim = &d->caps.props.limits;
    d->caps.max_threads_per_group = lim->maxComputeWorkGroupInvocations;
    memcpy(d->caps.max_group_size, lim->maxComputeWorkGroupSize, sizeof d->caps.max_group_size);
    memcpy(d->caps.max_group_count, lim->maxComputeWorkGroupCount, sizeof d->caps.max_group_count);
    d->caps.max_threadgroup_memory = lim->maxComputeSharedMemorySize;
    d->ubo_align = lim->minUniformBufferOffsetAlignment > TABLE_BYTES ? lim->minUniformBufferOffsetAlignment : TABLE_BYTES;
    {   /* the types every buffer of each kind can use: ask the driver with a probe buffer */
        VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, 4096,
                                  VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                  VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
                                  VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
                                  d->extra_usage,
                                  VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
        VkBuffer b; VkMemoryRequirements mr;
        if ((r = d->vk.CreateBuffer(d->dev, &bi, NULL, &b))) { nvg_say(why, why_len, "probe buffer: %d", r); goto fail; }
        d->vk.GetBufferMemoryRequirements(d->dev, b, &mr);
        d->vk.DestroyBuffer(d->dev, b, NULL);
        const VkMemoryPropertyFlags HV = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        int tp = nvg_dev_pick_type(d, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        int ts = nvg_dev_pick_type(d, mr.memoryTypeBits, HV, VK_MEMORY_PROPERTY_HOST_CACHED_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        int tu = nvg_dev_pick_type(d, mr.memoryTypeBits, HV, 0, VK_MEMORY_PROPERTY_HOST_CACHED_BIT);   /* write-combined upload */
        if (tp < 0 || ts < 0 || tu < 0) { nvg_say(why, why_len, "no memory type for %s buffers", tp < 0 ? "Private" : "Shared"); goto fail; }
        d->type_private = (uint32_t)tp; d->type_shared = (uint32_t)ts; d->type_upload = (uint32_t)tu;
        d->caps.private_heap_bytes = d->mem.memoryHeaps[d->mem.memoryTypes[tp].heapIndex].size;
        d->caps.shared_heap_bytes = d->mem.memoryHeaps[d->mem.memoryTypes[ts].heapIndex].size;
    }
#ifdef __APPLE__
    if (!strcmp(getprogname(), "WindowServer")) { size_probe(d, d->type_private, "at startup"); size_probe(d, d->type_shared, "at startup"); }
#endif
    if (!(d->alloc = nvg_allocator_create(block_alloc, block_free, d)) || !(d->rids = nvg_rid_table_create(1u << 20))) {
        nvg_say(why, why_len, "out of memory"); goto fail;
    }
    nvg_alloc_set_pool(d->alloc, NVG_MM_POOL_BLOCKS);   /* empty blocks are kept for reuse; pool_tune follows the card's room */

    /* the fixed layouts of Binding ABI v2 (nvg_device.h): every band, one binding per index, one set per stage */
    static const VkShaderStageFlags stage_bit[NVG_LAYOUT_STAGES] = { VK_SHADER_STAGE_COMPUTE_BIT, VK_SHADER_STAGE_VERTEX_BIT,
                                                                     VK_SHADER_STAGE_FRAGMENT_BIT, VK_SHADER_STAGE_TASK_BIT_EXT };
    const VkShaderStageFlags tess_bits = (d->caps.tess_layout
        ? (VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT | VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT) : 0)
        | (d->caps.mesh_layout ? VK_SHADER_STAGE_MESH_BIT_EXT : 0);   /* Metal's mesh function reads set 0 as the vertex function does */
    for (int s = 0; s < NVG_LAYOUT_STAGES; s++) {
        if (s == NVG_LAYOUT_OBJECT && !d->caps.task_stage) continue;   /* the task stage exists with the mesh stage alone */
        VkDescriptorSetLayoutBinding *b = d->args_binding[s];
        uint32_t n = 0;
        for (uint32_t i = 0; i < NVG_BIND_TEXTURE_COUNT; i++)
            b[n++] = (VkDescriptorSetLayoutBinding){ NVG_BIND_TEXTURE_FIRST + i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, stage_bit[s], NULL };
        for (uint32_t i = 0; i < NVG_BIND_SAMPLER_COUNT; i++)
            b[n++] = (VkDescriptorSetLayoutBinding){ NVG_BIND_SAMPLER_FIRST + i, VK_DESCRIPTOR_TYPE_SAMPLER, 1, stage_bit[s], NULL };
        for (uint32_t i = 0; i < NVG_BIND_STORAGE_COUNT; i++)
            b[n++] = (VkDescriptorSetLayoutBinding){ NVG_BIND_STORAGE_FIRST + i, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, stage_bit[s], NULL };
        b[n++] = (VkDescriptorSetLayoutBinding){ NVG_BIND_ADDRESS_TABLE, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, stage_bit[s], NULL };
        if (s == NVG_LAYOUT_VERTEX) for (uint32_t i = 0; i < n; i++) b[i].stageFlags |= tess_bits;   /* the evaluation stage is Metal's post-tessellation vertex function */
        const void *pn = NULL;
        if (d->caps.texel_buffers) {
            static const VkDescriptorType mut_tex[2] = { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER };
            static const VkDescriptorType mut_sto[2] = { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER };
            for (uint32_t i = 0; i < n; i++) {
                d->mut_list[s][i] = (VkMutableDescriptorTypeListEXT){ 0, NULL };
                if (b[i].descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE) {
                    b[i].descriptorType = VK_DESCRIPTOR_TYPE_MUTABLE_EXT; d->mut_list[s][i] = (VkMutableDescriptorTypeListEXT){ 2, mut_tex };
                } else if (b[i].descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) {
                    b[i].descriptorType = VK_DESCRIPTOR_TYPE_MUTABLE_EXT; d->mut_list[s][i] = (VkMutableDescriptorTypeListEXT){ 2, mut_sto };
                }
            }
            d->mut_ci[s] = (VkMutableDescriptorTypeCreateInfoEXT){ VK_STRUCTURE_TYPE_MUTABLE_DESCRIPTOR_TYPE_CREATE_INFO_EXT, NULL, n, d->mut_list[s] };
            pn = &d->mut_ci[s];
        }
        d->set_info[s] = (VkDescriptorSetLayoutCreateInfo){ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, pn, 0, n, b };
        if ((r = d->vk.CreateDescriptorSetLayout(d->dev, &d->set_info[s], NULL, &d->set_layout[s]))) {
            nvg_say(why, why_len, "set layout %d: %d", s, r); goto fail;
        }
    }
    d->set0 = d->set_layout[NVG_LAYOUT_COMPUTE];
    {   /* set 2: the heap; set 1 of compute: empty */
        static const VkDescriptorType ht[NVG_HEAP_BINDINGS] = {
            VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_SAMPLER, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
            VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER };
        static const uint32_t hc[NVG_HEAP_BINDINGS] = { NVG_HEAP_SAMPLED_IMAGES, NVG_HEAP_SAMPLERS, NVG_HEAP_STORAGE_IMAGES,
                                                        NVG_HEAP_UNIFORM_TEXELS, NVG_HEAP_STORAGE_TEXELS };
        for (uint32_t i = 0; i < NVG_HEAP_BINDINGS; i++) {
            d->heap_binding[i] = (VkDescriptorSetLayoutBinding){ i, ht[i], hc[i],
                VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | tess_bits, NULL };
            d->heap_flags[i] = VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT | VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
        }
        d->heap_flags_info = (VkDescriptorSetLayoutBindingFlagsCreateInfo){
            VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO, NULL, NVG_HEAP_BINDINGS, d->heap_flags };
        d->heap_info = (VkDescriptorSetLayoutCreateInfo){ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &d->heap_flags_info,
            VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT, NVG_HEAP_BINDINGS, d->heap_binding };
        d->empty_info = (VkDescriptorSetLayoutCreateInfo){ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 0, NULL };
        if ((r = d->vk.CreateDescriptorSetLayout(d->dev, &d->heap_info, NULL, &d->heap_layout))) {
            nvg_say(why, why_len, "heap set layout: %d", r); goto fail;
        }
        if ((r = d->vk.CreateDescriptorSetLayout(d->dev, &d->empty_info, NULL, &d->empty_layout))) {
            nvg_say(why, why_len, "empty set layout: %d", r); goto fail;
        }
    }
    d->push = (VkPushConstantRange){ VK_SHADER_STAGE_COMPUTE_BIT, 0, NVG_PUSH_CONSTANT_BYTES };
    d->gpush = (VkPushConstantRange){ VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | tess_bits, 0, NVG_PUSH_CONSTANT_BYTES };
    VkDescriptorSetLayout csets[NVG_PIPELINE_SETS] = { d->set0, d->empty_layout, d->heap_layout };
    VkDescriptorSetLayout gsets[NVG_PIPELINE_SETS] = { d->set_layout[NVG_LAYOUT_VERTEX], d->set_layout[NVG_LAYOUT_FRAGMENT], d->heap_layout };
    VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, NVG_PIPELINE_SETS, csets, 1, &d->push };
    if ((r = d->vk.CreatePipelineLayout(d->dev, &pli, NULL, &d->layout))) { nvg_say(why, why_len, "pipeline layout: %d", r); goto fail; }
    VkPipelineLayoutCreateInfo gli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, NVG_PIPELINE_SETS, gsets, 1, &d->gpush };
    if ((r = d->vk.CreatePipelineLayout(d->dev, &gli, NULL, &d->glayout))) { nvg_say(why, why_len, "graphics layout: %d", r); goto fail; }
    if (d->caps.task_stage) {   /* the object layout: set 3 for object functions (set_layout[NVG_LAYOUT_OBJECT]) */
        VkDescriptorSetLayout osets[4] = { gsets[0], gsets[1], gsets[2], d->set_layout[NVG_LAYOUT_OBJECT] };
        d->opush = d->gpush; d->opush.stageFlags |= VK_SHADER_STAGE_TASK_BIT_EXT;
        VkPipelineLayoutCreateInfo oli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 4, osets, 1, &d->opush };
        if ((r = d->vk.CreatePipelineLayout(d->dev, &oli, NULL, &d->olayout))) { nvg_say(why, why_len, "object layout: %d", r); goto fail; }
    }
    if (!d->instance_borrowed) idle_start(d);   /* a rebuild's shell is transplanted, never run */
    return d;
fail:
    nvg_device_destroy(d);
    return NULL;
}

/* the pool sizes of the chunks' and the command buffers' argument sets: with texel buffers the texture and storage bands are mutable, so their
 * sizes are of type MUTABLE with the list of what they may hold (VkMutableDescriptorTypeCreateInfoEXT in pNext) */
static void pool_sizes(const struct nvg_device *d, VkDescriptorPoolSize ps[4], VkMutableDescriptorTypeListEXT ml[4],
                       VkMutableDescriptorTypeCreateInfoEXT *mci, const void **pnext)
{
    static const VkDescriptorType mut_tex[2] = { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER };
    static const VkDescriptorType mut_sto[2] = { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER };
    ps[0] = (VkDescriptorPoolSize){ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, SETS_PER_POOL };
    ps[1] = (VkDescriptorPoolSize){ VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, SETS_PER_POOL * NVG_BIND_TEXTURE_COUNT };
    ps[2] = (VkDescriptorPoolSize){ VK_DESCRIPTOR_TYPE_SAMPLER, SETS_PER_POOL * NVG_BIND_SAMPLER_COUNT };
    ps[3] = (VkDescriptorPoolSize){ VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, SETS_PER_POOL * NVG_BIND_STORAGE_COUNT };
    *pnext = NULL;
    if (!d->caps.texel_buffers) return;
    ps[1].type = ps[3].type = VK_DESCRIPTOR_TYPE_MUTABLE_EXT;
    for (int i = 0; i < 4; i++) ml[i] = (VkMutableDescriptorTypeListEXT){ 0, NULL };
    ml[1] = (VkMutableDescriptorTypeListEXT){ 2, mut_tex };
    ml[3] = (VkMutableDescriptorTypeListEXT){ 2, mut_sto };
    *mci = (VkMutableDescriptorTypeCreateInfoEXT){ VK_STRUCTURE_TYPE_MUTABLE_DESCRIPTOR_TYPE_CREATE_INFO_EXT, NULL, 4, ml };
    *pnext = mci;
}

static void chunk_destroy(struct nvg_device *d, struct chunk *k)
{
    d->vk.DestroyBuffer(d->dev, k->buffer, NULL);
    nvg_free(d->alloc, &k->al);
    free(k);
}
static void buf_unlist(struct nvg_device *d, struct nvg_buffer *b)
{
    struct nvg_buffer *last = d->bufs[--d->nbufs];
    d->bufs[b->reg] = last; last->reg = b->reg;
}
static void buffer_release(struct nvg_device *d, struct nvg_buffer *b)
{
    buf_unlist(d, b);
    struct nvg_hz *h = nvg_pq_hazards_lock(d->pq);
    nvg_hz_remove(h, b->rid);
    nvg_pq_hazards_unlock(d->pq);
    nvg_rid_free(d->rids, b->rid, 0);
    d->vk.DestroyBuffer(d->dev, b->buffer, NULL);
    if (!b->foreign) nvg_free(d->alloc, &b->al);
    nvg_psparse_free(b->sp);
    d->live_buffers--; d->live_bytes -= b->length;
    free(b);
}
/* done: nvg_pq_retired (the deferred releases count commits); phys: nvg_pq_completed (the rid table's values) */
static void collect_locked(struct nvg_device *d, uint64_t done, uint64_t phys)
{
    size_t w = 0;
    for (size_t i = 0; i < d->ndef; i++) {
        struct deferred *x = &d->def[i];
        if (x->until > done) { d->def[w++] = *x; continue; }
        if (x->kind == DEFER_BUFFER) buffer_release(d, x->buffer);
        else if (x->kind == DEFER_FN) {   /* run by run_ready, after d->mu is released */
            if (nvg_grow((void **)&d->ready, &d->capready, d->nready + 1, sizeof *d->ready)) { d->def[w++] = *x; continue; }
            d->ready[d->nready++] = *x;
        }
        else d->vk.DestroyPipeline(d->dev, x->pipeline, NULL);
    }
    d->ndef = w;
    nvg_rid_retire(d->rids, phys);
}
/* the package releases collect_locked found done, each run without d->mu (they may free memory, which takes it).
 * A release may defer another (a texture's release gives back its heap index, a view's drops its root): defer()
 * then calls run_ready again from inside the release. Draining there nested one frame set per ready release, and
 * a long list (WindowServer's mtl_dealloc queue freeing many textures at once, 17-dic) overflowed the stack. The
 * thread that is already draining leaves the new ones to its own loop: depth stays one release. */
static _Thread_local int run_ready_active;
static void run_ready(struct nvg_device *d)
{
    if (run_ready_active) return;
    run_ready_active = 1;
    for (;;) {
        pthread_mutex_lock(&d->mu);
        struct deferred x = { 0 };
        int have = d->nready > 0;
        if (have) x = d->ready[--d->nready];
        pthread_mutex_unlock(&d->mu);
        if (!have) break;
        x.fn(d, x.arg);
    }
    run_ready_active = 0;
}
void nvg_device_collect(struct nvg_device *d)
{
    pool_tune(d);
    uint64_t done = nvg_pq_retired(d->pq), phys = nvg_pq_completed(d->pq);
    pthread_mutex_lock(&d->mu);
    collect_locked(d, done, phys);
    pthread_mutex_unlock(&d->mu);
    run_ready(d);
}
static int defer(struct nvg_device *d, struct deferred x)
{
    /* every command buffer committed so far may use it, including ones the submit thread has not reached yet (their
     * physical value does not exist): wait for their commit numbers to retire, not for the physical timeline */
    x.until = nvg_pq_committed(d->pq);
    pthread_mutex_lock(&d->mu);
    int r = nvg_grow((void **)&d->def, &d->capdef, d->ndef + 1, sizeof *d->def);
    if (!r) d->def[d->ndef++] = x;
    uint64_t done = nvg_pq_retired(d->pq), phys = nvg_pq_completed(d->pq);
    collect_locked(d, done, phys);
    pthread_mutex_unlock(&d->mu);
    run_ready(d);
    return r;
}

/* ---- what the other nvg-core files extend the device with (nvg_device_internal.h) ------------------------------------ */
PFN_vkVoidFunction nvg_dev_proc(struct nvg_device *d, const char *name) { return d->gdpa(d->dev, name); }
PFN_vkVoidFunction nvg_dev_iproc(struct nvg_device *d, const char *name) { return d->gipa(d->instance, name); }
uint32_t nvg_dev_storage_type(const struct nvg_device *d, int storage)
{
    return storage == NVG_STORAGE_PRIVATE ? d->type_private : storage < 0 ? d->type_upload : d->type_shared;
}
/* A failed reservation is not final while releases are pending: frees wait for nvg_pq_retired, so VRAM that is already
 * dead can still be held. Collect and retry; if commits are still in flight, wait a bounded time (NVG_ALLOC_RETRY_MS,
 * default 250) for them to retire and collect again. Takes d->mu itself; the caller must not hold it. */
static int alloc_retry(struct nvg_device *d, uint32_t type, uint64_t size, uint64_t align, struct nvg_allocation *al, uint8_t **base)
{
    int e;
    pthread_mutex_lock(&d->mu);
    e = nvg_alloc(d->alloc, type, size, align, al);
    if (!e && base) *base = map_get(d, al->memory);
    pthread_mutex_unlock(&d->mu);
    if (!e || !d->pq) return e;
    struct timespec t0; clock_gettime(CLOCK_MONOTONIC, &t0);
    long budget = 250;
    const char *env = getenv("NVG_ALLOC_RETRY_MS");
    if (env) budget = atol(env);
    int tries = 0;
    for (;;) {
        nvg_device_collect(d);
        pthread_mutex_lock(&d->mu);
        e = nvg_alloc(d->alloc, type, size, align, al);
        if (!e && base) *base = map_get(d, al->memory);
        pthread_mutex_unlock(&d->mu);
        tries++;
        struct timespec t1; clock_gettime(CLOCK_MONOTONIC, &t1);
        long ms = (t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000;
        if (!e) {
            fprintf(stderr, "nvg: allocation of %llu bytes (type %u) rescued after %ld ms and %d collections\n",
                    (unsigned long long)size, type, ms, tries);
#ifdef __APPLE__
            /* in WindowServer stderr goes nowhere: the unified log is where NVGMTLLog writes (os_log) */
            nvg_log("NVGMetal: allocation of %llu bytes (type %u) rescued after %ld ms and %d collections",
                   (unsigned long long)size, type, ms, tries);
#endif
            return 0;
        }
        if (ms >= budget || nvg_pq_retired(d->pq) >= nvg_pq_committed(d->pq)) {
            if (tries == 1 && ms < budget) continue;   /* collect once more after the last commit retired */
            return e;
        }
        nanosleep(&(struct timespec){ 0, 2000000 }, NULL);
    }
}
int nvg_dev_alloc_memory(struct nvg_device *d, uint32_t type, uint64_t size, uint64_t align, struct nvg_allocation *al, void **map)
{
    atomic_store_explicit(&d->mem_ms, mono_ms(), memory_order_relaxed);   /* the process is working: its pool is in use */
    uint8_t *base = NULL;
    int e = alloc_retry(d, type, size, align, al, &base);
    if (e) return e < 0 ? e : VK_ERROR_OUT_OF_DEVICE_MEMORY;
    if (map) *map = base ? base + al->offset : NULL;
    return 0;
}
/* MTLDevice.currentAllocatedSize: the bytes of every resource this device holds (buffers, textures, heaps), as the
 * allocator counts them. Engines that stream textures compare it with recommendedMaxWorkingSetSize: with buffers alone
 * (what it was) No Man's Sky never saw itself near the limit and filled the card while loading (final21: 7089 MiB in
 * 30337 allocations against a 5657 MiB budget, 277 refusals, the world never loaded). */
uint64_t nvg_device_allocated(struct nvg_device *d)
{
    pthread_mutex_lock(&d->mu);
    const struct nvg_alloc_stats s = nvg_alloc_stats(d->alloc);
    pthread_mutex_unlock(&d->mu);
    return s.used_bytes;
}
/* the allocator's figures: how many driver allocations (blocks, dedicated) hold how many resources */
struct nvg_alloc_stats nvg_device_alloc_stats(struct nvg_device *d)
{
    pthread_mutex_lock(&d->mu);
    const struct nvg_alloc_stats s = nvg_alloc_stats(d->alloc);
    pthread_mutex_unlock(&d->mu);
    return s;
}
void nvg_dev_mem_note(struct nvg_device *d, char *buf, size_t n)
{
    pthread_mutex_lock(&d->mu);
    const struct nvg_alloc_stats s = nvg_alloc_stats(d->alloc);
    const size_t ndef = d->ndef;
    pthread_mutex_unlock(&d->mu);
    /* releases waiting on the queue (a6618bb: VRAM already dead is held until its commit retires) */
    const unsigned long long com = d->pq ? (unsigned long long)nvg_pq_committed(d->pq) : 0, ret = d->pq ? (unsigned long long)nvg_pq_retired(d->pq) : 0;
    snprintf(buf, n, "in use %llu MiB in %llu allocations, %llu blocks (%llu MiB), %llu dedicated (%llu MiB); %zu releases "
             "deferred, queue committed %llu retired %llu",
             (unsigned long long)(s.used_bytes >> 20), (unsigned long long)s.allocations, (unsigned long long)s.blocks,
             (unsigned long long)(s.block_bytes >> 20), (unsigned long long)s.dedicated, (unsigned long long)(s.dedicated_bytes >> 20),
             ndef, com, ret);
}
void nvg_dev_free_memory(struct nvg_device *d, const struct nvg_allocation *al)
{
    pthread_mutex_lock(&d->mu);
    nvg_free(d->alloc, al);
    pthread_mutex_unlock(&d->mu);
}

/* ---- placement: one chain for images and buffers (nvg_place.h) ------------------------------------------------------ */
struct place_ctx { struct nvg_device *d; const struct nvg_dev_place_req *q; int sys; };
static int pl_device_local(void *x, uint32_t type) { return nvg_dev_type_device_local(((struct place_ctx *)x)->d, type); }
static int pl_gate(void *x, uint32_t type, uint64_t size) { return nvg_dev_vram_gate(((struct place_ctx *)x)->d, type, size); }
static int pl_sys_type(void *x) { return ((struct place_ctx *)x)->sys; }
static int pl_alloc(void *x, uint32_t type, struct nvg_place_alloc *a)
{
    struct place_ctx *c = x;
    a->type = type; a->map = NULL;
    return nvg_dev_alloc_memory(c->d, type, c->q->size, c->q->align, &a->al, &a->map);
}
static void pl_free(void *x, struct nvg_place_alloc *a) { nvg_dev_free_memory(((struct place_ctx *)x)->d, &a->al); }
static int pl_bind(void *x, const struct nvg_place_alloc *a)
{
    struct place_ctx *c = x;
    return c->q->bind(c->q->ctx, nvg_dev_memory(c->d, a->al.memory), a->al.offset);
}
static void pl_make_room(void *x)
{
    struct place_ctx *c = x;
    if (c->q->give_back) c->q->give_back(c->d, c->q->ctx);   /* what the package keeps parked goes back first */
    nvg_dev_make_room(c->d);
}
int nvg_dev_place(struct nvg_device *d, const struct nvg_dev_place_req *q, struct nvg_allocation *al, void **map, int *in_vram)
{
    atomic_store_explicit(&d->mem_ms, mono_ms(), memory_order_relaxed);   /* the process is working: its pool is in use */
    /* system memory with the type's own host access (a Shared buffer stays mapped; a Private resource has none) */
    const VkMemoryPropertyFlags host = q->type < d->mem.memoryTypeCount ? d->mem.memoryTypes[q->type].propertyFlags &
                                       (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) : 0;
    int sys = nvg_dev_pick_type(d, q->type_bits, host, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (sys >= 0 && nvg_dev_type_device_local(d, (uint32_t)sys)) sys = -1;
    struct place_ctx c = { d, q, sys };
    const struct nvg_place_ops o = { &c, pl_device_local, pl_gate, pl_sys_type, pl_alloc, pl_free, pl_bind, pl_make_room };
    struct nvg_place_alloc a;
    memset(&a, 0, sizeof a);
    const struct nvg_place_result r = nvg_place(&o, q->type, q->size, &a);
    const char *what = q->what ? q->what : "resource";
    if (r.err) {
        char held[256];
        nvg_dev_mem_note(d, held, sizeof held);
        fprintf(stderr, "nvg: %s (%llu bytes): refused (%d) after %d room(s), video %s, system %s; device %s\n", what,
                (unsigned long long)q->size, r.err, r.rooms, r.tried_vram ? "tried" : "not tried", r.tried_sys ? "tried" : "not tried", held);
        return r.err;
    }
    if (r.why != NVG_PLACE_VRAM && r.why != NVG_PLACE_HOST) {
        static _Atomic unsigned spilled;
        const unsigned k = atomic_fetch_add(&spilled, 1);
        const int to_sys = r.why != NVG_PLACE_VRAM_BIND;
        if (k < 8 || !(k & (k + 1))) {
            fprintf(stderr, "nvg: %s SPILLED to %s memory (%llu bytes): %s (%u so far)\n", what, to_sys ? "system" : "video",
                    (unsigned long long)q->size, nvg_place_why_name(r.why), k + 1);
#ifdef __APPLE__
            nvg_log("NVGMetal: %s SPILLED to %s memory (%llu bytes): %s (%u so far)", what, to_sys ? "system" : "video",
                    (unsigned long long)q->size, nvg_place_why_name(r.why), k + 1);
#endif
        }
    }
    *al = a.al;
    if (map) *map = a.map;
    if (in_vram) *in_vram = nvg_dev_type_device_local(d, a.type);
    return 0;
}
int nvg_dev_defer_fn(struct nvg_device *d, void (*fn)(struct nvg_device *, void *), void *arg)
{
    struct deferred x = { 0 };
    x.kind = DEFER_FN; x.fn = fn; x.arg = arg;
    return defer(d, x);
}
void *nvg_dev_ext(struct nvg_device *d, int slot, void *(*make)(struct nvg_device *), void (*destroy)(struct nvg_device *, void *))
{
    if (!d || slot < 0 || slot >= NVG_EXT_SLOTS) return NULL;   /* NULL: a lazy device that did not open */
    pthread_mutex_lock(&d->mu);
    if (!d->ext[slot] && make && (d->ext[slot] = make(d))) d->ext_destroy[slot] = destroy;
    void *e = d->ext[slot];
    pthread_mutex_unlock(&d->mu);
    return e;
}
void *nvg_cmd_ext(struct nvg_cmd *c, int slot, void *(*make)(struct nvg_cmd *), void (*release)(struct nvg_cmd *, void *))
{
    if (slot < 0 || slot >= NVG_EXT_SLOTS) return NULL;
    if (!c->ext[slot] && make && (c->ext[slot] = make(c))) c->ext_free[slot] = release;
    return c->ext[slot];
}

void nvg_device_destroy(struct nvg_device *d)
{
    if (!d) return;
    idle_stop(d);   /* before the packages and the allocator it reaches */
    if (d->dev) d->vk.DeviceWaitIdle(d->dev);
    if (d->pq) {
        pthread_mutex_lock(&d->mu);
        collect_locked(d, UINT64_MAX, UINT64_MAX);
        pthread_mutex_unlock(&d->mu);
        run_ready(d);
        /* the packages' state, without d->mu (their destroy may free memory), users before what they use: apps and
         * presentation hold textures, textures and samplers hold heap slots (arguments), everything may hold events
         * (sync). After each one, the releases it queued run while the packages they return to still exist. A
         * package whose state was made again by a later release is destroyed in a further pass. */
        static const int order[] = { NVG_EXT_APPS, NVG_EXT_PRESENT, NVG_EXT_RENDER, NVG_EXT_TEXTURE, NVG_EXT_ARGS,
                                     NVG_EXT_SYNC, 6, 7 };
        _Static_assert(sizeof order / sizeof *order == NVG_EXT_SLOTS, "every slot in the destruction order");
        for (int pass = 0; pass < 4; pass++) {
            int any = 0;
            for (int j = 0; j < NVG_EXT_SLOTS; j++) {
                int i = order[j];
                if (!d->ext[i]) continue;
                /* the slot stays set while it is destroyed: the package's own calls find their state */
                if (d->ext_destroy[i]) d->ext_destroy[i](d, d->ext[i]);
                d->ext[i] = NULL;
                any = 1;
                pthread_mutex_lock(&d->mu);
                collect_locked(d, UINT64_MAX, UINT64_MAX);
                pthread_mutex_unlock(&d->mu);
                run_ready(d);
            }
            if (!any) break;
        }
        struct nvg_buffer *z = atomic_exchange(&d->zero_buf, NULL);
        if (z) {
            nvg_buffer_destroy(d, z);
            pthread_mutex_lock(&d->mu);
            collect_locked(d, UINT64_MAX, UINT64_MAX);
            pthread_mutex_unlock(&d->mu);
            run_ready(d);
        }
        pthread_mutex_lock(&d->mu);
        while (d->free_chunks) { struct chunk *k = d->free_chunks; d->free_chunks = k->next; chunk_destroy(d, k); }
        while (d->free_uses) { void *u = d->free_uses; memcpy(&d->free_uses, u, sizeof u); free(u); }
        pthread_mutex_unlock(&d->mu);
        nvg_pq_destroy(d->pq);
    }
    if (d->dev) {
        for (size_t i = 0; i < d->npools; i++) d->vk.DestroyDescriptorPool(d->dev, d->pools[i], NULL);
        for (size_t i = 0; i < d->nfree_dpools; i++) d->vk.DestroyDescriptorPool(d->dev, d->free_dpools[i], NULL);
        if (d->layout) d->vk.DestroyPipelineLayout(d->dev, d->layout, NULL);
        if (d->glayout) d->vk.DestroyPipelineLayout(d->dev, d->glayout, NULL);
        if (d->olayout) d->vk.DestroyPipelineLayout(d->dev, d->olayout, NULL);
        for (int s = 0; s < NVG_LAYOUT_STAGES; s++) if (d->set_layout[s]) d->vk.DestroyDescriptorSetLayout(d->dev, d->set_layout[s], NULL);
        if (d->heap_layout) d->vk.DestroyDescriptorSetLayout(d->dev, d->heap_layout, NULL);
        if (d->empty_layout) d->vk.DestroyDescriptorSetLayout(d->dev, d->empty_layout, NULL);
    }
    if (d->alloc) nvg_allocator_destroy(d->alloc);
    if (d->rids) nvg_rid_table_destroy(d->rids);
    if (d->dev) d->vk.DestroyDevice(d->dev, NULL);
    if (d->instance && !d->instance_borrowed) d->vk.DestroyInstance(d->instance, NULL);
    free(d->pools); free(d->maps); free(d->def); free(d->ready); free(d->free_dpools);
    pthread_mutex_destroy(&d->mu);
    pthread_mutex_destroy(&d->rmu);
    pthread_mutex_destroy(&d->smu);
    pthread_mutex_destroy(&d->gm);
    pthread_cond_destroy(&d->gcv);
    pthread_mutex_destroy(&d->imu);
    pthread_cond_destroy(&d->icv);
    for (size_t i = 0; i < d->nrmem; i++) fd_close_(d, d->rmem[i].fd);
    free(d->rmem); free(d->bufs); free(d->info_app);
    free(d);
}

const struct nvg_device_caps *nvg_device_caps(const struct nvg_device *d) { return &d->caps; }
VkInstance nvg_device_instance(const struct nvg_device *d) { return d->instance; }
VkPhysicalDevice nvg_device_physical(const struct nvg_device *d) { return d->phys; }
VkDevice nvg_device_vk(const struct nvg_device *d) { return d->dev; }
PFN_vkGetDeviceProcAddr nvg_device_gdpa(const struct nvg_device *d) { return d->gdpa; }
struct nvg_pq *nvg_device_queue(struct nvg_device *d) { return d->pq; }
VkPipelineLayout nvg_device_compute_layout(const struct nvg_device *d, const VkDescriptorSetLayoutCreateInfo *sets[NVG_PIPELINE_SETS],
                                           const VkPushConstantRange **push)
{
    if (!d) return VK_NULL_HANDLE;
    if (sets) { sets[0] = &d->set_info[NVG_LAYOUT_COMPUTE]; sets[1] = &d->empty_info; sets[2] = &d->heap_info; }
    if (push) *push = &d->push;
    return d->layout;
}
VkPipelineLayout nvg_device_graphics_layout(const struct nvg_device *d, const VkDescriptorSetLayoutCreateInfo *sets[NVG_PIPELINE_SETS],
                                            const VkPushConstantRange **push)
{
    if (!d) return VK_NULL_HANDLE;
    if (sets) { sets[0] = &d->set_info[NVG_LAYOUT_VERTEX]; sets[1] = &d->set_info[NVG_LAYOUT_FRAGMENT]; sets[2] = &d->heap_info; }
    if (push) *push = &d->gpush;
    return d->glayout;
}
VkPipelineLayout nvg_device_object_layout(const struct nvg_device *d, const VkDescriptorSetLayoutCreateInfo *sets[4],
                                          const VkPushConstantRange **push)
{
    if (!d || !d->olayout) return VK_NULL_HANDLE;
    if (sets) { sets[0] = &d->set_info[NVG_LAYOUT_VERTEX]; sets[1] = &d->set_info[NVG_LAYOUT_FRAGMENT]; sets[2] = &d->heap_info; sets[3] = &d->set_info[NVG_LAYOUT_OBJECT]; }
    if (push) *push = &d->opush;
    return d->olayout;
}
VkDescriptorSetLayout nvg_device_heap_layout(const struct nvg_device *d) { return d->heap_layout; }
VkDescriptorSetLayout nvg_device_set_layout(const struct nvg_device *d, int stage)
{
    return stage >= 0 && stage < NVG_LAYOUT_STAGES ? d->set_layout[stage] : VK_NULL_HANDLE;
}

#include "nvg_device_buffers.inc"
/* ---- kernels ------------------------------------------------------------------------------------------------------- */
struct nvg_kernel *nvg_kernel_create(struct nvg_device *d, nvg_kernel_build_fn build, void *ctx, uint32_t static_tg_bytes)
{
    NVG_GATE(d);
    struct nvg_kernel *k = calloc(1, sizeof *k);
    if (!k) return NULL;
    k->d = d; k->build = build; k->ctx = ctx; k->static_tg = static_tg_bytes;
    pthread_mutex_init(&k->mu, NULL);
    pthread_mutex_lock(&d->mu);
    k->knext = d->kernels; if (d->kernels) d->kernels->kprev = k; d->kernels = k;
    pthread_mutex_unlock(&d->mu);
    return k;
}
void nvg_kernel_destroy(struct nvg_device *d, struct nvg_kernel *k)
{
    NVG_GATE(d);
    if (!k) return;
    pthread_mutex_lock(&d->mu);
    if (k->kprev) k->kprev->knext = k->knext; else d->kernels = k->knext;
    if (k->knext) k->knext->kprev = k->kprev;
    pthread_mutex_unlock(&d->mu);
    for (unsigned i = 0; i < k->n; i++)
        if (defer(d, (struct deferred){ .kind = DEFER_PIPELINE, .pipeline = k->v[i].pipe })) {
            d->vk.DeviceWaitIdle(d->dev);
            d->vk.DestroyPipeline(d->dev, k->v[i].pipe, NULL);
        }
    pthread_mutex_destroy(&k->mu);
    free(k->v);
    free(k);
}
VkResult nvg_kernel_variant(struct nvg_kernel *k, const uint32_t local[3], const uint32_t *tg_len, VkPipeline *out)
{
    const struct nvg_device_caps *c = &k->d->caps;
    uint32_t tg[NVG_TG_SLOTS] = { 0 };
    uint64_t tgb = k->static_tg;
    if (tg_len) memcpy(tg, tg_len, sizeof tg);
    for (unsigned i = 0; i < NVG_TG_SLOTS; i++) tgb += tg[i];
    if (!local[0] || !local[1] || !local[2] || local[0] > c->max_group_size[0] || local[1] > c->max_group_size[1] ||
        local[2] > c->max_group_size[2] || (uint64_t)local[0] * local[1] * local[2] > c->max_threads_per_group ||
        tgb > c->max_threadgroup_memory)
        return VK_ERROR_FEATURE_NOT_PRESENT;
    pthread_mutex_lock(&k->mu);
    for (unsigned i = 0; i < k->n; i++)
        if (!memcmp(k->v[i].local, local, sizeof k->v[i].local) && !memcmp(k->v[i].tg, tg, sizeof tg)) {
            *out = k->v[i].pipe;
            pthread_mutex_unlock(&k->mu);
            return VK_SUCCESS;
        }
    VkResult r = VK_ERROR_OUT_OF_HOST_MEMORY;
    if (k->n == k->cap) {
        unsigned cap = k->cap ? k->cap * 2 : 16;
        struct variant *v = realloc(k->v, cap * sizeof *v);
        if (v) { k->v = v; k->cap = cap; }
    }
    if (k->n < k->cap && !(r = k->build(k->ctx, k->d->layout, local, tg, out))) {
        struct variant *v = &k->v[k->n++];
        memcpy(v->local, local, sizeof v->local); memcpy(v->tg, tg, sizeof tg); v->pipe = *out;
    }
    pthread_mutex_unlock(&k->mu);
    return r;
}
unsigned nvg_kernel_variant_count(const struct nvg_kernel *k) { return k->n; }
void nvg_device_set_vis_sum_kernel(struct nvg_device *d, struct nvg_kernel *k) { d->vis_sum_kernel = k; }
void nvg_device_set_icb_gather_kernel(struct nvg_device *d, struct nvg_kernel *k) { d->icb_gather_kernel = k; }
void nvg_device_set_icb_gather_compute_kernel(struct nvg_device *d, struct nvg_kernel *k) { d->icb_gather_compute_kernel = k; }

/* ---- regions ------------------------------------------------------------------------------------------------------- */
unsigned nvg_dispatch_regions(const uint32_t threads[3], const uint32_t tg[3], struct nvg_region out[8])
{
    uint32_t full[3], rem[3];
    for (int i = 0; i < 3; i++) {
        if (!threads[i] || !tg[i]) return 0;
        full[i] = threads[i] / tg[i]; rem[i] = threads[i] % tg[i];
    }
    unsigned n = 0;
    for (unsigned m = 0; m < 8; m++) {   /* bit i: the edge part of dimension i */
        struct nvg_region r;
        int empty = 0;
        for (int i = 0; i < 3; i++) {
            int edge = m >> i & 1;
            if (edge ? !rem[i] : !full[i]) { empty = 1; break; }
            r.local[i] = edge ? rem[i] : tg[i];
            r.groups[i] = edge ? 1 : full[i];
            r.group_base[i] = edge ? full[i] : 0;
            r.thread_base[i] = edge ? full[i] * tg[i] : 0;
        }
        if (!empty) out[n++] = r;
    }
    return n;
}
void nvg_dispatch_push(const struct nvg_region *r, const uint32_t threads[3], const uint32_t groups_total[3], uint32_t w[12])
{
    for (int i = 0; i < 3; i++) {
        w[i] = threads[i];               /* bit 31 clear: the value itself, not "groups x n" */
        w[3 + i] = r->thread_base[i];
        w[6 + i] = r->group_base[i];
        w[9 + i] = groups_total[i];
    }
}

#include "nvg_device_cmd.inc"
#include "nvg_device_rebuild.inc"
