/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core device layer, internal: the types and helpers nvg_device.c shares with the other files of nvg-core that
 * extend the device (textures, render, sync, presentation, arguments). Not for the frontal: it uses nvg_device.h.
 *
 * Ownership while NVGMetal is built in parallel: this header and nvg_device.c belong to the integrator (the thread
 * "Arrancar escritorio acelerado y juego Metal"); a package that needs a change here asks for it. A package keeps its
 * own state in its slot (NVG_EXT_*) instead of adding fields to struct nvg_device or struct nvg_cmd.
 *
 * Locks: d->mu (allocator, rid table, mappings, deferred list, chunk pool, descriptor pools), then the physical queue's
 * hazard lock. Completion handlers run without locks. */
#ifndef NVG_DEVICE_INTERNAL_H
#define NVG_DEVICE_INTERNAL_H
#include "nvg_device.h"
#include "../../include/nvg_binding_abi.h"
#include <pthread.h>
#include <stdatomic.h>

/* one slot per package (struct nvg_device.ext, struct nvg_cmd.ext) */
enum { NVG_EXT_TEXTURE = 0, NVG_EXT_RENDER = 1, NVG_EXT_SYNC = 2, NVG_EXT_PRESENT = 3, NVG_EXT_ARGS = 4, NVG_EXT_APPS = 5, NVG_EXT_ICB = 6, NVG_EXT_RT = 7,
       NVG_EXT_SLOTS = 8 };

struct nvg_cmd;
/* What a package binds in a stage's argument set besides the address table (textures, samplers, ...). The device asks
 * every registered hook at each dispatch (and the render package at each draw): when one has something bound, the
 * work gets an argument set of its own (nvg_cmd_args_set) with the table at 640 plus the hooks' writes; otherwise
 * the command buffer's shared table set is used as before. stage: NVG_LAYOUT_*. */
struct nvg_args_hook {
    int (*bound)(struct nvg_cmd *c, int stage);                                         /* 0: nothing bound */
    /* hazard uses of what is bound and of what the encoder declared (useResource/useHeap), asked at every
     * dispatch/draw whether or not bound() said so (count <= cap, or -1 after nvg_cmd_fail) */
    int (*uses)(struct nvg_cmd *c, int stage, struct nvg_hz_use *u, size_t cap);
    /* the descriptor writes into set (their image/sampler infos must stay valid until the call returns: the device
     * applies them at once); count <= cap, or -1 after nvg_cmd_fail */
    int (*writes)(struct nvg_cmd *c, int stage, VkDescriptorSet set, VkWriteDescriptorSet *w, size_t cap);
    /* before each dispatch (and draw, by the render package) whether or not bound() said so: bind what the hook keeps
     * outside set 0/1 (the heap, set 2) on cb with layout and bind point; 0, or -1 after nvg_cmd_fail. Optional. */
    int (*prepare)(struct nvg_cmd *c, int stage, VkCommandBuffer cb, VkPipelineLayout layout, VkPipelineBindPoint bp);
    /* the encoder ended (compute: nvg_compute_end; render: nvg_cmd_args_encoder_end): forget per-encoder bindings */
    void (*encoder_end)(struct nvg_cmd *c);
    /* Optional, so that a draw does not ask uses() again for what it already gave: a stamp that changes whenever
     * uses(c, stage) could give something it did not give at the last stamp. High 32 bits a generation, low 32 bits a
     * count: with the same generation and a larger count only entries were added, and uses_from (optional) gives the
     * entries from that count on. Without stamp, uses() is asked at every draw. */
    uint64_t (*stamp)(struct nvg_cmd *c, int stage);
    int (*uses_from)(struct nvg_cmd *c, int stage, struct nvg_hz_use *u, size_t cap, uint32_t from);
};

#define CHUNK_BYTES   (256u << 10)
#define TABLE_BYTES   256u           /* 31 x u64, rounded to the descriptor's range */
#define MAX_BYTES_ARG 4096u
#define SETS_PER_POOL 64u
/* the hazard uses one dispatch or draw can declare: its table and bands plus the hooks' (useResource/useHeap) */
#define NVG_CMD_USES  (NVG_ADDRESS_TABLE_ENTRIES + NVG_ARGS_BINDINGS + 8192u)
#define NVG_FREE_USES 8u
#define NVG_ARGS_SET_CACHE 32u      /* argument sets remembered per command buffer (nvg_cmd_args_set) */
#define NVG_ARGS_SET_WRITES 8192u   /* writes they may hold together before the memory starts over */

struct vkd {
    PFN_vkDestroyInstance DestroyInstance;
    PFN_vkEnumeratePhysicalDevices EnumeratePhysicalDevices;
    PFN_vkGetPhysicalDeviceProperties GetPhysicalDeviceProperties;
    PFN_vkGetPhysicalDeviceFeatures2 GetPhysicalDeviceFeatures2;
    PFN_vkGetPhysicalDeviceProperties2 GetPhysicalDeviceProperties2;
    PFN_vkGetPhysicalDeviceMemoryProperties GetPhysicalDeviceMemoryProperties;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties GetPhysicalDeviceQueueFamilyProperties;
    PFN_vkEnumerateDeviceExtensionProperties EnumerateDeviceExtensionProperties;
    PFN_vkCreateDevice CreateDevice;
    PFN_vkGetDeviceProcAddr GetDeviceProcAddr;
    PFN_vkDestroyDevice DestroyDevice;
    PFN_vkDeviceWaitIdle DeviceWaitIdle;
    PFN_vkGetDeviceQueue GetDeviceQueue;
    PFN_vkAllocateMemory AllocateMemory;
    PFN_vkFreeMemory FreeMemory;
    PFN_vkMapMemory MapMemory;
    PFN_vkCreateBuffer CreateBuffer;
    PFN_vkDestroyBuffer DestroyBuffer;
    PFN_vkGetBufferMemoryRequirements GetBufferMemoryRequirements;
    PFN_vkGetDeviceBufferMemoryRequirements GetDeviceBufferMemoryRequirements;
    PFN_vkBindBufferMemory BindBufferMemory;
    PFN_vkGetBufferDeviceAddress GetBufferDeviceAddress;
    PFN_vkCreateDescriptorSetLayout CreateDescriptorSetLayout;
    PFN_vkDestroyDescriptorSetLayout DestroyDescriptorSetLayout;
    PFN_vkCreatePipelineLayout CreatePipelineLayout;
    PFN_vkDestroyPipelineLayout DestroyPipelineLayout;
    PFN_vkCreateDescriptorPool CreateDescriptorPool;
    PFN_vkDestroyDescriptorPool DestroyDescriptorPool;
    PFN_vkAllocateDescriptorSets AllocateDescriptorSets;
    PFN_vkUpdateDescriptorSets UpdateDescriptorSets;
    PFN_vkResetDescriptorPool ResetDescriptorPool;
    PFN_vkDestroyPipeline DestroyPipeline;
    PFN_vkCmdBindPipeline CmdBindPipeline;
    PFN_vkCmdBindDescriptorSets CmdBindDescriptorSets;
    PFN_vkCmdPushConstants CmdPushConstants;
    PFN_vkCmdDispatch CmdDispatch;
    PFN_vkCmdCopyBuffer CmdCopyBuffer;
    PFN_vkCmdFillBuffer CmdFillBuffer;
};

struct mapping { uint64_t memory; void *ptr; };
/* nvg_device_info.flags of the device a rebuild makes (B5): its recover mode */
#define NVG_DEV_REBUILT_SAME  0x40000000u
#define NVG_DEV_REBUILT_MOVED 0x20000000u
/* B5 (device rebuild, nvg_recover_wanted): every VkDeviceMemory of the allocator, exportable (OPAQUE_FD) and, with
 * bufferDeviceAddressCaptureReplay, at a captured GPU address. key: the handle the allocator and every nvg_allocation
 * keep (the memory's first handle); cur: the live one (another after a rebuild: nvg_dev_memory). */
struct rmem { uint64_t key; VkDeviceMemory cur; uint32_t type; uint64_t size; void *map; uint64_t capture;
              int fd;   /* the first export, kept: an import has no export info, so later rebuilds dup this */
              int alias;   /* map is the facade's alias of a rebuilt device's mapping (cpu_rebind), not the driver's own */ };

struct chunk {
    VkBuffer buffer;
    struct nvg_allocation al;
    uint8_t *map;
    VkDeviceAddress address;
    VkDescriptorSet set;
    uint32_t used;
    int nulls;                     /* set's texture, sampler and storage bindings hold the null descriptors */
    int dead;                      /* B5: its buffer and memory went with a lost device (a live command buffer's) */
    struct chunk *next;
};

enum { DEFER_BUFFER = 1, DEFER_PIPELINE = 2, DEFER_FN = 3 };
struct deferred {
    int kind;
    uint64_t until;
    struct nvg_buffer *buffer;
    VkPipeline pipeline;
    void (*fn)(struct nvg_device *, void *);   /* DEFER_FN */
    void *arg;
};

struct nvg_device {
    struct nvg_kernel *icb_gather_compute_kernel;   /* nvg_device_set_icb_gather_compute_kernel: nvg_icb_gather_compute */
    struct nvg_kernel *icb_gather_kernel;   /* nvg_device_set_icb_gather_kernel: the frontal's nvg_icb_gather (M12 phase 2) */
    struct nvg_kernel *vis_sum_kernel;   /* nvg_device_set_vis_sum_kernel: the frontal's, for a Private visibility sum */
    int ws;   /* the compositor: not behind the soft VRAM gate */
    VkInstance instance;
    VkPhysicalDevice phys;
    VkDevice dev;
    PFN_vkGetInstanceProcAddr gipa;
    PFN_vkGetDeviceProcAddr gdpa;
    struct vkd vk;
    struct nvg_vk_fns qf;
    struct nvg_pq *pq;
    struct nvg_device_caps caps;
    VkPhysicalDeviceMemoryProperties mem;
    uint32_t type_private, type_shared, type_upload;
    uint64_t ubo_align;
    VkBufferUsageFlags extra_usage;   /* added to every buffer: the acceleration-structure bits when ray tracing is enabled */
    pthread_mutex_t mu;               /* allocator, rid table, mappings, deferred list, chunk pool, descriptor pools */
    struct nvg_allocator *alloc;
    PFN_vkSetDeviceMemoryPriorityEXT set_priority;   /* loaded on first use */
    uint64_t pool_ms;                 /* last time the allocator's pool followed the card's room (mu) */
    uint64_t rm_ms;                   /* last read of the RM's VRAM figures (nvg_dev_rm_vram, mu) */
    uint64_t rm_total, rm_free;       /* NVGAccelerator PerformanceStatistics: used + free, free (0 = not known) */
    struct nvg_rid_table *rids;
    struct mapping *maps; size_t nmaps, capmaps;
    struct deferred *def; size_t ndef, capdef;
    struct deferred *ready; size_t nready, capready;   /* DEFER_FN entries done, run without d->mu (run_ready) */
    uint64_t live_buffers, live_bytes;
    struct chunk *free_chunks;
    /* uses arrays of finished command buffers (NVG_CMD_USES entries each, ~400 KB: malloc'd and freed per command
     * buffer they cost a heap trim and fresh pages every frame); linked through their first bytes, at most
     * NVG_FREE_USES kept */
    void *free_uses; unsigned nfree_uses;
    VkDescriptorPool *pools; size_t npools, cappools; uint32_t pool_left;
    /* the fixed layouts (nvg_device.h, NVG_ARGS_*): one argument set per stage, every band of the Binding ABI */
    VkDescriptorSetLayoutBinding args_binding[NVG_LAYOUT_STAGES][NVG_ARGS_BINDINGS];
    VkDescriptorSetLayoutCreateInfo set_info[NVG_LAYOUT_STAGES];
    /* texel buffers (caps.texel_buffers): the texture and storage bands are VK_DESCRIPTOR_TYPE_MUTABLE_EXT, measured by pb47 to leave the
     * layout's resolved words (the fingerprint) as they are */
    VkMutableDescriptorTypeCreateInfoEXT mut_ci[NVG_LAYOUT_STAGES];
    VkMutableDescriptorTypeListEXT mut_list[NVG_LAYOUT_STAGES][NVG_ARGS_BINDINGS];
    VkDescriptorSetLayout set_layout[NVG_LAYOUT_STAGES];
    VkDescriptorSetLayout set0;       /* = set_layout[NVG_LAYOUT_COMPUTE]: the chunks' sets */
    /* set 2, the heap (nvg_device.h), and the empty set 1 of compute */
    VkDescriptorSetLayoutBinding heap_binding[NVG_HEAP_BINDINGS];
    VkDescriptorBindingFlags heap_flags[NVG_HEAP_BINDINGS];
    VkDescriptorSetLayoutBindingFlagsCreateInfo heap_flags_info;
    VkDescriptorSetLayoutCreateInfo heap_info, empty_info;
    VkDescriptorSetLayout heap_layout, empty_layout;
    VkPipelineLayout layout;          /* compute: { set 0 = compute, set 1 empty, set 2 heap } */
    VkPipelineLayout glayout;         /* graphics: { set 0 = vertex, set 1 = fragment, set 2 heap } */
    VkPushConstantRange push, gpush;
    /* object functions (M11, with the mesh stage): set 3 = the object function's argument set (TASK), the same bands; the
     * layout { set 0 vertex/mesh, set 1 fragment, set 2 heap, set 3 object (set_layout[NVG_LAYOUT_OBJECT]) } is only for pipelines with an object stage */
    VkPipelineLayout olayout;
    VkPushConstantRange opush;        /* gpush and the task stage */
    VkDescriptorPool *free_dpools; size_t nfree_dpools, capfree_dpools;   /* reset pools for nvg_cmd_args_set */
    struct nvg_args_hook args_hook[NVG_EXT_SLOTS];
    /* the heap's index-0 placeholders (NVG_HEAP_NULL_INDEX), once package "argumentos" has written them (under mu):
     * every argument set gets them in the bindings nothing is bound to, so a nil [[texture(n)]] / [[sampler(n)]] is a
     * valid null descriptor and is_null_texture compares its handle with heap entry 0 */
    VkImageView null_view;
    VkSampler null_sampler;
    /* nvg_dev_zero_address: a zeroed Shared buffer whose address stands in an address table's entries nothing is bound to */
    struct nvg_buffer *_Atomic zero_buf;
    uint32_t zero_failed;
    int (*commit_hook[NVG_EXT_SLOTS])(struct nvg_cmd *);   /* nvg_dev_commit_hook */
    /* the packages' own per-device state (nvg_dev_ext_set): destroyed with the device, after the GPU is idle and every
     * deferred release ran */
    void *ext[NVG_EXT_SLOTS];
    void (*ext_destroy[NVG_EXT_SLOTS])(struct nvg_device *, void *);
    /* B5: 0 off; 1 rebuildable with the same GPU addresses (capture replay); 2 host tests only (NVG_RECOVER_TEST=1, no
     * capture replay: addresses move). rmem: under rmu (taken alone or under d->mu, never the other way). */
    int recover;
    _Atomic int recover_off;   /* the card refused exportable memory: plain memory from then, no rebuild after a loss */
    uint32_t generation;              /* rebuilds done */
    pthread_mutex_t rmu;
    struct rmem *rmem; size_t nrmem, caprmem;
    PFN_vkGetDeviceMemoryOpaqueCaptureAddress mem_capture;
    PFN_vkGetBufferOpaqueCaptureAddress buf_capture;
    struct nvg_buffer **bufs; size_t nbufs, capbufs;   /* under mu: every registered buffer (nvg_buffer.reg) */
    struct nvg_kernel *kernels;       /* under mu: every kernel (B5: their variants go with a lost device) */
    struct nvg_cmd *cmds;             /* under mu: every command buffer not freed yet */
    struct nvg_device_info info;      /* how it was made (B5: the new device is made the same way) */
    char *info_app;
    /* B5 package hooks: detach destroys the package's objects of the lost device (the state stays), attach makes them on
     * the new one (nvg_dev_ext_rebuild). A slot with state and no hooks keeps the device lost. */
    void (*ext_detach[NVG_EXT_SLOTS])(struct nvg_device *, void *);
    int (*ext_attach[NVG_EXT_SLOTS])(struct nvg_device *, void *);
    int (*ext_can[NVG_EXT_SLOTS])(struct nvg_device *, void *, char *, size_t);
    int (*ext_finish[NVG_EXT_SLOTS])(struct nvg_device *, void *);
    /* the new mapping of host-visible memory at the app's old CPU address (nvg_device_set_cpu_rebind) */
    int (*cpu_rebind)(uint64_t old, uint64_t now, uint64_t bytes);
    /* that old address kept for the app between the old memory's end and the rebind, and an alias's end (nvg_device_set_cpu_hold) */
    int (*cpu_hold)(uint64_t old, uint64_t bytes, int alias);
    int (*cpu_unbind)(uint64_t old, uint64_t bytes);
    /* the ICD's memory descriptors: dup and close (nvg_device_set_fd_ops; libc's by default) */
    int (*fd_dup)(int fd);
    int (*fd_close)(int fd);
    int instance_borrowed;            /* B5: a rebuild's shell, made on the lost device's instance (never destroys it) */
    /* idle release (nvg_memmgr.h NVG_MM_IDLE_*): a thread that, once a second, lets go what an app that stopped working
     * keeps for reuse (the packages' parked memory through ext_idle, then the allocator's empty blocks and kept dedicated
     * memory once nothing was allocated for NVG_MM_IDLE_POOL_MS). smu: one tick or one rebuild at a time (taken before mu
     * and rmu). mem_ms: the last allocation, monotonic ms. */
    void (*ext_idle[NVG_EXT_SLOTS])(struct nvg_device *, void *);
    _Atomic uint64_t mem_ms;
    /* B5 gate: while a rebuild moves the VkDevice, another thread's create or release waits (NVG_GATE) */
    pthread_mutex_t gm;
    pthread_cond_t gcv;
    int gate_closed, gate_active;
    pthread_mutex_t smu, imu;
    pthread_cond_t icv;
    pthread_t idle_thr;
    int idle_started, idle_stop;
};

struct variant { uint32_t local[3], tg[NVG_TG_SLOTS]; VkPipeline pipe; };
struct nvg_kernel {
    struct nvg_device *d;
    nvg_kernel_build_fn build;
    void *ctx;
    uint32_t static_tg;
    pthread_mutex_t mu;
    struct variant *v;   /* grows: no cap of our own on a kernel's variants */
    unsigned n, cap;
    struct nvg_kernel *knext, *kprev;   /* d->kernels */
};

struct nvg_cmd {
    struct nvg_device *d;
    struct nvg_cb *cb;
    struct chunk *chunks;             /* chunks[0] is the one being filled */
    atomic_int refs;                  /* the caller and, once committed, the completion handler */
    int error;
    char text[320];
    /* compute state */
    int in_compute;
    struct nvg_kernel *kernel;
    VkPipeline bound;
    uint64_t addr[NVG_ADDRESS_TABLE_ENTRIES];
    const struct nvg_buffer *buf[NVG_ADDRESS_TABLE_ENTRIES];
    uint64_t off[NVG_ADDRESS_TABLE_ENTRIES];
    uint32_t tg_len[NVG_TG_SLOTS];
    VkDescriptorPool *dpools; size_t ndpools, capdpools; uint32_t dpool_left;   /* nvg_cmd_args_set */
    /* argument sets already written in this command buffer, by content (stage, table, the hooks' writes): a draw or
     * dispatch whose bindings are those of an earlier one binds the same set (written once, never updated after) */
    struct args_set_entry { VkDescriptorSet set; VkBuffer table; uint64_t hash; uint32_t stage, n; size_t first; }
        aset[NVG_ARGS_SET_CACHE];
    unsigned naset, aset_next;
    struct args_set_write { uint32_t binding, type, layout, pad; uint64_t sampler, view; } *asw; size_t nasw, capasw;
    struct commit_hook { int (*fn)(struct nvg_cmd *, void *); void *arg; } *commits; size_t ncommits, capcommits;
    int committed_hooks;              /* nvg_cmd_commit_hooks ran */
    struct nvg_hz_use *uses;          /* NVG_CMD_USES entries, made at the first dispatch/draw (nvg_cmd_uses) */
    /* the packages' own state of this command buffer (nvg_cmd_ext_set): freed with the command buffer */
    void *ext[NVG_EXT_SLOTS];
    void (*ext_free[NVG_EXT_SLOTS])(struct nvg_cmd *, void *);
    struct nvg_cmd *cnext, *cprev;    /* d->cmds */
};

/* ---- helpers (nvg_device.c) ----------------------------------------------------------------------------------------- */
void nvg_say(char *why, size_t n, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
/* the command buffer's first error (later ones are dropped): it ends in MTLCommandBufferStatusError with this text */
void nvg_cmd_fail(struct nvg_cmd *c, int err, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
int nvg_grow(void **p, size_t *cap, size_t need, size_t elem);
/* the live VkDeviceMemory of an allocation's memory (al->memory, or any handle nvg_dev_alloc_memory gave): the same
 * handle until the device is rebuilt (B5), the new device's afterwards. Use it for every Vulkan call on that memory,
 * and only for the device's memory: key is a name, not a handle. A package's own VkDeviceMemory (an import) is used
 * as it is and never passed here: after a rebuild its value may be the key of a memory of the device. */
VkDeviceMemory nvg_dev_memory(struct nvg_device *d, uint64_t key);
/* B5: 1 when key names a memory the core makes again after a loss (the allocator's, exportable) */
int nvg_dev_memory_rebuildable(struct nvg_device *d, uint64_t key);
/* B5, to say only: 1 when value is the handle one of those memories has on this device now. The driver gives out again
 * the handle values of the device that is gone, so a handle kept from before the loss can read as one of these. */
int nvg_dev_memory_live(struct nvg_device *d, uint64_t value);
/* B5: whether a process asks for the rebuild. env: NVG_RECOVER (1 on, anything else off); unset, on with NVIDIA's device in
 * every process, WindowServer included (validated there with a real fault, reinicio35) */
static inline int nvg_recover_wanted(const char *env, uint32_t require_vendor) { return env ? env[0] == '1' : require_vendor == 0x10de; }
/* B5: a package's last step of a rebuild, after every package's attach (an owner of imports has made them again) */
void nvg_dev_ext_rebuild_finish(struct nvg_device *d, int slot, int (*finish)(struct nvg_device *, void *));
/* The package's idle release, called about once a second from the device's idle thread (never under d->mu, never during
 * a rebuild): it gives back what it parked for reuse and no longer needs (nvg_memmgr.h). */
void nvg_dev_ext_idle(struct nvg_device *d, int slot, void (*idle)(struct nvg_device *, void *));
/* a Vulkan device entry point (NULL when the driver has none) */
PFN_vkVoidFunction nvg_dev_proc(struct nvg_device *d, const char *name);
/* registers a buffer the caller made and bound itself (buffer, address, length, storage, contents, foreign = NVG_BUF_IMPORT and al
 * describing its memory): its rid and hazard entry. On failure (VK_ERROR_OUT_OF_HOST_MEMORY) the VkBuffer is destroyed
 * and b freed. nvg_buffer_destroy releases it like any other (foreign memory is left to the caller). */
int nvg_dev_buffer_register(struct nvg_device *d, struct nvg_buffer *b);
/* a Vulkan instance or physical-device entry point (vkGetPhysicalDeviceFormatProperties2, ...); NULL when none */
PFN_vkVoidFunction nvg_dev_iproc(struct nvg_device *d, const char *name);
/* a memory type with every want bit, best with pref and without avoid; -1 when none */
int nvg_dev_type_device_local(const struct nvg_device *d, uint32_t type);
/* priority hint for the driver's pager (dedicated device-local allocation; no-op when the driver does not page) */
void nvg_dev_memory_priority(struct nvg_device *d, const struct nvg_allocation *al, float priority);
/* the soft VRAM gate: 1 when `size` bytes in this device-local type should go to system memory (nvg_vramgate.h) */
int nvg_dev_vram_gate(struct nvg_device *d, uint32_t type, uint64_t size);
int nvg_dev_pick_type(const struct nvg_device *d, uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags pref,
                      VkMemoryPropertyFlags avoid);
/* the memory types nvg_buffer_create uses per storage mode (NVG_STORAGE_*) and for upload chunks */
uint32_t nvg_dev_storage_type(const struct nvg_device *d, int storage);
/* memory from the device's allocator (VkDeviceMemory al->memory at al->offset; *map the CPU address when the type is
 * host visible, else NULL), and its release; nvg_dev_free_memory only once the GPU is done (nvg_dev_defer_fn) */
int nvg_dev_alloc_memory(struct nvg_device *d, uint32_t type, uint64_t size, uint64_t align, struct nvg_allocation *al, void **map);
/* What the device's allocator holds, for a refusal's reason: "in use ... MiB in ... allocations, ... blocks, ... dedicated". */
void nvg_dev_mem_note(struct nvg_device *d, char *buf, size_t n);
void nvg_dev_free_memory(struct nvg_device *d, const struct nvg_allocation *al);
/* Placement (nvg_place.h, the one chain for images and buffers): memory of `type` (or system memory, or video memory again)
 * for a resource that `bind` binds to it; give_back (may be NULL) returns what the package keeps parked before room is made.
 * 0 with *al (and *map when host visible, *in_vram) set and bound; the driver's error, after one line on stderr, when
 * nothing could be found. The caller must not hold d->mu. */
struct nvg_dev_place_req {
    uint32_t type, type_bits;
    uint64_t size, align;
    int (*bind)(void *ctx, VkDeviceMemory memory, uint64_t offset);
    void (*give_back)(struct nvg_device *d, void *ctx);
    void *ctx;
    const char *what;   /* for the SPILLED and refused lines: "image 512x512 BC7_RGBAUnorm", "buffer" */
};
int nvg_dev_place(struct nvg_device *d, const struct nvg_dev_place_req *q, struct nvg_allocation *al, void **map, int *in_vram);
/* fn(d, arg) once the physical queue completed everything submitted so far (at once if nothing is in flight), run
 * without d->mu held (fn may free memory). 0, or -1 on no memory (fn was not queued). */
int nvg_dev_defer_fn(struct nvg_device *d, void (*fn)(struct nvg_device *, void *), void *arg);
/* a package's per-device state, made on first use under d->mu by make (which must not take d->mu or allocate through
 * nvg_dev_alloc_memory; NULL: no memory); destroy runs at device destruction, without d->mu, after the GPU is idle and
 * every deferred release ran. Returns the slot's state. */
/* The address an address table holds for a [[buffer(n)]] nothing is bound to: a zeroed buffer of NVG_ZERO_BUFFER_BYTES
 * made once per device, so that a shader reading an unbound argument (its uniforms, an argument buffer's texture and
 * sampler handles) reads zeros (handle 0: the heap's null descriptor) instead of virtual address 0, which on the 5050
 * left the 3D engine stalled until CTX SWITCH TIMEOUT (Xid 109, No Man's Sky 15-dic). 0 if it cannot be made. Not under
 * d->mu. */
#define NVG_ZERO_BUFFER_BYTES 65536u
uint64_t nvg_dev_zero_address(struct nvg_device *d);
/* an address table being uploaded (NVG_ADDRESS_TABLE_ENTRIES entries): its 0 entries get nvg_dev_zero_address; how many
 * were filled is added to *count when count is not NULL */
void nvg_table_fill_unbound(struct nvg_cmd *c, uint64_t *table, uint64_t *count);
void *nvg_dev_ext(struct nvg_device *d, int slot, void *(*make)(struct nvg_device *), void (*destroy)(struct nvg_device *, void *));
/* B5: a package's rebuild hooks for its slot (nvg_device_rebuild): detach(d, state) with the lost device still there,
 * destroys every Vulkan object the package made on it, keeping its own structs; attach(d, state) on the new device makes
 * them again (0, or -1: the device stays lost); can (optional), asked before anything is destroyed: 0 when the state
 * cannot be made again honestly (why says what), the device then stays lost as it is. Registered once, with the state. */
void nvg_dev_ext_rebuild(struct nvg_device *d, int slot, int (*can)(struct nvg_device *, void *, char *, size_t),
                         void (*detach)(struct nvg_device *, void *), int (*attach)(struct nvg_device *, void *));
/* a package's per-command-buffer state (no lock: a command buffer is encoded by one thread at a time) */
void *nvg_cmd_ext(struct nvg_cmd *c, int slot, void *(*make)(struct nvg_cmd *), void (*release)(struct nvg_cmd *, void *));
/* size bytes of this command buffer's upload memory (host visible, coherent, kept until it completes; usable as uniform, storage, vertex, index, indirect and transfer source/destination), aligned to align
 * (a power of two up to 256): its CPU address, buffer and offset, and GPU address. 0, or a VkResult. */
int nvg_cmd_upload(struct nvg_cmd *c, uint32_t size, uint32_t align, void **cpu, VkBuffer *buffer, uint64_t *offset,
                   VkDeviceAddress *address);
/* the barriers the uses need against what this command buffer and the queue's earlier work did with the same resources,
 * recorded now (nvg_exec hazards); -1 after nvg_cmd_fail */
int nvg_cmd_point(struct nvg_cmd *c, const struct nvg_hz_use *u, size_t n);
/* a package registers its hook once (at its first use, before recording); NULL removes it */
void nvg_dev_set_args_hook(struct nvg_device *d, int slot, const struct nvg_args_hook *h);
/* 1 when a registered hook has something bound for stage in this command buffer */
int nvg_cmd_args_bound(struct nvg_cmd *c, int stage);
/* the hazard uses (appended at u[n..cap)) and descriptor writes of every hook for stage: the new n, or -1 */
int nvg_cmd_args_uses(struct nvg_cmd *c, int stage, struct nvg_hz_use *u, size_t n, size_t cap);
/* the hooks' uses that are new since stamps (NVG_EXT_SLOTS entries, updated); all: every use, as nvg_cmd_args_uses
 * (a new barrier segment, whose uses start empty). Count, or -1 after nvg_cmd_fail. */
int nvg_cmd_args_uses_since(struct nvg_cmd *c, int stage, struct nvg_hz_use *u, size_t cap, uint64_t *stamps, int all);
/* a fresh argument set of stage (NVG_LAYOUT_*) for this command buffer, kept until it completes, with the address
 * table written at 640 (table: the chunk buffer, dynamic offset given at bind time) and every hook's writes applied;
 * VK_NULL_HANDLE after nvg_cmd_fail */
VkDescriptorSet nvg_cmd_args_set(struct nvg_cmd *c, int stage, VkBuffer table);
VkDescriptorSet nvg_cmd_args_set_merged(struct nvg_cmd *c, int stage, VkBuffer table, int also);
uint32_t nvg_args_object_mirror(uint32_t binding);   /* M11: an object slot's binding in the mesh's set (air2nvvm --slot-mirror) */
/* the command buffer's array of NVG_CMD_USES hazard uses for one dispatch/draw (NULL after nvg_cmd_fail) */
struct nvg_hz_use *nvg_cmd_uses(struct nvg_cmd *c);
/* every hook's prepare for stage (nvg_args_hook.prepare): 0, or -1 */
int nvg_cmd_args_prepare(struct nvg_cmd *c, int stage, VkCommandBuffer cb, VkPipelineLayout layout, VkPipelineBindPoint bp);
/* every hook's encoder_end: the render package calls it when a render encoder ends (compute does it itself) */
void nvg_cmd_args_encoder_end(struct nvg_cmd *c);
/* fn(c, arg) when the command buffer is committed, before it is submitted (nvg_cmd_commit_hooks), in the order they were
 * queued; a hook that fails calls nvg_cmd_fail and returns -1. 0, or -1 on no memory (after nvg_cmd_fail). */
int nvg_cmd_on_commit(struct nvg_cmd *c, int (*fn)(struct nvg_cmd *, void *), void *arg);
/* a package's hook for every command buffer of the device (any one may touch an IOSurface): nvg_cmd_commit_hooks runs
 * these first, in slot order, then the command buffer's own; registered once before recording; NULL removes it */
void nvg_dev_commit_hook(struct nvg_device *d, int slot, int (*fn)(struct nvg_cmd *));
/* the VkCommandBuffer being recorded and the device's functions (nvg_cb_*: nvg_queue.h) */
struct nvg_cb *nvg_cmd_cb(struct nvg_cmd *c);
/* The gate: NVG_GATE(d) at the top of a function holds it until the function returns. A thread already inside passes
 * (nested calls, and the rebuild's own). Both waits are bounded: a rebuild that cannot close it in time is refused, and a
 * creator that waited too long goes on as it did without the gate (never a hang). */
struct nvg_device *nvg_gate_enter(struct nvg_device *d);
void nvg_gate_leave(struct nvg_device **d);
int nvg_gate_close(struct nvg_device *d);   /* 0 closed: this thread alone is inside */
void nvg_gate_open(struct nvg_device *d);
#define NVG_GATE(d) __attribute__((cleanup(nvg_gate_leave), unused)) struct nvg_device *gate_ = nvg_gate_enter(d)

#endif
