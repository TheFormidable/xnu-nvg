/* SPDX-License-Identifier: Apache-2.0 */
/* The registry's admitted NVOS32 allocation profiles (what the driver may ask the RM for through the native layer),
 * kept apart from vfd.c so a host test (test_heap_profile.c) runs the same predicates. Nothing here allocates: it
 * answers 0 (refuse), 1 (the ICD's heap families) or 2..4 (VA reservations). */
#ifndef NVG_RM_HEAP_PROFILE_H
#define NVG_RM_HEAP_PROFILE_H
#include <stdint.h>
#include <stddef.h>
#include "rm_root.h"

/* NVIDIA's own GL (EGL/eglcore, probe GL-E1). Only the exact combination observed on K1 is admitted:
 *   flags 0xc000 = MEMORY_HANDLE_PROVIDED|MAP_NOT_REQUIRED (never mapped by the CPU);
 *   attr 0x22004 = DEPTH_32|COMPR_ANY|FORMAT_BLOCK_LINEAR, VIDMEM, default page size; attr2 4 = GPU_CACHEABLE;
 *   type 0 = IMAGE, no alignment (64x64, 0x4000 bytes asked). RM places and sizes it.
 * Two owner tags carry it: eglcore's 0x474c0463 (the pbuffer surface) and 0x474c0000, the Vulkan ICD's tag too
 * (the FBO's renderbuffer). Neither tag opens anything else here. */
static inline int gl_image_profile(const struct nvg_heap_alloc *a){
    if((a->owner!=0x474c0463u&&a->owner!=0x474c0000u)||!a->memory||a->range_begin||
       (a->range_end&&a->range_end!=UINT64_MAX)||!a->size||a->size>NVG_WORKER_HEAP_MAX-65536)return 0;
    return a->type==0&&a->flags==0xc000u&&a->attr==0x22004u&&a->attr2==4&&!a->alignment;
}
/* NVIDIA's GL depth/stencil renderbuffer (E4b-1, gld_spy_probe on K1, 12-dic, 256x256 GL_DEPTH24_STENCIL8): type 1 =
 * DEPTH with the surface extent, the Vulkan ICD's tag 0x474c0000, flags 0xc000 as above, attr2 4, no alignment, and
 * exactly the two attr words eglcore asked for: 0x222004 (the image attrs with ZCULL) and 0x2222004 (the same with
 * the compression bit). RM places, sizes and compresses it; nothing else of type 1 is opened by this. */
static inline int gl_depth_profile(const struct nvg_heap_alloc *a){
    if(a->owner!=0x474c0000u||!a->memory||a->range_begin||(a->range_end&&a->range_end!=UINT64_MAX)||!a->size||
       a->size>NVG_WORKER_HEAP_MAX-65536)return 0;
    return a->type==1&&a->flags==0xc000u&&(a->attr==0x222004u||a->attr==0x2222004u)&&a->attr2==4&&!a->alignment&&
           a->width&&a->height;
}
/* NVIDIA's GL inside a real app (Chess.app on K1, 12-dic 18:44): two more exact combinations, owner 0x474c0000, flags
 * 0xc00d (the ICD's 0x400d with MAP_NOT_REQUIRED), attr2 4, no alignment, no extent, no range:
 *   type 2 (TEXTURE) attr 0x22004 (the image attrs), 0x200000/0x100000/0x15c00 observed;
 *   type 1 (DEPTH)   attr 0xa2004, 0x4a6000 observed.
 * RM places and sizes them; nothing else of these types is opened by this. */
/* The TEXTURE attr words NVIDIA's GL asked for on K1 (12-13 dic, Chess and the format sweep of the compatibility
 * profile: gluBuild2DMipmaps of L/A/I, LA, RGB 2x2 and 2048, RGBA), each with the sysmem form it retries with when
 * the first is refused: 8-bit 0x20001/0xa2020001, 16-bit 0x20002/0xa2020002, 32-bit 0x20004/0xa2020004,
 * block-linear 32-bit 0x22004/0xa2022004, big-page block-linear 0x8022004/0xaa022004. Nothing else. */
static inline int gl_texture_attr(uint32_t attr){
    switch(attr){
    case 0x20001u: case 0xa2020001u: case 0x20002u: case 0xa2020002u: case 0x20004u: case 0xa2020004u:
    case 0x22004u: case 0xa2022004u: case 0x8022004u: case 0xaa022004u: return 1;
    default: return 0;
    }
}
static inline int gl_app_profile(const struct nvg_heap_alloc *a){
    if(a->owner!=0x474c0000u||!a->memory||a->range_begin||(a->range_end&&a->range_end!=UINT64_MAX)||!a->size||
       a->size>NVG_WORKER_HEAP_MAX-65536||a->width||a->height)return 0;
    return a->flags==0xc00du&&a->attr2==4&&!a->alignment&&
           ((a->type==2&&gl_texture_attr(a->attr))||(a->type==1&&a->attr==0xa2004u));
}
/* NVIDIA's GL compatibility profile with textures (legacy GL 2.1 app like Chess, K1 12-dic 23:58): besides the TEXTURE
 * 0xa2022004 above, the VA it reserves for them, memory 0 (RM names it), flags 0xa0000, no alignment, type 0, owner
 * the root, range exactly 0x4000000..0xdfffffffff, whole 64 KiB pages, and only these two attr words:
 *   attr 0x11821004 attr2 0x100006 (2 MiB observed, huge-page form: whole 2 MiB);
 *   attr 0x11021004 attr2 6 (0x10000..0x160000 observed);
 * and, from the format sweep, the 8/16/32-bit pitch forms 0x1182000N/0x100005 (whole 2 MiB) and 0x1102000N/5, and
 * 0x9821004/0x100006 (whole 2 MiB) for 2048x2048. The sysmem retries seen only after a refusal are not admitted. */
static inline int gl_tex_va_profile(const struct nvg_heap_alloc *a){
    if(a->memory||a->type||a->flags!=0xa0000u||a->alignment||a->range_begin!=0x4000000u||
       a->range_end!=UINT64_C(0xdfffffffff)||!a->size||(a->size&65535u)||a->size>NVG_WORKER_HEAP_MAX-65536||
       a->width||a->height)return 0;
    const int huge=!(a->size&0x1fffffu);
    switch(a->attr){
    /* block-linear 32-bit (RGB/RGBA up to 1024) */
    case 0x11821004u: return a->attr2==0x100006u&&huge;
    case 0x11021004u: return a->attr2==6;
    /* pitch-linear 8, 16 and 32-bit (L/A/I, LA, RGB 2x2: the format sweep, 13-dic) */
    case 0x11820001u: case 0x11820002u: case 0x11820004u: return a->attr2==0x100005u&&huge;
    case 0x11020001u: case 0x11020002u: case 0x11020004u: return a->attr2==5;
    /* noncontiguous big-page block-linear (RGB/RGBA 2048, 0x1600000 observed) */
    case 0x9821004u: return a->attr2==0x100006u&&huge;
    default: return 0;
    }
}
/* Exact allocation combinations present in the successful Linux reference.
 * A provided handle is a name in the owned RM client, not a physical address.
 * Range flags apply only to virtual allocations in an explicitly owned VA. */
/* Full-range sentinel means no selected physical interval. Accept the
 * reviewed allocation families, not a hardcoded sequence of handles/sizes.
 * RM retains allocation and cache policy; the registry checks ownership. */
static inline int icd_heap_profile(const struct nvg_heap_alloc *a){
    if(a->owner!=0x474c0000u||!a->memory||a->range_begin||
       (a->range_end&&a->range_end!=UINT64_MAX)||!a->size||a->size>NVG_WORKER_HEAP_MAX-65536)return 0;
    /* Exact attribute combinations from the Mac and Linux reference,
     * size/handle are variable, allocation is performed by RM. */
    if(a->flags==0x400du&&!a->alignment)
        /* Stage 142 device creation also uses the 0xa2 family with attr2 4
         * (1 MiB and 16 KiB observed), as the 0x42/0x22 families already do. */
        /* Stage 145: the same sysmem write-back family with PHYSICALITY_NONCONTIGUOUS (0xaa...), which the ICD
         * asks for large host-visible buffers (16 MiB observed); RM decides the pages. */
        /* 13th K1 (2026-12-05, nvgmetal_sync): the cached sysmem family (COHERENCY_CACHED, 0x22...) with
         * PHYSICALITY_NONCONTIGUOUS too (0x2a...), which the ICD asks for HOST_CACHED host-visible memory
         * (NVGMetal's Shared pool, 16 MiB observed); RM decides the pages, as for 0xaa. */
        return ((a->attr==0xa2000000u||a->attr==0xa2800000u||a->attr==0xaa000000u||a->attr==0xaa800000u)&&(a->attr2==4||a->attr2==8))||
               ((a->attr==0x42000000u||a->attr==0x42800000u||a->attr==0x22800000u||a->attr==0x22000000u||
                 a->attr==0x2a000000u||a->attr==0x2a800000u)&&
                (a->attr2==4||a->attr2==8))||
               (a->attr==0x800000u&&a->attr2==4)||
               /* Stage 144: CPU-mappable VIDMEM with default page size
                * (attr 0: VIDMEM, UNCACHED, default physicality), tried by
                * the ICD for its descriptor/constant upload pool before it
                * falls back to sysmem. RM/BAR1 decide mappability. */
               (!a->attr&&a->attr2==4);
    if(a->flags==0x1400du&&!a->alignment)
        return (!a->attr&&a->attr2==4)||(a->attr==0x42000000u&&a->attr2==8);
    /* and PHYSICALITY_NONCONTIGUOUS (attr 0x8000000): libcuda's 17 MiB module/stack pool (2026-12-04), RM picks pages */
    if(a->flags==0xc00du&&!a->alignment&&a->attr2==4)
        return !a->attr||a->attr==0x800000u||a->attr==0x8000000u;
    /* libcuda's interop context (export table be80[7] -> 0x2e8a40, 2026-12-04): the same default VIDMEM, PERSISTENT_VIDMEM
     * and MAP_NOT_REQUIRED together (the union of the two families above), retried 2 MiB, 1 MiB, 480 KiB; RM places it. */
    if(a->flags==0x1c00du&&!a->alignment&&!a->attr&&a->attr2==4)return 1;
    /* Map-not-required provided-name family with forced 64 KiB alignment. */
    /* Stage 145: and its PHYSICALITY_NONCONTIGUOUS form (0xaa...), the ICD's system-memory retry for a large image
     * (17 MiB RGBA16F 1080p observed). */
    if(a->flags==0xc10du&&(a->attr==0xa2000000u||a->attr==0xaa000000u)&&a->attr2==4&&a->alignment==65536)
        return !(a->size&65535u);
    if(a->flags==0x1c10du&&a->attr==0x1000000u&&a->attr2==4&&a->alignment==65536)
        return !(a->size&65535u);
    /* K1 24H241 (2026-12-11 21:41, WindowServer, with VK_EXT_pageable_device_local_memory and VK_EXT_memory_priority on):
     * the driver's own pager asks for its device-local memory as flags 0xc10d, attr 0xa3000000 = PAGE_SIZE_BIG |
     * LOCATION_PCI | COHERENCY_WRITE_BACK (nvos.h 620.70.06: the RM places the pages and moves them between VIDMEM and
     * sysmem by itself), attr2 4 (GPU_CACHEABLE_YES), 64 KiB aligned (0x870000 observed). 0xab000000 is the same with
     * PHYSICALITY_NONCONTIGUOUS, as the 0xa2/0xaa pair already is for large allocations (not yet seen). Refusing it left
     * the driver with a null object. Enabled only behind NVG_PAGEABLE=1 until a K1 has run it. */
    if(a->flags==0xc10du&&(a->attr==0xa3000000u||a->attr==0xab000000u)&&a->attr2==4&&a->alignment==65536)
        return !(a->size&65535u);
    /* Stage 144: device-local VkDeviceMemory (memory type 0). Same
     * provided-name, map-not-required flags; NVOS32 attr PAGE_SIZE=BIG,
     * LOCATION=VIDMEM, COHERENCY=UNCACHED and COMPR=NONE or ANY (RM decides
     * whether compression tags are actually attached); attr2 GPU_CACHEABLE. */
    if(a->flags==0xc10du&&(a->attr==0x1000000u||a->attr==0x1002000u)&&a->attr2==4&&a->alignment==65536)
        return !(a->size&65535u);
    /* GL1b (Zink probe, K1 12-12): the same without MAP_NOT_REQUIRED (flags 0x410d, attr 0x1000000, 2 MiB observed): VIDMEM
     * the CPU maps, behind the DEVICE_LOCAL|HOST_VISIBLE memory type Zink puts its upload slabs in. RM/BAR1 decide. */
    if(a->flags==0x410du&&a->attr==0x1000000u&&a->attr2==4&&a->alignment==65536)
        return !(a->size&65535u);
    /* Stage 145: the same with PHYSICALITY_NONCONTIGUOUS (attr bits 28:27 = 1), which the ICD asks for large
     * device-local images and buffers (>= 16 MiB observed); RM chooses the pages. */
    if(a->flags==0xc10du&&(a->attr==0x9000000u||a->attr==0x9002000u)&&a->attr2==4&&a->alignment==65536)
        return !(a->size&65535u);
    return 0;
}
/* Field-decoded NVOS32 attr (nvos.h 620.70.06) for typed image VA
 * reservations: TEXTURE (color) or DEPTH, block-linear, 64 KiB pages in
 * VIDMEM, default physicality/coherency, compression NONE or ANY, no
 * ZCULL, snoop, coverage or reserved-heap bits. Z type and ZS packing are
 * only meaningful (and only accepted) for DEPTH. Observed: TEXTURE
 * 0x1022004 (RGBA8), DEPTH 0x1160004 (D32 float, ZS_PACKING Z32); sparse
 * residency images (sparse probe, 2026-12-04): TEXTURE 0x1020004 and
 * 0x902000{4,5,6} (DEPTH_32/64/128 bytes per texel or block), and
 * 0x9020034 for a 4-sample color image.
 * AA_SAMPLES (7:4): TEXTURE and DEPTH may take the plain 2, 4, 4_ROTATED
 * and 8 sample counts (Vulkan sparseResidency2/4/8Samples; multisample
 * depth attachments, DEPTH 0x1160014 for 2 samples).
 * The 6- and 16-sample and the VIRTUAL coverage modes are refused. */
static inline int typed_sparse_attr(uint32_t type,uint32_t attr){
    uint32_t aa=(attr>>4)&15u,compr=(attr>>12)&3u,format=(attr>>16)&3u,ztype=(attr>>18)&1u,zs=(attr>>19)&7u;
    if(type!=1&&type!=2)return 0;
    if(attr&((1u<<3)|(3u<<8)|(3u<<10)|(1u<<14)|(1u<<22)))return 0;
    /* 14th K1 (2026-12-05, nvgmetal_caps msaa-2/4/8): DEPTH takes the same sample counts, for a multisample
     * depth attachment (Depth32Float 2DMultisample Private: 0x1160014 for 2 samples, refused here before, so
     * vkBindImageMemory failed with -2 and the pass had no depth target). RM sizes and places it. */
    if(aa&&aa!=1&&aa!=2&&aa!=3&&aa!=5)return 0;
    if((compr!=0&&compr!=2)||format!=2)return 0;
    if(type==2&&(ztype||zs))return 0;
    /* physicality DEFAULT or (Stage 145, images of 16 MiB and more: 0x9022004 observed) NONCONTIGUOUS */
    uint32_t page=(attr>>23)&3u,location=(attr>>25)&3u,phys=(attr>>27)&3u,coherency=(attr>>29)&7u;
    if(phys>1)return 0;
    /* VIDMEM: 64 KiB pages, uncached */
    if(location==0)return page==2&&!coherency;
    /* K1 24H241 (2026-12-10, WindowServer's 8.4 MiB copy-route image, 27 refusals then SIGABRT in SkyLight): the ICD
     * places a single-sample color image in system memory (LOCATION_PCI, COHERENCY_WRITE_BACK, default page size,
     * uncompressed: 0xa2020004) and reserves its VA with the same attr. A VA reservation only; RM checks it, and the
     * pages come from the sysmem families icd_heap_profile already accepts. Cached and write-combined coherency too. */
    if(location==1)return type==2&&!aa&&!compr&&page!=3&&(coherency==1||coherency==2||coherency==5);
    return 0;
}
/* libcuda at cuDevicePrimaryCtxRetain (k1cuctx3, 2026-12-04), as NV01_MEMORY_LOCAL_USER by RM_ALLOC64: 2 MiB of VIDMEM
 * owned by its own client, flags IGNORE_BANK_PLACEMENT|ALIGNMENT_FORCE|MEMORY_HANDLE_PROVIDED|MAP_NOT_REQUIRED|
 * PERSISTENT_VIDMEM (0x1c101), attr PHYSICALITY_ALLOW_NONCONTIGUOUS with default page size, VIDMEM, no compression
 * (0x18000000), attr2 default, forced 2 MiB alignment. Whole 2 MiB units only; the owner is checked against the root
 * in alloc_extra_heap; RM places it and it is never mapped here (MAP_NOT_REQUIRED). */
static inline int cuda_vidmem_profile(const struct nvg_heap_alloc *a){
    return a->flags==0x1c101u&&a->attr==0x18000000u&&!a->attr2&&a->alignment==0x200000u&&a->memory&&
           a->size&&!(a->size&0x1fffffu)&&a->size<=NVG_WORKER_HEAP_MAX-65536&&!a->range_begin&&!a->range_end;
}
/* libcuda right after its UVM 0x49/0x21 (k1cuctx9, 2026-12-04), as NV01_MEMORY_SYSTEM by RM_ALLOC64: 41 MiB of system
 * memory owned by its own client, flags IGNORE_BANK_PLACEMENT|MEMORY_HANDLE_PROVIDED|MAP_NOT_REQUIRED (0xc001), attr
 * COHERENCY_WRITE_COMBINE|PHYSICALITY_ALLOW_NONCONTIGUOUS|LOCATION_PCI with default page size (0x5a000000), attr2
 * default, no alignment asked. Whole 4 KiB pages; the owner is checked against the root in alloc_extra_heap; RM places
 * it and it is never mapped here (MAP_NOT_REQUIRED). */
static inline int cuda_sysmem_profile(const struct nvg_heap_alloc *a){
    return a->flags==0xc001u&&a->attr==0x5a000000u&&!a->attr2&&!a->alignment&&a->memory&&
           a->size&&!(a->size&4095u)&&a->size<=NVG_WORKER_HEAP_MAX-65536&&!a->range_begin&&!a->range_end;
}
/* libcuda next (k1cuctx12), class 0x3e again: a NOTIFIER (type 13) page of system memory whose owner is the Device,
 * flags 0xc001 as above, attr COHERENCY_CACHED|PHYSICALITY_ALLOW_NONCONTIGUOUS|LOCATION_PCI (0x3a000000), attr2
 * default, no alignment; 4 KiB observed, whole 4 KiB pages up to 64 KiB here. The owner is checked against the root's
 * Device in alloc_extra_heap and RM gets the Device's native handle as owner. */
static inline int cuda_notifier_profile(const struct nvg_heap_alloc *a){
    return a->type==13&&a->flags==0xc001u&&a->attr==0x3a000000u&&!a->attr2&&!a->alignment&&a->memory&&
           a->size&&!(a->size&4095u)&&a->size<=65536&&!a->range_begin&&!a->range_end;
}
/* NVIDIA's GL (GL-E2, glImportMemoryFdEXT of a 64x64 IOSurface): the VA it reserves for the imported memory.
 * attr 0x1022004 = its images' 0x22004 (gl_image_profile) with PAGE_SIZE_BIG, the 64 KiB page RM reports for that
 * memory (GET_MEM_PAGE_SIZE); attr2 4, RM picks the handle; 16 KiB (the surface's bytes) observed. */
static inline int gl_import_va_profile(const struct nvg_heap_alloc *a){
    return !a->memory&&a->flags==0xa0000u&&!a->alignment&&a->attr==0x1022004u&&a->attr2==4&&!a->type&&
           a->size&&!(a->size&4095u)&&a->size<=NVG_WORKER_HEAP_MAX-65536;
}
/* GL-E2, the sparse VA NVIDIA's GL reserves to bind imported memory to an object of its own, 64 KiB observed for a
 * 64x64 surface. A VA reservation only (SPARSE|VIRTUAL), attr2 4, type 0, 64 KiB aligned, owner 0x474c0000:
 *  - glTexStorageMem2DEXT: flags 0x408c100, attr 0x1022004, no range;
 *  - glBufferStorageMemEXT: flags 0x40ac10d (Vulkan's sparse reservation below), attr 0x1002000, range
 *    0x4000000..0xdfffffffff. */
static inline int gl_sparse_va_profile(const struct nvg_heap_alloc *a){
    const int texture=a->flags==0x408c100u&&a->attr==0x1022004u&&!a->range_begin&&!a->range_end;
    const int buffer=a->flags==0x40ac10du&&a->attr==0x1002000u&&a->range_begin==0x4000000u&&a->range_end==UINT64_C(0xdfffffffff);
    return (texture||buffer)&&a->attr2==4&&!a->type&&a->alignment==65536&&a->owner==0x474c0000u&&a->memory&&
           a->size&&!(a->size&65535u)&&a->size<=NVG_WORKER_SPARSE_VA_MAX;
}
static inline int heap_extra_profile(const struct nvg_heap_alloc *a){
    if(icd_heap_profile(a)||gl_image_profile(a)||gl_depth_profile(a)||gl_app_profile(a))return 1;
    if(cuda_vidmem_profile(a)||cuda_sysmem_profile(a)||cuda_notifier_profile(a))return 1;
    if(gl_sparse_va_profile(a))return 3;
    /* Sparse GPU VA reservation with a client-provided name: NVOS32 flags
     * SPARSE|VIRTUAL|USE_BEGIN_END|MAP_NOT_REQUIRED|MEMORY_HANDLE_PROVIDED|
     * ALIGNMENT_FORCE|FORCE_ALIGN_HOST_PAGE|GROWS_DOWN|IGNORE_BANK, 64 KiB
     * aligned. It backs no memory, so its bound is separate from the heap. */
    if(a->flags==0x40ac10du&&a->owner==0x474c0000u&&a->memory&&(a->attr==0x9000000u||a->attr==0x1000000u)&&a->attr2==4&&
       a->alignment==65536&&a->size&&!(a->size&65535u)&&a->size<=NVG_WORKER_SPARSE_VA_MAX&&!a->type)return 3;
    /* Stage 144: the same sparse reservation for compressible device-local
     * memory, NVOS32_TYPE_TEXTURE (2) with attr DEPTH_32|COMPR_ANY|
     * FORMAT_BLOCK_LINEAR|PAGE_SIZE_BIG. Still a VA reservation only. */
    if(a->flags==0x40ac10du&&a->owner==0x474c0000u&&a->memory&&typed_sparse_attr(a->type,a->attr)&&a->attr2==4&&
       a->alignment==65536&&a->size&&!(a->size&65535u)&&a->size<=NVG_WORKER_SPARSE_VA_MAX)return 4;
    if(a->memory||!a->size||a->size>NVG_WORKER_HEAP_MAX-65536)return 0;
    /* The supplied range is validated against the owned VASPACE below. */
    if(a->flags==0xa0000u&&!a->alignment&&!(a->size&4095u)){
        if(a->attr2==9&&(a->attr==0xaa800000u||a->attr==0x4a800000u||a->attr==0x2a800000u))return 2;
        /* Stage 145: the VA of an imported host pointer (ALLOC_OS_DESCRIPTOR, system memory): attr PAGE_SIZE_4KB|
         * LOCATION_PCI|NONCONTIGUOUS|WRITE_BACK, attr2 GPU_CACHEABLE_YES, whole 4 KiB pages (1080p BGRA8: 0x7e9000). */
        /* 14th K1 (2026-12-05, nvgmetal_args nocopy): the same VA for a host pointer imported into HOST_CACHED memory
         * (newBufferWithBytesNoCopy, Shared): COHERENCY_CACHED instead of WRITE_BACK (0x2a800000, the cached family the
         * Shared pool already uses), attr2 4, one 16 KiB page observed. A VA in the owned VASPACE only; RM maps the
         * OS descriptor's pages with the coherency it records for them. */
        if(a->attr2==4&&(a->attr==0xaa800000u||a->attr==0x2a800000u))return 2;
        if(gl_import_va_profile(a)||gl_tex_va_profile(a))return 2;
        /* Stage 144: VA for the 2 MiB VIDMEM pool with huge pages: attr
         * PAGE_SIZE_HUGE|PHYSICALITY_CONTIGUOUS, attr2 PAGE_SIZE_HUGE_2MB|
         * GPU_CACHEABLE|PREFER_NO_ZBC, whole 2 MiB pages only. */
        if(a->attr2==0x100005u&&a->attr==0x11800000u&&!(a->size&0x1fffffu))return 2;
        /* the same huge-page VA for NONCONTIGUOUS VIDMEM (attr 0x9800000): libcuda's 18 MiB pool (2026-12-04) */
        if(a->attr2==0x100005u&&a->attr==0x9800000u&&!(a->size&0x1fffffu))return 2;
        if(a->attr2==5&&(a->attr==0x10800000u||a->attr==0x11000000u||a->attr==0x4a800000u||a->attr==0x2a800000u||a->attr==0xaa800000u))return 2;
    }
    /* libcuda's interop context (export table be80[7], 2026-12-04) reserves the VA for its own allocations with
     * ALIGNMENT_FORCE and a small power-of-two alignment (512 and 2048 bytes observed; RM rounds to the page size anyway): the sysmem family above
     * (attr2 9, the same three attrs as without ALIGNMENT_FORCE: 1 MiB, 512 KiB and 64 KiB observed) and the 2 MiB huge-page VIDMEM pool. Range checked like the rest. */
    if(a->flags==0xa0100u&&a->alignment>=512&&a->alignment<=65536&&!(a->alignment&(a->alignment-1))&&!(a->size&4095u)){
        if(a->attr2==9&&(a->attr==0xaa800000u||a->attr==0x4a800000u||a->attr==0x2a800000u))return 2;
        if(a->attr2==0x100005u&&a->attr==0x11800000u&&!(a->size&0x1fffffu))return 2;
    }
    /* attr2 5 = ZBC PREFER_NO_ZBC|GPU_CACHEABLE; Stage 144 device-local
     * (compressible) VkDeviceMemory maps with 6 = PREFER_ZBC|GPU_CACHEABLE. */
    if(a->flags==0xa0100u&&a->attr==0x11000000u&&(a->attr2==5||(a->attr2==6&&a->alignment==65536))&&
       (a->alignment==512||a->alignment==65536)&&!(a->size&(a->alignment-1)))return 2;
    /* Stage 145 (zero-copy): the VA of exportable device-local memory (VkExportMemoryAllocateInfo, OPAQUE_FD) maps with
     * COMPR = REQUIRED (bits 13:12 = 1, nvos.h 620.70.06), the same family otherwise (0x11001000, attr2 6, 64 KiB;
     * 4 MiB observed by native/inproc/test_import_fd). RM refuses it when the physical memory carries no comptags. */
    if(a->flags==0xa0100u&&a->attr==0x11001000u&&a->attr2==6&&a->alignment==65536&&!(a->size&65535u))return 2;
    /* Stage 145 (zero-copy): the VA the ICD reserves for imported memory (VkImportMemoryFdInfoKHR, OPAQUE_FD), whose
     * physicality and compression it does not know: PAGE_SIZE_BIG, default physicality, COMPR = ANY, attr2 4
     * (GPU_CACHEABLE, default ZBC), 64 KiB aligned (4 MiB observed by native/inproc/test_import_fd). */
    if(a->flags==0xa0100u&&a->attr==0x1002000u&&a->attr2==4&&a->alignment==65536&&!(a->size&65535u))return 2;
    /* Stage 145: the VA of device-local memory RM placed noncontiguous (attr PAGE_SIZE_BIG|PHYSICALITY_NONCONTIGUOUS,
     * the 0xc10d 0x9000000/0x9002000 allocations above; 17 MiB 1080p RGBA16F observed), 64 KiB pages. COMPR_ANY
     * (0x9002000) with the default ZBC (attr2 4): 16.5 MiB, K1 24H241 17:40, WindowServer; refused it spilled. */
    if(a->flags==0xa0100u&&(a->attr==0x9000000u||a->attr==0x9002000u)&&(a->attr2==4||a->attr2==5||a->attr2==6)&&
       a->alignment==65536&&!(a->size&65535u))return 2;
    /* Stage 142 fallback VA for a 64 KiB page after a sparse carve-out. */
    if(a->flags==0xa0100u&&a->attr==0xaa800000u&&a->attr2==5&&a->alignment==65536&&!(a->size&65535u))return 2;
    return 0;
}

#endif
