/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: PCI devices (linux/pci.h). src/ukc_pci.c. A ukc pci_dev is always NVGRM's GPU (or a device NVGRM found with
 * nvxnu_kpi_pci_find): ukc_pci_dev_wrap is the join point U2 uses in nvidia_dev_get_pci_info (K-UVM §7). */
#ifndef UKC_PCI_H
#define UKC_PCI_H

#include <uapi/linux/pci_regs.h>

#define PCI_DEVFN(slot, func) ((((slot) & 0x1f) << 3) | ((func) & 0x07))
#define PCI_SLOT(devfn)       (((devfn) >> 3) & 0x1f)
#define PCI_FUNC(devfn)       ((devfn) & 0x07)
#define PCI_NUM_RESOURCES     17
#define PCI_ROM_RESOURCE      6
#define PCI_VENDOR_ID_NVIDIA  0x10de
#define PCI_ANY_ID            (~0)
#define DEVICE_COUNT_RESOURCE PCI_NUM_RESOURCES
#define IORESOURCE_IO         0x00000100
#define IORESOURCE_MEM        0x00000200
#define IORESOURCE_PREFETCH   0x00002000
#define IORESOURCE_MEM_64     0x00100000

struct resource {
    resource_size_t start;
    resource_size_t end;
    const char     *name;
    unsigned long   flags;
    struct resource *parent, *sibling, *child;
};
static inline resource_size_t resource_size(const struct resource *r) { return r->end - r->start + 1; }
extern struct resource iomem_resource;
struct pci_bus { unsigned char number; struct pci_bus *parent; struct pci_dev *self; int domain_nr; };
struct pci_dev {
    struct pci_bus   *bus;
    unsigned int      devfn;
    unsigned short    vendor;
    unsigned short    device;
    unsigned short    subsystem_vendor;
    unsigned short    subsystem_device;
    unsigned int      class;
    u8                revision;
    struct device     dev;
    u64               dma_mask;
    struct resource   resource[DEVICE_COUNT_RESOURCE];
    unsigned int      is_virtfn:1;
    unsigned int      is_physfn:1;
    struct pci_dev   *physfn;
    /* ukc */
    struct pci_bus    ukc_bus;
    void             *ukc_kpi_dev;    /* nvxnu_kpi_pci_find handle, for config space */
    atomic_t          ukc_refs;
    bool              ukc_wrapped;    /* NVGRM's GPU: owned by NVGRM, put never frees */
};
#define to_pci_dev(d) container_of(d, struct pci_dev, dev)
#define pci_resource_start(d, bar) ((d)->resource[(bar)].start)
#define pci_resource_end(d, bar)   ((d)->resource[(bar)].end)
#define pci_resource_len(d, bar)   ((d)->resource[(bar)].end ? resource_size(&(d)->resource[(bar)]) : 0)
#define pci_resource_flags(d, bar) ((d)->resource[(bar)].flags)
static inline int pci_domain_nr(struct pci_bus *b) { return b->domain_nr; }
static inline const char *pci_name(const struct pci_dev *d) { (void)d; return "nvgrm-gpu"; }
static inline void *pci_get_drvdata(struct pci_dev *d) { return dev_get_drvdata(&d->dev); }
static inline void pci_set_drvdata(struct pci_dev *d, void *p) { dev_set_drvdata(&d->dev, p); }
static inline struct pci_dev *pci_physfn(struct pci_dev *d) { return d->is_virtfn ? d->physfn : d; }
struct pci_dev *pci_get_domain_bus_and_slot(int domain, unsigned int bus, unsigned int devfn);
void pci_dev_put(struct pci_dev *d);
static inline struct pci_dev *pci_dev_get(struct pci_dev *d) { if (d) atomic_inc(&d->ukc_refs); return d; }
bool pci_device_is_present(struct pci_dev *d);
int  pci_read_config_dword(const struct pci_dev *d, int where, u32 *val);
int  pci_read_config_word(const struct pci_dev *d, int where, u16 *val);
int  pci_read_config_byte(const struct pci_dev *d, int where, u8 *val);
int  pci_write_config_dword(const struct pci_dev *d, int where, u32 val);
#define PCIBIOS_SUCCESSFUL       0x00
#define PCIBIOS_DEVICE_NOT_FOUND 0x86

/* U2 join point: a pci_dev for NVGRM's GPU, DMA through os_device (nvxnu's PCI nub). NVGRM keeps it alive. */
struct ukc_pci_info {
    unsigned int domain, bus, slot, function;
    unsigned short vendor, device, subsystem_vendor, subsystem_device;
    unsigned int class_code;
    u64 dma_mask;
    u64 bar_start[6], bar_size[6];
    unsigned long bar_flags[6];   /* pci_resource_flags as Linux keeps them; 0 means IORESOURCE_MEM */
};
struct pci_dev *ukc_pci_dev_wrap(void *os_device, const struct ukc_pci_info *info);
void ukc_pci_dev_unwrap(struct pci_dev *d);

#endif
