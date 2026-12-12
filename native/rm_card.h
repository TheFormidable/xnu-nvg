#ifndef NVG_RM_CARD_H
#define NVG_RM_CARD_H
#include <stdint.h>
#include <stddef.h>
/* Linux x86-64 layout derived from NVIDIA nv-ioctl.h 620.70.06.
 * reference-driver exposes a single adapter per matching service. */
#define NVG_ESC_CARD_INFO 200u
#define NVG_CARD_MAX 128u
#define NVG_CARD_REQUEST(n) (UINT64_C(0xc00046c8)|((uint64_t)(n)*72u<<16))
struct nvg_pci_info {
    uint32_t domain;
    uint8_t bus,slot,function,pad0;
    uint16_t vendor_id,device_id;
};
struct nvg_rm_card {
    uint8_t valid,pad0[3];
    struct nvg_pci_info pci;
    uint32_t gpu_id;
    uint16_t interrupt_line,pad1;
    uint64_t reg_address,reg_size,fb_address,fb_size;
    uint32_t minor_number;
    uint8_t dev_name[10],pad2[2];
};
_Static_assert(sizeof(struct nvg_pci_info)==12&&offsetof(struct nvg_pci_info,vendor_id)==8,"PCI ABI");
_Static_assert(sizeof(struct nvg_rm_card)==72&&offsetof(struct nvg_rm_card,pci)==4&&
               offsetof(struct nvg_rm_card,gpu_id)==16&&offsetof(struct nvg_rm_card,reg_address)==24&&
               offsetof(struct nvg_rm_card,minor_number)==56&&offsetof(struct nvg_rm_card,dev_name)==60,"card ABI");
typedef int (*nvg_card_query_fn)(void *,uintptr_t,struct nvg_rm_card *);
#endif
