#ifndef NVG_RM_DMA_H
#define NVG_RM_DMA_H
#include <stdint.h>
#include <stddef.h>
#define NVG_RM_VIRTUAL_MEMORY 0x50a0u
#define NVG_MEM_VIRTUAL_FLAG 0x80000u
#define NVG_ESC_DMA_MAP 0x57u
#define NVG_ESC_DMA_UNMAP 0x58u
#define NVG_IOCTL_DMA_MAP UINT64_C(0xc0404657)
#define NVG_IOCTL_DMA_UNMAP UINT64_C(0xc0304658)
struct nvg_dma_map {uint32_t root,device,dma,memory;uint64_t offset,length;uint32_t flags,flags2,kind,pad;uint64_t dma_offset;uint32_t status,pad2;};
struct nvg_dma_unmap {uint32_t root,device,dma,memory,flags,pad;uint64_t dma_offset,size;uint32_t status,pad2;};
_Static_assert(sizeof(struct nvg_dma_map)==64&&offsetof(struct nvg_dma_map,dma_offset)==48&&offsetof(struct nvg_dma_map,status)==56,"NVOS46 ABI");
_Static_assert(sizeof(struct nvg_dma_unmap)==48&&offsetof(struct nvg_dma_unmap,dma_offset)==24&&offsetof(struct nvg_dma_unmap,status)==40,"NVOS47 ABI");
typedef int (*nvg_dma_map_fn)(void*,uintptr_t,struct nvg_dma_map*);
typedef int (*nvg_dma_unmap_fn)(void*,uintptr_t,struct nvg_dma_unmap*);
#endif
