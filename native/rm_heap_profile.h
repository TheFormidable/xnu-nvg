/* SPDX-License-Identifier: GPL-3.0-only */
/* The registry's admitted NVOS32 allocation profiles (what the driver may ask the RM for through the native layer),
 * kept apart from vfd.c so a host test (tests/test_heap_profile.c) runs the same predicates. Nothing here allocates: it
 * answers 0 (refuse), 1 (the ICD's heap families) or 2..4 (VA reservations). */
#ifndef NVG_RM_HEAP_PROFILE_H
#define NVG_RM_HEAP_PROFILE_H
#include <stdint.h>
#include <stddef.h>
#include "rm_root.h"

/* NVIDIA's own GL (EGL/eglcore through NVGGL), for any app: general rules by NVOS32 field (nvos.h 620.70.06), not a
 * list of observed words. Isaac 13-dic: a fix must hold for every app with the same need, not only the one that showed
 * it. Every word seen on K1 (the probes, Chess and the format sweep of 12-13 dic) is an instance of these rules
 * (tests/test_heap_profile.c keeps them all), and RM still places, sizes, compresses and refuses.
 *
 * attr: DEPTH 8..128 bits; COMPR_COVG default; AA_SAMPLES 1..16 (no virtual modes); ZCULL none/required/any; COMPR any
 * mode; never ALLOCATE_FROM_RESERVED_HEAP; FORMAT pitch/swizzled/block-linear; Z_TYPE and ZS_PACKING any; PAGE_SIZE
 * any; LOCATION VIDMEM or PCI; PHYSICALITY any; COHERENCY uncached, cached, write-combine or write-back. */
static inline int gl_attr_ok(uint32_t attr){
    const uint32_t depth=attr&7u,covg=(attr>>3)&1u,aa=(attr>>4)&15u,zcull=(attr>>10)&3u,reserved=(attr>>14)&1u,
                   format=(attr>>16)&3u,location=(attr>>25)&3u,coherency=attr>>29;
    if(attr&0x300u)return 0;                                   /* bits 9:8 are no field */
    return depth>=1&&depth<=6&&!covg&&aa<=6&&zcull<=2&&!reserved&&format<=2&&location<=1&&
           (coherency<=2||coherency==5);
}
/* attr2: ZBC default/prefer-no/prefer; GPU_CACHEABLE default/yes/no; PAGE_SIZE_HUGE default or 2 MiB; nothing else
 * (no P2P, 32-bit pointer, NUMA, scanout, ISO, protection, EGM, subheap or RM-internal bits). */
static inline int gl_attr2_ok(uint32_t attr2){
    return (attr2&~0x30000fu)==0&&(attr2&3u)<=2&&((attr2>>2)&3u)<=2&&((attr2>>20)&3u)<=1;
}
/* The memory NVIDIA's GL allocates (images, depth/stencil, textures, renderbuffers): one of its two owner tags (eglcore's
 * 0x474c0463 and 0x474c0000, the Vulkan ICD's too), a provided name, IMAGE/DEPTH/TEXTURE, MEMORY_HANDLE_PROVIDED|
 * MAP_NOT_REQUIRED (never mapped by the CPU), alone or with the ICD's placement bits 0xd; no alignment, no range
 * (0 or the full-range sentinel), the surface extent named in full or not at all, under the heap ceiling. */
static inline int gl_phys_profile(const struct nvg_heap_alloc *a){
    if((a->owner!=0x474c0463u&&a->owner!=0x474c0000u)||!a->memory||a->range_begin||
       (a->range_end&&a->range_end!=UINT64_MAX)||!a->size||a->size>NVG_WORKER_HEAP_MAX-65536||a->alignment)return 0;
    if(!!a->width!=!!a->height||a->width>32768||a->height>32768)return 0;
    return a->type<=2&&(a->flags==0xc000u||a->flags==0xc00du)&&gl_attr_ok(a->attr)&&gl_attr2_ok(a->attr2);
}
/* The VA it reserves for that memory and for memory it imports: VIRTUAL|USE_BEGIN_END-less (flags 0xa0000), RM names
 * it (memory 0), type 0, no alignment and no extent, the same attr/attr2 rules, whole 4 KiB pages (whole 2 MiB with
 * PAGE_SIZE_HUGE_2MB, which then needs PAGE_SIZE HUGE). Any range is checked against the owned VASPACE in vfd.c. */
static inline int gl_va_profile(const struct nvg_heap_alloc *a){
    if(a->memory||a->type||a->flags!=0xa0000u||a->alignment||a->width||a->height||!a->size||(a->size&4095u)||
       a->size>NVG_WORKER_HEAP_MAX-65536||!gl_attr_ok(a->attr)||!gl_attr2_ok(a->attr2))return 0;
    if((a->attr2>>20)&3u)return ((a->attr>>23)&3u)==3&&!(a->size&0x1fffffu);
    return 1;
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
               /* final2 (K1 15-dic): once the ICD's NVOS02 WC NONCONTIGUOUS sysmem page goes to RM (X4), it asks its large
                * host-visible buffers (16-96 MiB) in that family too (0x4a: WRITE_COMBINE|NONCONTIGUOUS|PCI), as 0x2a/0xaa */
               ((a->attr==0x42000000u||a->attr==0x42800000u||a->attr==0x22800000u||a->attr==0x22000000u||
                 a->attr==0x2a000000u||a->attr==0x2a800000u||a->attr==0x4a000000u||a->attr==0x4a800000u)&&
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
           a->size&&a->size<=NVG_WORKER_HEAP_MAX-65536&&!a->range_begin&&!a->range_end;
}
/* libcuda next (k1cuctx12), class 0x3e again: a NOTIFIER (type 13) page of system memory whose owner is the Device,
 * flags 0xc001 as above, attr COHERENCY_CACHED|PHYSICALITY_ALLOW_NONCONTIGUOUS|LOCATION_PCI (0x3a000000), attr2
 * default, no alignment; 4 KiB observed, whole 4 KiB pages up to 64 KiB here. The owner is checked against the root's
 * Device in alloc_extra_heap and RM gets the Device's native handle as owner. */
static inline int cuda_notifier_profile(const struct nvg_heap_alloc *a){
    return a->type==13&&a->flags==0xc001u&&a->attr==0x3a000000u&&!a->attr2&&!a->alignment&&a->memory&&
           a->size&&!(a->size&4095u)&&a->size<=65536&&!a->range_begin&&!a->range_end;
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
/* libcuda after its channels (cuc1, K1 24H241 2026-12-12, with cudaboost), class 0x3e: 2 MiB of CACHED system memory
 * owned by its own client, type 0, flags 0xc001 as cuda_sysmem_profile, attr COHERENCY_CACHED|
 * PHYSICALITY_ALLOW_NONCONTIGUOUS|LOCATION_PCI (0x3a000000, the notifier's attr) with attr2 GPU_CACHEABLE_YES (4) or, for
 * the next 2 MiB after its copy TSGs (cuc8), default (0); no
 * alignment. Any size: RM rounds it up to whole pages (cuc17: 0x5eb010 asked for the module, 0x5ec000 given, and the
 * mapping of those 0x5ec000 was refused here). The owner is checked against the root in alloc_extra_heap; RM places it,
 * and it is mappable only by libcuda's MAP_FIXED request, as the WC sysmem. */
static inline int cuda_cached_sysmem_profile(const struct nvg_heap_alloc *a){
    return !a->type&&a->flags==0xc001u&&a->attr==0x3a000000u&&(a->attr2==4||!a->attr2)&&!a->alignment&&a->memory&&
           a->size&&a->size<=NVG_WORKER_HEAP_MAX-65536&&!a->range_begin&&!a->range_end;
}
static inline int cuda_client_sysmem_profile(const struct nvg_heap_alloc *a){return cuda_sysmem_profile(a)||cuda_cached_sysmem_profile(a);}
static inline int heap_extra_profile(const struct nvg_heap_alloc *a);
#define NVG_NVOS32_FIXED_ADDRESS 0x10u   /* NVOS32_ALLOC_FLAGS_FIXED_ADDRESS_ALLOCATE (nvos.h 620.70.06) */
/* B5 (device rebuild after a GPU fault, bufferDeviceAddressCaptureReplay): the ICD asks for the VA of a replayed or
 * imported allocation at its captured address, FIXED_ADDRESS_ALLOCATE with offset = that address (K1 15-dic recover_probe:
 * flags 0xa0110, attr 0x1002000, attr2 4, 64 KiB alignment, begin 0xe000000000). Admitted when the same request without
 * the flag and the address is one of the VA profiles (kind 2); alloc_extra_heap checks the address against the range. */
static inline int heap_fixed_va_profile(const struct nvg_heap_alloc *a){
    if(!(a->flags&NVG_NVOS32_FIXED_ADDRESS)||!(a->flags&0x80000u)||!a->offset)return 0;
    struct nvg_heap_alloc b=*a;b.flags&=~NVG_NVOS32_FIXED_ADDRESS;b.offset=0;
    return heap_extra_profile(&b)==2;
}
/* R8: any other physical allocation under a handle the caller names (MEMORY_HANDLE_PROVIDED), whole, untyped or DMA, with no
 * VA, range, fixed offset or sparse residency: RM picks pages, location, coherency and page size from attr/attr2 and
 * refuses what it does not allow, as on Linux. The fixed families above stay for what they add (typed images, CUDA's
 * MAP_FIXED, the notifier owned by the Device). */
static inline int generic_phys_heap_profile(const struct nvg_heap_alloc *a){
    const uint32_t never=0x80000u|0x20000u|0x4000000u|0x10u;   /* VIRTUAL, USE_BEGIN_END, SPARSE, FIXED_ADDRESS_ALLOCATE */
    return (a->flags&0x4000u)&&!(a->flags&never)&&a->memory&&(!a->type||a->type==6u)&&   /* 6 = TYPE_DMA: NVENC's own buffers */
           a->size&&a->size<=NVG_WORKER_HEAP_MAX-65536&&
           !a->range_begin&&(!a->range_end||a->range_end==UINT64_MAX)&&!a->width&&!a->height;
}
/* R12 (No Man's Sky, final13 17-dic): any other VA reservation the driver makes for its own memory: VIRTUAL with or
 * without ALIGNMENT_FORCE (flags 0xa0000/0xa0100: no SPARSE, FIXED_ADDRESS or provided handle), RM names it, untyped
 * or an image type (DEPTH/TEXTURE, above), no extent, whole 4 KiB pages, a power-of-two alignment up to 2 MiB. attr/attr2 (page size, location, physicality,
 * coherency, ZBC, cacheability) go to RM, which refuses what it does not allow, as on Linux; the range is checked
 * against the owned VASPACE in vfd.c like every kind 2. Observed: the VA of the pager's device-local memory (attr
 * 0xab000000, attr2 5, 64 MiB, 64 KiB aligned); refused, eglcore used the null result and faulted (SIGSEGV at 0x43). */
/* G5b (Minecraft 26.4.1 over NVIDIA's Vulkan, 18-dic): the VA of an image is typed, NVOS32_TYPE_DEPTH (1) or TEXTURE (2)
 * (nvos.h 620.70.06): the depth target's VA asked VIDMEM|HUGE|NONCONTIGUOUS|COMPR_REQUIRED|Z-type (attr 0x11961004, attr2
 * 0x100006, 10 MiB), then, after its refusal, PCI|WRITE_BACK (attr 0xaa960004, attr2 5); both refused, vkCreateImage gave
 * VK_ERROR_OUT_OF_DEVICE_MEMORY. The type only tells RM which kind (Z, compressed) to pick for the VA; RM validates it
 * with attr/attr2 as on Linux. Other types stay out (no extent either: a VA has none). */
static inline int nvg_va_type_ok(uint32_t type){ return type==0||type==1||type==2; }
static inline int generic_va_profile(const struct nvg_heap_alloc *a){
    if((a->flags!=0xa0000u&&a->flags!=0xa0100u)||a->memory||!nvg_va_type_ok(a->type)||a->width||a->height||!a->size||(a->size&4095u)||
       a->size>NVG_WORKER_HEAP_MAX-65536)return 0;
    if(a->flags==0xa0000u?a->alignment!=0:(a->alignment<512||a->alignment>0x200000u||(a->alignment&(a->alignment-1))||(a->size&(a->alignment-1))))return 0;
    /* PAGE_SIZE_HUGE_2MB needs PAGE_SIZE HUGE; any whole 4 KiB pages: RM rounds the reservation up to 2 MiB pages and
     * answers the size it made (kept in alloc_extra_heap). 22-dic, NVGGL's 1080p present surface: NVIDIA's GL imports the
     * 2 MiB-backed NVGA plane (0x7e9000, granted 0x870000) and reserves its VA huge (attr 0x1822004, attr2 0x100004); the
     * refusal here made glImportMemoryFdEXT GL_OUT_OF_MEMORY and every present a CPU copy. */
    if((a->attr2>>20)&3u)return ((a->attr>>23)&3u)==3;
    if(((a->attr>>23)&3u)==2)return (!a->alignment||a->alignment>=65536)&&!(a->size&65535u);   /* PAGE_SIZE_BIG: 64 KiB pages */
    return 1;
}
static inline int heap_extra_profile(const struct nvg_heap_alloc *a){
    if(icd_heap_profile(a)||gl_phys_profile(a))return 1;
    if(cuda_vidmem_profile(a)||cuda_client_sysmem_profile(a)||cuda_notifier_profile(a))return 1;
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
    if(gl_va_profile(a))return 2;
    if(generic_phys_heap_profile(a))return 1;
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
        /* B5 (K1 15-dic recover_probe): the VA of an imported host-visible export (OPAQUE_FD of a 0x400d heap): the same
         * family with the default physicality (0xa2800000: PAGE_SIZE_4KB|LOCATION_PCI|WRITE_BACK), which the ICD cannot know */
        if(a->attr2==4&&a->attr==0xa2800000u)return 2;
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
    /* B5 (K1 16-dic rebuild_core_probe): the exportable form of the same noncontiguous device-local memory (recover mode:
     * every allocation is OPAQUE_FD exportable) maps with COMPR = REQUIRED (0x9001000), as 0x11001000 is to 0x11000000 */
    if(a->flags==0xa0100u&&(a->attr==0x9000000u||a->attr==0x9002000u||a->attr==0x9001000u)&&(a->attr2==4||a->attr2==5||a->attr2==6)&&
       a->alignment==65536&&!(a->size&65535u))return 2;
    /* Stage 142 fallback VA for a 64 KiB page after a sparse carve-out. */
    if(a->flags==0xa0100u&&a->attr==0xaa800000u&&a->attr2==5&&a->alignment==65536&&!(a->size&65535u))return 2;
    if(generic_va_profile(a))return 2;
    return 0;
}

#endif
