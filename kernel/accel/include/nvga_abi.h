/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGAccelerator (NVGA) user-client ABI, version 1 (DRAFT, phase A0: designed and tested on the host, nothing loaded).
 * Design: 2508c38b:docs/historico/diseno/NVGA-0-contrato-y-diseno.md.
 *
 * NVGAccelerator is the IOAccelerator of xnu-nvg: the class WindowServer, IOSurface and Metal.framework open for the
 * card. It replaces the reference driver's accelerator kext. Apple's own user clients (IOAccelSharedUserClient2, IOAccelDevice2, the
 * command queue and display pipe clients) come from IOAcceleratorFamily2 unchanged; this header holds only the
 * vendor user-client types NVGA adds in its own range, which every process that may open an IOAccelerator can open,
 * the app sandbox included:
 *
 *   NVGA_UC_CONTROL   surfaces (grant, dirty, write holds), presentation statistics, capabilities.
 *   NVGA_UC_RMT_CTL   an RMT connection to NVGRM's control device (Linux /dev/nvidiactl), carried by the accelerator
 *   NVGA_UC_RMT_GPU   an RMT connection to the GPU (Linux /dev/nvidiaN), carried by the accelerator
 *   NVGA_UC_RMT_UVM   a connection to UVM (Linux /dev/nvidia-uvm), carried by the accelerator
 *
 * The RMT types exist because a sandboxed process may open user clients of IOAccelerator services but not of an
 * arbitrary IOService (the reference driver learned the same and routes "NV" types through its accelerator). They carry the very
 * selectors of NVGRM's XnuNvgRMT client (kernel/xnu/kpi/nvxnu_userclient.cpp): 0 caps, 1 escape, 2 index, 3 event
 * wait, 4 map, 5 unmap; the UVM one, those of its XnuNvgUVMC (kernel/xnu/include/nvxnu_uvm.h). Nothing is translated on the
 * way.
 *
 * Compatibility: NVGA_SEL_SURF_GRANT and NVGA_SEL_SURF_DIRTY take the same 40-byte record as the reference driver's NVRM escapes
 * 0xE2/0xE3 (NVRMSurfShareEsc v2, native/rm_root.h struct nvg_surf_share), the record Stage 145's zero-copy path
 * already validated on the RTX 5050. vfd changes its transport, not its logic.
 */
#ifndef NVGA_ABI_H
#define NVGA_ABI_H
#include <stddef.h>
#include <stdint.h>

#define NVGA_ABI_MAJOR 1u
#define NVGA_ABI_MINOR 6u   /* 1: NVGA_HOLD_ARM_FD; 2: NVGA_SEL_PRESENT_SUBMIT; 3: NVGA_ST_COMPOSITOR; 5: SURF_STATE gen;
                               4: NVGA_UC_RMT_KIND block; 6: SURF_STATE pitch (video memory of the driver's rows) */

/* IOServiceOpen types: 'N' 'G' in the high half keeps clear of the family's small numbers and the reference driver's 'N' 'V'. */
#define NVGA_UC_TYPE_MASK 0xffff0000u
#define NVGA_UC_TYPE_BASE 0x4e470000u
#define NVGA_UC_CONTROL   0x4e470001u
#define NVGA_UC_RMT_CTL   0x4e470100u
#define NVGA_UC_RMT_GPU   0x4e470101u
#define NVGA_UC_RMT_UVM   0x4e470102u   /* NVGRM answers kIOReturnBadArgument when it is from before this kind */
/* ABI 1.4: the RMT block, NVGA_UC_RMT_CTL + RM kind for kinds 0..255 (CTL is kind 0, GPU kind 1). NVGA hands every
 * kind of the block to NVGRM, which answers for the kinds it knows. */
#define NVGA_UC_RMT_COUNT 0x100u
#define NVGA_UC_RMT_KIND(k) (NVGA_UC_RMT_CTL + (uint32_t) (k))

/* NVGA_UC_CONTROL selectors (IOConnectCallMethod). */
enum nvga_selector {
    NVGA_SEL_CAPS = 0,        /* out: struct nvga_caps                                                       */
    NVGA_SEL_SURF_GRANT = 1,  /* in/out: struct nvga_surf_share (ref 0xE2 SURF_VRAM)                        */
    NVGA_SEL_SURF_DIRTY = 2,  /* in/out: struct nvga_surf_share (ref 0xE3 SURF_DIRTY)                       */
    NVGA_SEL_HOLD = 3,        /* in/out: struct nvga_hold_req (R10: open, arm, cancel a write hold)          */
    NVGA_SEL_SURF_STATE = 4,  /* in/out: struct nvga_surf_state (readiness, residency, block; for tests too) */
    NVGA_SEL_PRESENT_STATS = 5, /* in: head; out: struct nvga_present_stats                                  */
    NVGA_SEL_SURF_EXPORT = 6, /* in/out: struct nvga_surf_export (RM object export to an fd, NVGA-D3)       */
    NVGA_SEL_PRESENT_SUBMIT = 7, /* root only; in/out: struct nvga_present_submit (A5: flip a plane, no WS) */
    NVGA_SEL_COUNT
};
/* The same call as NVGA_SEL_HOLD under a number Safari's GPU process may send. WebKit's sandbox
 * (com.apple.WebKit.GPUProcess.sb, iokit-connection "IOAccelerator" with its message filter) lets only some method
 * numbers through to an accelerator's user clients, and 3 is not one of them. 264 is. Older kexts answer
 * kIOReturnUnsupported, and the caller then uses NVGA_SEL_HOLD. */
#define NVGA_SEL_HOLD_SANDBOX 264u
/* NVGA_SEL_SURF_STATE for several planes in one call (one crossing, one take of the family's lock): in/out an array of 1
 * to NVGA_SURF_STATES_MAX struct nvga_surf_state. It answers status and ready (and the core's other fields) as the single
 * call does, but not the pitch of a plane NVGA does not have yet. An older kext answers kIOReturnUnsupported. */
#define NVGA_SEL_SURF_STATES 265u
#define NVGA_SURF_STATES_MAX 32u
static inline uint32_t nvga_sel_canonical(uint32_t selector)
{
    return selector == NVGA_SEL_HOLD_SANDBOX ? (uint32_t) NVGA_SEL_HOLD : selector;
}

/* Status values in the records (never an errno: the IOReturn of the call says whether the record was read). */
#define NVGA_ST_OK           0u
#define NVGA_ST_INVALID      0x80000001u  /* malformed record, unknown op, zero size                               */
#define NVGA_ST_NO_SURFACE   0x80000002u  /* no such IOSurface plane, or the task does not hold it                  */
#define NVGA_ST_NOT_OWNER    0x80000003u  /* the RM client named is not one of the calling task's                    */
#define NVGA_ST_MOVED        0x80000004u  /* the plane's video memory is no longer the block the caller names       */
#define NVGA_ST_BUSY         0x80000005u  /* a writer has not finished (CPU access, eviction, free)                  */
#define NVGA_ST_NO_VRAM      0x80000006u  /* the RM refused the video memory                                         */
#define NVGA_ST_LIMIT        0x80000007u  /* a per-surface or per-task limit (grants, holds, bytes)                  */
#define NVGA_ST_UNSUPPORTED  0x80000008u  /* layout, format or plane this version cannot share                       */
#define NVGA_ST_RM           0x80000009u  /* the RM failed an operation that should not fail; logged with its code  */
#define NVGA_ST_COMPOSITOR   0x8000000au  /* F4 (ABI 1.3): a hold on a plane the compositor owns, from another task  */

#define NVGA_CAP_SURF_GRANT    0x0001u  /* NVGA_SEL_SURF_GRANT / DIRTY                                     */
#define NVGA_CAP_HOLDS         0x0002u  /* NVGA_SEL_HOLD with semaphore-surface wake-ups (no polling)      */
#define NVGA_CAP_HOLDS_POLLED  0x0004u  /* holds work, but readiness is checked on a timer (no RM callback) */
#define NVGA_CAP_RMT           0x0008u  /* NVGA_UC_RMT_CTL / NVGA_UC_RMT_GPU                               */
#define NVGA_CAP_SCANOUT       0x0010u  /* display pipe flips IOSurface video memory directly (NVGDisplay)  */
#define NVGA_CAP_CPU_PAGEOFF   0x0020u  /* CPU locks of VRAM surfaces are served                            */
#define NVGA_CAP_SURF_EXPORT   0x0040u  /* NVGA_SEL_SURF_EXPORT                                            */

struct nvga_caps {
    uint32_t abi_major, abi_minor;
    uint32_t caps;              /* NVGA_CAP_*                                                       */
    uint32_t rm_version[3];     /* selected NVIDIA release: major, minor, patch                         */
    uint32_t pci_vendor, pci_device;
    uint64_t vram_bytes;        /* what the RM reports for the GPU                                  */
    uint64_t vram_budget;       /* what NVGA lets IOSurfaces take (the rest is the apps')           */
    uint32_t max_grants_per_plane, max_holds_per_plane;
};
_Static_assert(sizeof(struct nvga_caps) == 56, "nvga_caps");

/* The record of the reference driver's NVRMSurfShareEsc v2 (native/rm_root.h), field for field:
 *   GRANT  in: surface, plane, client (the caller's RM client that will DUP the memory), size (bytes it needs)
 *          out: source_client, source_memory (the accelerator's RM client and memory handle), size (granted,
 *          64 KiB multiple), block (the name of this video memory; changes when the plane moves), status
 *   DIRTY  in: surface, plane, block (0, or the block the caller imported); out: status. The caller's completed GPU
 *          writes made the video memory the newest copy of the plane.
 * plane: the plane index, or NVGA_PLANE_RANGED | index: size then carries (offset << 32 | bytes) of a sub-range. */
#define NVGA_SURF_SHARE_VERSION 2u
#define NVGA_PLANE_RANGED 0x20000000u
struct nvga_surf_share {
    uint32_t version, surface, plane, client, source_client, source_memory, status, block;
    uint64_t size;
};
_Static_assert(sizeof(struct nvga_surf_share) == 40 && offsetof(struct nvga_surf_share, size) == 32,
               "same record as NVRMSurfShareEsc v2");

/* NVGA_SEL_SURF_EXPORT (NVGA-D3, the path NVIDIA's own drivers use): the caller turned one of its RMT control
 * connections into an empty export descriptor (NV0000_CTRL_CMD_OS_UNIX_EXPORT_OBJECT_TO_FD with FLAGS_EMPTY_FD on its
 * own RM client, fd = that connection's index) and names it here; the accelerator associates the plane's video
 * memory with it exactly as NVKMS KAPI's exportMemory does (the same control from the accelerator's kernel client).
 * The caller then imports it like any opaque fd: VkImportMemoryFdInfoKHR(OPAQUE_FD) -> IMPORT_OBJECT_FROM_FD. No RM
 * handle of the accelerator ever reaches the process. One export per descriptor, as in RM. */
struct nvga_surf_export {
    uint32_t surface, plane;   /* in (plane as in nvga_surf_share)                                          */
    int32_t  fd;               /* in: the caller's RMT connection index, made empty for export               */
    uint32_t status;
    uint32_t block, pad;       /* out                                                                        */
    uint64_t size;             /* in: bytes the caller needs (or offset << 32 | bytes, ranged); out: granted */
};
_Static_assert(sizeof(struct nvga_surf_export) == 32, "nvga_surf_export");

/* Write holds (RMT R10). A writer opens a hold when it records the first command that writes the plane and arms it
 * with the value its semaphore surface will reach when that work is done. Readers (WindowServer, a capture, a CPU
 * lock, the display pipe) see the plane ready only after outstanding writes complete. Open holds require the
 * caller's explicit completion/cancel; armed holds require their semaphore value. Deadlines are diagnostic and
 * never imply completion. An unresolved orphan requires verified GPU recovery.
 *
 * NVGA_HOLD_ARM_FD arms a hold from a timeline the writer exported (NVGMetal: VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD
 * of its physical timeline) instead of naming RM handles it does not know: sem_client is the caller's RMT connection
 * index the timeline was exported to (int32), sem_object must be 0, sem_index and value as for NVGA_HOLD_ARM. The
 * kernel imports the object into its own RM client (NV0000_CTRL_CMD_OS_UNIX_IMPORT_OBJECT_FROM_FD) and accepts it only
 * if it is an NV_SEMAPHORE_SURFACE (class 0x00da); anything else is NVGA_ST_UNSUPPORTED, and the class it found is
 * logged. The connection keeps its export: the caller closes it when it wants. */
enum nvga_hold_op { NVGA_HOLD_OPEN = 1, NVGA_HOLD_ARM = 2, NVGA_HOLD_CANCEL = 3, NVGA_HOLD_ARM_FD = 4 };
#define NVGA_HOLD_OPEN_TIMEOUT_NS  2000000000ull   /* 2 s: longer than any frame, shorter than a user's patience */
#define NVGA_HOLD_ARMED_TIMEOUT_NS 10000000000ull  /* 10 s: the GPU did not reach the value (hang or Xid)         */
struct nvga_hold_req {
    uint32_t op;               /* enum nvga_hold_op                                                      */
    uint32_t surface, plane;
    uint32_t hold;             /* out of OPEN, in of ARM/CANCEL                                          */
    uint32_t sem_client;       /* ARM: the caller's RM client holding the semaphore surface; ARM_FD: the   */
                               /* caller's RMT connection index holding the exported timeline              */
    uint32_t sem_object;       /* ARM: its NV_SEMAPHORE_SURFACE (class 0x00da) object; ARM_FD: 0        */
    uint32_t sem_index;        /* ARM: which semaphore of the surface                                   */
    uint32_t status;
    uint64_t value;            /* ARM: the value that means "written"                                    */
};
_Static_assert(sizeof(struct nvga_hold_req) == 40, "nvga_hold_req");

enum nvga_residency_bits { NVGA_VALID_VRAM = 1u, NVGA_VALID_SYS = 2u };
struct nvga_surf_state {
    uint32_t surface, plane;   /* in                                                                        */
    uint32_t status;
    uint32_t valid;            /* NVGA_VALID_*: which copies hold the newest content                        */
    uint32_t block;
    uint32_t grants, holds_open, holds_armed;
    uint32_t ready;            /* 1 when no write is outstanding                                            */
    uint32_t scanout;          /* 1 while a display head scans it out                                        */
    uint64_t bytes;
    /* ABI 1.5 (audit 14-dic, NVGA 0.6.39): a caller that passes the 56-byte record gets the plane's write generation. gen moves at
     * every write NVGA hears of (DIRTY, a write hold opened, a CPU write lock, the kext's own writes) and never goes
     * back, so a reader can tell a write it missed even when a page-off made the system copy valid again. A kext
     * without it refuses the 56-byte record (the caller retries with 48 and has no generation). */
    uint32_t gen;
    uint32_t gen_valid;        /* 1: gen is the kext's                                                       */
    /* ABI 1.6 (NVGA 0.6.43, IOSurface rows of 64 bytes): a caller that passes the 64-byte record gets the row pitch of the
     * plane's video memory. It is bytes_per_row, or, for a plane whose rows are not a multiple of 128 bytes, those rows
     * rounded up to 128 (the driver's own linear layout: NVGA converts the rows at every copy). An importer lays its
     * image or buffer out with this pitch. A kext without it refuses the 64-byte record (retry with 56, then 48). */
    uint32_t pitch;
    uint32_t pitch_valid;      /* 1: pitch is the kext's                                                     */
};
#define NVGA_SURF_STATE_V1_SIZE 48u
#define NVGA_SURF_STATE_V2_SIZE 56u
_Static_assert(sizeof(struct nvga_surf_state) == 64, "nvga_surf_state");

/* Per display head, since the accelerator started (the telemetry doc 05 §7 asks for). */
struct nvga_present_stats {
    uint32_t head, status;
    uint64_t submitted;        /* transactions WindowServer handed the display pipe                          */
    uint64_t flipped;          /* flips issued to NVGDisplay                                                  */
    uint64_t completed;        /* flips the hardware latched (vblank)                                         */
    uint64_t replaced;         /* ready transactions superseded before a flip (no vsync, mailbox)             */
    uint64_t waited_ns;        /* total time transactions waited for writers                                  */
    uint64_t last_commit_ns, last_ready_ns, last_flip_ns, last_vblank_ns;
};
_Static_assert(sizeof(struct nvga_present_stats) == 80, "nvga_present_stats");

/* NVGA_SEL_PRESENT_SUBMIT (ABI 1.2, A5): queue one plane of an IOSurface the caller holds for scan-out on a display
 * head, as WindowServer's display pipe transactions do (2508c38b:docs/historico/diseno/NVGA-A5-pantalla.md). Root only: it takes the screen
 * from WindowServer. For nvga_ctl flip. surface 0 hands the head back to the framebuffer's own buffer. */
struct nvga_present_submit {
    uint32_t head;             /* in: display head (nvgfb head_info)                                         */
    uint32_t surface, plane;   /* in: IOSurface id and plane index                                           */
    uint32_t vsync;            /* in: 1 FIFO, 0 mailbox (a newer frame replaces one still waiting)            */
    uint32_t status;           /* out: NVGA_ST_*                                                              */
    uint32_t pad;              /* 0                                                                           */
};
_Static_assert(sizeof(struct nvga_present_submit) == 24, "nvga_present_submit");

#endif
