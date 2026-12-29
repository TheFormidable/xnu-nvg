/* SPDX-License-Identifier: GPL-3.0-only */
/* rebuild_core_probe: nvg-core's device rebuild (B5, nvg_device_rebuild) on the real driver, without a GPU fault: a
 * device in recover mode (NVG_RECOVER=1, set by the probe itself) makes Shared and Private buffers, a Shared and a
 * Private texture, a sampler and the bindless heap, writes them by CPU and GPU, is marked lost
 * (nvg_device_mark_lost: what a fault leaves, with no Xid), is rebuilt, and must show the same GPU addresses (capture
 * replay), the same CPU pointers (the facade's cpu_rebind), the same bytes, and work again (new copies).
 * Then the same in a process that has run for a while: memories of their own freed and made again (the table's order is
 * no longer the order of their addresses), where every CPU pointer taken before the loss must still be its buffer's
 * after each of two rebuilds (the facade's cpu_hold; --no-hold runs without it, as before it existed: pointers end up on
 * another buffer's pages and the probe says how many).
 * And with what a window's contents are in WindowServer: three no-copy buffers over the app's own pages and a texture
 * straight over one. After each rebuild the GPU must read the app's pages through them again (what the app wrote after
 * the loss too), and with capture replay their GPU addresses must be the same ones (NVG_NOCOPY_REPLAY=0 in the
 * environment imports them plain: the addresses move, which is refused only for an address the app holds).
 * And a no-copy buffer whose memory the app lets go of while the buffer lives, as SkyLight does with its stand-in buffers
 * (reinicio30, 25-dic: one such address held a mapping of the facade by the time of the rebuild, the import was refused
 * and WindowServer went down): the rebuilt device must show the same pages through it, from the core's own mapping of
 * them (nvg_args.c nocopy_keep). With nvg_args.c from before that mapping existed, this probe fails at the first rebuild.
 * usage: rebuild_core_probe [--runtime PATH] [--no-hold]     Linux (lavapipe, no capture replay): addresses move, NVG_RECOVER_TEST=1
 * It has no --help: any other argument runs it whole.
 * Mac build (from the repo root):
 *   cc -arch x86_64 -std=gnu11 -O1 -I VULKAN_INCLUDE -I include -I metal/core metal/core/tools/rebuild_core_probe.c \
 *      metal/core/nvg_device.c metal/core/nvg_queue.c metal/core/nvg_exec.c metal/core/nvg_rules.c metal/core/nvg_sparse.c \
 *      metal/core/nvg_texture.c metal/core/nvg_texture_blit.c metal/core/nvg_texture_fmt.c metal/core/nvg_sampler.c \
 *      metal/core/nvg_heap.c metal/core/nvg_args.c -framework IOKit -framework CoreFoundation -o rebuild_core_probe */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "nvg_device_internal.h"
#include "nvg_texture.h"
#include "nvg_texture_ext.h"
#include "nvg_args.h"
#ifdef __APPLE__
#include "nvg_api.h"
#include "nvg_binding_abi.h"
#define RUNTIME_DEFAULT "/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/NVGMetal"
#endif

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } else { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int run(struct nvg_cmd *c)
{
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    int e = nvg_cmd_error(c) || nvg_cb_commit(cb);
    nvg_cmd_release(c);
    if (!e) nvg_cb_wait_completed(cb);
    int ok = !e && nvg_cb_status(cb) == NVG_CB_COMPLETED;
    nvg_cb_release(cb);
    return ok;
}
static uint32_t px(uint32_t x, uint32_t y, uint32_t salt) { return x | y << 8 | salt << 24; }

/* the no-copy imports after rebuild `round` (1, 2): addresses kept, and the GPU reads the app's pages through each
 * buffer and through the texture over the last one */
enum { NC = 3, NCLEN = 65536 };
static int nocopy_round(struct nvg_device *d, struct nvg_cq *q, unsigned round, uint8_t **mem, struct nvg_buffer **nb, VkDeviceAddress *at,
                        int replay, struct nvg_texture *nt, struct nvg_buffer *out)
{
    char why[256];
    int kept = 0, gpu = 1, cpu = 1;
    for (int i = 0; i < NC; i++) {
        kept += nb[i]->address == at[i];
        if (nb[i]->address != at[i]) printf("info rebuild %u: no-copy %d moved 0x%llx -> 0x%llx\n", round, i, (unsigned long long)at[i], (unsigned long long)nb[i]->address);
        at[i] = nb[i]->address;
        cpu &= nb[i]->contents == mem[i] && nb[i]->buffer != VK_NULL_HANDLE;
        mem[i][7 + round] ^= 0x5a;   /* the app goes on writing its pages */
        memset(out->contents, 0, 16384);
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        gpu &= c && !nvg_blit_copy_buffer(c, nb[i], NCLEN - 16384, out, 0, 16384) && run(c) && !memcmp(out->contents, mem[i] + NCLEN - 16384, 16384);
        c = nvg_cmd_create(d, q);
        gpu &= c && !nvg_blit_copy_buffer(c, nb[i], 0, out, 0, 16384) && run(c) && !memcmp(out->contents, mem[i], 16384);
    }
    if (replay) CHECK(kept == NC, "rebuild %u: the %d no-copy buffers at the same GPU addresses (%d kept)", round, NC, kept);
    else printf("info rebuild %u: %d of %d no-copy GPU addresses kept (imported plain)\n", round, kept, NC);
    CHECK(cpu && gpu, "rebuild %u: the GPU reads the app's pages through the no-copy buffers, what it wrote after the loss too", round);
    if (nt) {
        uint32_t o0[3] = { 0, 0, 0 }, sz[3] = { 64, 16, 1 };
        uint8_t back[4096];
        const int rd = nvg_texture_read(d, nt, 0, 0, o0, sz, back, 256, 0, why, sizeof why);
        memset(out->contents, 0, 4096);
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        if (c) nvg_blit_texture_to_buffer(c, nt, 0, 0, o0, sz, out, 0, 256, 0);
        const int ok = c && run(c);
        CHECK(!rd && !memcmp(back, mem[NC - 1], 4096) && ok && !memcmp(out->contents, mem[NC - 1], 4096),
              "rebuild %u: the texture over a no-copy import shows the app's pages (%s)", round, rd ? why : "ok");
    }
    return kept == NC;
}
/* the buffer whose address the app gave away: the GPU still reads the pages it was made over */
static void gone_round(struct nvg_device *d, struct nvg_cq *q, unsigned round, struct nvg_buffer *gb, const uint8_t *copy, VkDeviceAddress *at,
                       int replay, struct nvg_buffer *out)
{
    int gpu = 1;
    for (int part = 0; part < 2; part++) {
        const uint64_t off = part ? NCLEN - 16384 : 0;
        memset(out->contents, 0, 16384);
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        gpu &= c && !nvg_blit_copy_buffer(c, gb, off, out, 0, 16384) && run(c) && !memcmp(out->contents, copy + off, 16384);
    }
    CHECK(gpu, "rebuild %u: the GPU reads the same pages through the no-copy buffer whose address the app gave away", round);
    if (replay) CHECK(gb->address == *at, "rebuild %u: that buffer at the same GPU address (0x%llx, was 0x%llx)", round,
                      (unsigned long long)gb->address, (unsigned long long)*at);
    else if (gb->address != *at) printf("info rebuild %u: that buffer moved 0x%llx -> 0x%llx (imported plain)\n", round,
                                        (unsigned long long)*at, (unsigned long long)gb->address);
    *at = gb->address;
}

int main(int argc, char **argv)
{
    const char *rtp = NULL;
    int no_hold = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--runtime") && i + 1 < argc) rtp = argv[++i];
        else if (!strcmp(argv[i], "--no-hold")) no_hold = 1;
    }
    PFN_vkGetInstanceProcAddr gipa = NULL;
    int (*cpu_rebind)(uint64_t, uint64_t, uint64_t) = NULL;
    int (*fd_dup)(int) = NULL, (*fd_close)(int) = NULL;
    int (*cpu_hold)(uint64_t, uint64_t, int) = NULL, (*cpu_unbind)(uint64_t, uint64_t) = NULL;
#ifdef __APPLE__
    void *h = dlopen(rtp ? rtp : RUNTIME_DEFAULT, RTLD_NOW | RTLD_LOCAL);
    if (!h) { printf("dlopen: %s\n", dlerror()); return 1; }
    nvg_result (*open_fn)(const nvg_runtime_open_info *, nvg_runtime **) = (nvg_result (*)(const nvg_runtime_open_info *, nvg_runtime **))dlsym(h, "nvg_runtime_open");
    nvg_result (*vk_fn)(nvg_runtime *, nvg_vk_entry *) = (nvg_result (*)(nvg_runtime *, nvg_vk_entry *))dlsym(h, "nvg_runtime_vk");
    nvg_result (*rb_fn)(nvg_runtime *, nvg_rebuild_entry *) = (nvg_result (*)(nvg_runtime *, nvg_rebuild_entry *))dlsym(h, "nvg_runtime_rebuild");
    if (!open_fn || !vk_fn) { printf("no nvg_runtime_* exports\n"); return 1; }
    nvg_runtime *rt = NULL;
    nvg_runtime_open_info oi = { { NVG_STRUCT_RUNTIME_OPEN_INFO, sizeof oi }, NVG_API_VERSION, NVG_BINDING_ABI_VERSION, 0, 0, "rebuild-core-probe" };
    if (open_fn(&oi, &rt)) { printf("nvg_runtime_open failed\n"); return 1; }
    nvg_vk_entry ve = { { NVG_STRUCT_VK_ENTRY, sizeof ve }, 0, 0, NULL };
    if (vk_fn(rt, &ve) || !ve.get_instance_proc_addr) { printf("nvg_runtime_vk failed\n"); return 1; }
    gipa = (PFN_vkGetInstanceProcAddr)(void *)ve.get_instance_proc_addr;
    nvg_rebuild_entry rbe = { { NVG_STRUCT_REBUILD_ENTRY, sizeof rbe }, NULL, NULL, NULL, NULL, NULL };
    if (rb_fn && !rb_fn(rt, &rbe)) cpu_rebind = rbe.cpu_rebind;
    fd_dup = rbe.fd_dup; fd_close = rbe.fd_close;
    if (!no_hold && rbe.cpu_hold) { cpu_hold = rbe.cpu_hold; cpu_unbind = rbe.cpu_unbind; }
    setenv("NVG_RECOVER", "1", 1);
#else
    (void)rtp;
    void *h = dlopen("libvulkan.so.1", RTLD_NOW);
    if (!h) { printf("no libvulkan\n"); return 1; }
    gipa = (PFN_vkGetInstanceProcAddr)dlsym(h, "vkGetInstanceProcAddr");
    setenv("NVG_RECOVER", "1", 1); setenv("NVG_RECOVER_TEST", "1", 1);
#endif
    (void)no_hold;
    printf("info facade cpu_rebind: %s, fd ops: %s, cpu_hold: %s\n", cpu_rebind ? "yes" : "no", fd_dup ? "yes" : "no", cpu_hold ? "yes" : "no");
    char why[256];
    struct nvg_device_info info = { gipa, 0, 0, "rebuild-core-probe", NULL, 0 };
    struct nvg_device *d = nvg_device_create(&info, why, sizeof why);
    if (!d) { printf("FAIL device: %s\n", why); return 1; }
    printf("info device %s, recover mode %d\n", nvg_device_caps(d)->props.deviceName, d->recover);
    if (!d->recover) { printf("FAIL recover mode off (no exportable memory or no capture replay)\n"); return 1; }
    nvg_device_set_cpu_rebind(d, cpu_rebind);
    nvg_device_set_fd_ops(d, fd_dup, fd_close);
    nvg_device_set_cpu_hold(d, cpu_hold, cpu_unbind);
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    const uint32_t N = 1 << 18;
    struct nvg_buffer *sh = NULL, *pv = NULL, *out = NULL;
    CHECK(q && !nvg_buffer_create(d, N * 4, NVG_STORAGE_SHARED, &sh) && !nvg_buffer_create(d, N * 4, NVG_STORAGE_PRIVATE, &pv) &&
          !nvg_buffer_create(d, N * 4, NVG_STORAGE_SHARED, &out), "buffers");
    if (!sh || !pv || !out) return 1;
    for (uint32_t i = 0; i < N; i++) ((uint32_t *)sh->contents)[i] = i * 2654435761u;
    struct nvg_cmd *c = nvg_cmd_create(d, q);
    CHECK(c && !nvg_blit_copy_buffer(c, sh, 0, pv, 0, N * 4) && run(c), "Shared -> Private by the GPU");
    struct nvg_texture_desc td = { NVG_TEX_2D, 70, 64, 64, 1, 1, 1, 1, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_WRITE, NVG_STORAGE_SHARED, 0, 0 };
    struct nvg_texture *ts = NULL, *tp = NULL;
    CHECK(!nvg_texture_create(d, &td, &ts, why, sizeof why) && ts, "Shared texture (%s)", why);
    td.storage = NVG_STORAGE_PRIVATE;
    CHECK(!nvg_texture_create(d, &td, &tp, why, sizeof why) && tp, "Private texture (%s)", why);
    if (!ts || !tp) return 1;
    static uint32_t pix[64 * 64], back[64 * 64];
    for (uint32_t y = 0; y < 64; y++) for (uint32_t x = 0; x < 64; x++) pix[y * 64 + x] = px(x, y, 7);
    const uint32_t o0[3] = { 0, 0, 0 }, sz[3] = { 64, 64, 1 };
    CHECK(!nvg_texture_replace(d, ts, 0, 0, o0, sz, pix, 256, 0, why, sizeof why), "Shared texture written (%s)", why);
    memcpy(out->contents, pix, sizeof pix);
    c = nvg_cmd_create(d, q);
    nvg_blit_buffer_to_texture(c, out, 0, 256, 0, sz, tp, 0, 0, o0);
    CHECK(run(c), "Private texture written by the GPU");
    VkSamplerCreateInfo sci = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR };
    struct nvg_sampler *smp = NULL;
    CHECK(!nvg_sampler_create(d, &sci, &smp) && smp, "sampler");
    /* a process that has run for a while: memories of their own (above the allocator's blocks), two freed and given
     * back to the driver, two made again */
    enum { CH = 4 };
    const uint64_t chlen[CH] = { 5u << 20, 6u << 20, 7u << 20, 8u << 20 };
    struct nvg_buffer *ch[CH] = { NULL, NULL, NULL, NULL };
    uint32_t *chp[CH];
    int chok = 1;
    for (int i = 0; i < CH; i++) chok &= !nvg_buffer_create(d, chlen[i], NVG_STORAGE_SHARED, &ch[i]);
    if (chok) {
        nvg_buffer_destroy(d, ch[0]); nvg_buffer_destroy(d, ch[2]);
        pthread_mutex_lock(&d->mu); (void)nvg_alloc_trim(d->alloc); pthread_mutex_unlock(&d->mu);
        ch[0] = ch[2] = NULL;
        chok &= !nvg_buffer_create(d, chlen[2], NVG_STORAGE_SHARED, &ch[2]) && !nvg_buffer_create(d, chlen[0], NVG_STORAGE_SHARED, &ch[0]);
    }
    CHECK(chok, "four Shared buffers on memories of their own, two of them made again");
    if (!chok) return 1;
    for (int i = 0; i < CH; i++) {
        chp[i] = (uint32_t *)ch[i]->contents;
        for (uint32_t k = 0; k < 4096; k++) chp[i][k] = (uint32_t)(i + 1) * 1000003u + k;
        printf("info buffer %d: %llu MiB at CPU %p\n", i, (unsigned long long)(chlen[i] >> 20), (void *)chp[i]);
    }
    /* the app's own pages, imported without a copy */
    uint8_t *ncm[NC] = { NULL, NULL, NULL };
    struct nvg_buffer *ncb[NC] = { NULL, NULL, NULL };
    struct nvg_nocopy *ncn[NC] = { NULL, NULL, NULL };
    VkDeviceAddress nca[NC] = { 0, 0, 0 };
    struct nvg_texture *nct = NULL;
    int nc = nvg_device_caps(d)->external_memory_host && nvg_device_caps(d)->host_pointer_alignment && NCLEN % nvg_device_caps(d)->host_pointer_alignment == 0;
    int ncreplay = 1;
    if (!nc) printf("info no-copy buffers skipped (no host memory import)\n");
    for (int i = 0; nc && i < NC; i++) {
        void *m = NULL;
        if (posix_memalign(&m, (size_t)nvg_device_caps(d)->host_pointer_alignment, NCLEN)) m = NULL;
        ncm[i] = m;
        for (uint32_t k = 0; m && k < NCLEN; k++) ncm[i][k] = (uint8_t)(k * (7u + 2u * (unsigned)i) + (unsigned)i);
        const int r = m ? nvg_args_buffer_nocopy(d, m, NCLEN, &ncb[i], &ncn[i], why, sizeof why) : -1;
        CHECK(!r && ncb[i], "no-copy buffer %d over the app's pages (%s)", i, why);
        if (r || !ncb[i]) { nc = 0; break; }
        nca[i] = ncb[i]->address;
        const uint64_t mcap = nvg_args_nocopy_capture(ncn[i]);
        ncreplay &= ncb[i]->capture != 0 || mcap != 0;
        printf("info no-copy %d: CPU %p GPU 0x%llx, capture addresses: buffer 0x%llx, memory 0x%llx (%s)\n", i, m, (unsigned long long)nca[i],
               (unsigned long long)ncb[i]->capture, (unsigned long long)mcap, ncb[i]->capture || mcap ? "with capture replay" : "plain");
    }
    if (nc) {
        struct nvg_texture_desc nd = { NVG_TEX_2D, 80 /* BGRA8Unorm */, 64, 16, 1, 1, 1, 1, NVG_TEX_USAGE_READ | (uint32_t)NVG_TEX_USAGE_LINEAR_BLOCKS,
                                       NVG_STORAGE_SHARED, 0, 0 };
        const int r = nvg_texture_create_on_buffer_ex(d, &nd, ncb[NC - 1], 0, 256, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, &nct, why, sizeof why);
        CHECK(!r && nct, "texture straight over a no-copy import (%s)", why);
        const int can = nvg_device_rebuild_check(d, why, sizeof why);
        CHECK(!can, "no-copy buffers do not hold the rebuild back (%s)", why);
    }
    /* pages the app lets go of while their no-copy buffer lives: from then on the address holds something else (here an
     * inaccessible reservation, so that nothing can read the app's old address by mistake) */
    uint8_t *gone = NULL, *gcopy = NULL;
    struct nvg_buffer *gb = NULL;
    struct nvg_nocopy *gn = NULL;
    VkDeviceAddress ga = 0;
    int greplay = 0;
    if (nc) {
        gone = mmap(NULL, NCLEN, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
        if (gone == MAP_FAILED) gone = NULL;
        gcopy = malloc(NCLEN);
        for (uint32_t k = 0; gone && gcopy && k < NCLEN; k++) gcopy[k] = gone[k] = (uint8_t)(k * 13u + 5u);
        const int r = gone && gcopy ? nvg_args_buffer_nocopy(d, gone, NCLEN, &gb, &gn, why, sizeof why) : -1;
        CHECK(!r && gb, "no-copy buffer over pages the app will let go of (%s)", why);
        if (gb) {
            ga = gb->address;
            greplay = gb->capture != 0 || nvg_args_nocopy_capture(gn) != 0;
            CHECK(mmap(gone, NCLEN, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) == (void *)gone, "the app gives that address away (%p)", (void *)gone);
            if (d->recover == 1) {   /* the real driver's import holds the pages themselves (lavapipe's is the bare address) */
                memset(out->contents, 0, 16384);
                struct nvg_cmd *gc = nvg_cmd_create(d, q);
                CHECK(gc && !nvg_blit_copy_buffer(gc, gb, 0, out, 0, 16384) && run(gc) && !memcmp(out->contents, gcopy, 16384),
                      "before the loss the GPU still reads those pages through the buffer");
            }
        }
    }
    const VkDeviceAddress a_sh = sh->address, a_pv = pv->address;
    void *const p_sh = sh->contents;
    const uint64_t sid = smp ? smp->id : 0;
    /* what a fault leaves: the queue lost, every command buffer in error, no Xid */
    nvg_device_mark_lost(d);
    CHECK(nvg_device_lost(d), "device marked lost");
    const int rb = nvg_device_rebuild(d, why, sizeof why);
    CHECK(rb == 0, "nvg_device_rebuild: %d (%s)", rb, why);
    if (rb) { printf("rebuild_core_probe: %d checks, %d failed: FAIL\n", checks, fails); return 1; }
    CHECK(!nvg_device_lost(d) && nvg_device_generation(d) == 1, "device usable again (generation %u)", nvg_device_generation(d));
    if (d->recover == 1) CHECK(sh->address == a_sh && pv->address == a_pv, "same GPU addresses (0x%llx 0x%llx)", (unsigned long long)a_sh, (unsigned long long)a_pv);
    else printf("info no capture replay: GPU addresses move\n");
    if (cpu_rebind) CHECK(sh->contents == p_sh, "same CPU pointer %p", p_sh);
    int good = 1;
    for (uint32_t i = 0; i < N; i++) good &= ((uint32_t *)sh->contents)[i] == i * 2654435761u;
    CHECK(good, "Shared bytes kept");
    memset(out->contents, 0, N * 4);
    c = nvg_cmd_create(d, q);
    CHECK(c && !nvg_blit_copy_buffer(c, pv, 0, out, 0, N * 4) && run(c), "Private -> Shared on the new device");
    good = 1;
    for (uint32_t i = 0; i < N; i++) good &= ((uint32_t *)out->contents)[i] == i * 2654435761u;
    CHECK(good, "Private bytes the GPU wrote before the loss kept");
    CHECK(!nvg_texture_read(d, ts, 0, 0, o0, sz, back, 256, 0, why, sizeof why) && !memcmp(back, pix, sizeof pix), "Shared texture texels kept");
    memset(out->contents, 0, sizeof pix);
    c = nvg_cmd_create(d, q);
    nvg_blit_texture_to_buffer(c, tp, 0, 0, o0, sz, out, 0, 256, 0);
    CHECK(run(c) && !memcmp(out->contents, pix, sizeof pix), "Private texture texels kept (GPU copy on the new device)");
    if (smp) CHECK(smp->sampler && smp->id == sid, "sampler made again, same heap index %llu", (unsigned long long)sid);
    CHECK(nvg_args_heap_set(d) != VK_NULL_HANDLE, "bindless heap made again");
    {   /* the pointers the app took before the loss: still each buffer's own, for the CPU and for the GPU */
        int moved = 0, wrong = 0, gpu = 1;
        for (int i = 0; i < CH; i++) {
            if ((uint32_t *)ch[i]->contents != chp[i]) { moved++; continue; }
            for (uint32_t k = 0; k < 4096; k++) wrong += chp[i][k] != (uint32_t)(i + 1) * 1000003u + k + 0u;
            for (uint32_t k = 0; k < 4096; k++) chp[i][k] += 1;
            memset(out->contents, 0, 16384);
            c = nvg_cmd_create(d, q);
            int ok = c && !nvg_blit_copy_buffer(c, ch[i], 0, out, 0, 16384) && run(c);
            for (uint32_t k = 0; ok && k < 4096; k++) ok &= ((uint32_t *)out->contents)[k] == (uint32_t)(i + 1) * 1000003u + k + 0u + 1;
            gpu &= ok;
        }
        if (cpu_rebind) CHECK(!moved, "rebuild %u: CPU pointers of the %d churned buffers kept (%d moved)", 0u + 1, CH, moved);
        else printf("info rebuild %u: %d of %d CPU pointers moved (no cpu_rebind)\n", 0u + 1, moved, CH);
        if (!moved) CHECK(!wrong && gpu, "rebuild %u: their bytes kept, and what the app writes through them is what the GPU reads", 0u + 1);
    }
    const int nckept = nc && nocopy_round(d, q, 1, ncm, ncb, nca, ncreplay && d->recover == 1, nct, out);
    if (gb) gone_round(d, q, 1, gb, gcopy, &ga, greplay && d->recover == 1, out);
    /* an address the app keeps (gpuAddress, an argument buffer): it must survive too, which only capture replay gives
     * (named here only once the first rebuild has shown it does: a named address that moves fails the rebuild).
     * Imported plain, the rebuild is refused beforehand instead (checked at the end: not before this second rebuild). */
    if (nckept && ncreplay && d->recover == 1) nvg_buffer_name_address(ncb[0]);
    /* a second loss: the imports are exported again */
    nvg_device_mark_lost(d);
    const int rb2 = nvg_device_rebuild(d, why, sizeof why);
    CHECK(rb2 == 0 && nvg_device_generation(d) == 2, "second rebuild: %d (%s)", rb2, why);
    good = 1;
    for (uint32_t i = 0; i < N; i++) good &= ((uint32_t *)sh->contents)[i] == i * 2654435761u;
    CHECK(good, "Shared bytes kept after the second rebuild");
    memset(out->contents, 0, N * 4);
    c = nvg_cmd_create(d, q);
    good = c && !nvg_blit_copy_buffer(c, pv, 0, out, 0, N * 4) && run(c);
    for (uint32_t i = 0; good && i < N; i++) good &= ((uint32_t *)out->contents)[i] == i * 2654435761u;
    CHECK(good, "Private bytes kept after the second rebuild");
    if (cpu_rebind) CHECK(sh->contents == p_sh, "same CPU pointer %p after the second rebuild", p_sh);
    {   /* the pointers the app took before the loss: still each buffer's own, for the CPU and for the GPU */
        int moved = 0, wrong = 0, gpu = 1;
        for (int i = 0; i < CH; i++) {
            if ((uint32_t *)ch[i]->contents != chp[i]) { moved++; continue; }
            for (uint32_t k = 0; k < 4096; k++) wrong += chp[i][k] != (uint32_t)(i + 1) * 1000003u + k + 1u;
            for (uint32_t k = 0; k < 4096; k++) chp[i][k] += 1;
            memset(out->contents, 0, 16384);
            c = nvg_cmd_create(d, q);
            int ok = c && !nvg_blit_copy_buffer(c, ch[i], 0, out, 0, 16384) && run(c);
            for (uint32_t k = 0; ok && k < 4096; k++) ok &= ((uint32_t *)out->contents)[k] == (uint32_t)(i + 1) * 1000003u + k + 1u + 1;
            gpu &= ok;
        }
        if (cpu_rebind) CHECK(!moved, "rebuild %u: CPU pointers of the %d churned buffers kept (%d moved)", 1u + 1, CH, moved);
        else printf("info rebuild %u: %d of %d CPU pointers moved (no cpu_rebind)\n", 1u + 1, moved, CH);
        if (!moved) CHECK(!wrong && gpu, "rebuild %u: their bytes kept, and what the app writes through them is what the GPU reads", 1u + 1);
    }
    if (nc) (void)nocopy_round(d, q, 2, ncm, ncb, nca, ncreplay && d->recover == 1, nct, out);
    if (gb) gone_round(d, q, 2, gb, gcopy, &ga, greplay && d->recover == 1, out);
    if (nc && d->recover == 1 && !ncreplay) {
        nvg_buffer_name_address(ncb[0]);
        const int can = nvg_device_rebuild_check(d, why, sizeof why);
        CHECK(can && strstr(why, "no-copy"), "imported plain, an address the app holds refuses the rebuild beforehand (%s)", why);
    }
    if (nct) nvg_texture_destroy(d, nct);
    for (int i = 0; i < NC; i++) if (ncb[i]) nvg_args_nocopy_destroy(d, ncb[i], ncn[i], free, ncm[i]); else free(ncm[i]);
    if (gb) nvg_args_nocopy_destroy(d, gb, gn, NULL, NULL);
    for (int i = 0; i < CH; i++) nvg_buffer_destroy(d, ch[i]);
    nvg_sampler_destroy(d, smp);
    nvg_texture_destroy(d, ts); nvg_texture_destroy(d, tp);
    nvg_buffer_destroy(d, sh); nvg_buffer_destroy(d, pv); nvg_buffer_destroy(d, out);
    nvg_device_collect(d);
    free(gcopy);
    if (gone) munmap(gone, NCLEN);
    nvg_cq_destroy(q);
    nvg_device_destroy(d);
    printf("rebuild_core_probe: %d checks, %d failed: %s\n", checks, fails, fails ? "FAIL" : "PASS");
    return fails != 0;
}
