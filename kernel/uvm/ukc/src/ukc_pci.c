// SPDX-License-Identifier: GPL-3.0-only
// ukc: PCI devices (ukc/pci.h). The GPU nvidia-uvm works with is NVGRM's: nvidia_dev_get_pci_info hands nvidia-uvm a
// pci_dev, and that pci_dev is ukc_pci_dev_wrap's, whose struct device maps DMA through NVGRM's os_device. Other
// devices (pci_get_domain_bus_and_slot) get a pci_dev for configuration space only, without DMA.
#include "ukc_internal.h"

static DEFINE_SPINLOCK(g_pci_lock);
static LIST_HEAD(g_pci_devs);
struct ukc_pci_node { struct list_head link; struct pci_dev dev; };

static struct ukc_pci_node *node_of(struct pci_dev *d) { return container_of(d, struct ukc_pci_node, dev); }

static void fill(struct pci_dev *d, unsigned int domain, unsigned int bus, unsigned int slot, unsigned int func)
{
    d->ukc_bus.number = (unsigned char)bus;
    d->ukc_bus.domain_nr = (int)domain;
    d->bus = &d->ukc_bus;
    d->devfn = PCI_DEVFN(slot, func);
    d->dev.numa_node = NUMA_NO_NODE;
    atomic_set(&d->ukc_refs, 1);
}

static void publish(struct ukc_pci_node *n)
{
    unsigned long f;
    spin_lock_irqsave(&g_pci_lock, f);
    list_add_tail(&n->link, &g_pci_devs);
    spin_unlock_irqrestore(&g_pci_lock, f);
}

static void unpublish(struct ukc_pci_node *n)
{
    unsigned long f;
    spin_lock_irqsave(&g_pci_lock, f);
    list_del_init(&n->link);
    spin_unlock_irqrestore(&g_pci_lock, f);
}

struct pci_dev *ukc_pci_dev_wrap(void *os_device, const struct ukc_pci_info *info)
{
    struct ukc_pci_node *n;
    struct pci_dev *d;
    unsigned short v, dv;
    int i;
    might_sleep();
    if (!os_device || !info) return NULL;
    n = kzalloc(sizeof(*n), GFP_KERNEL);
    if (!n) return NULL;
    d = &n->dev;
    fill(d, info->domain, info->bus, info->slot, info->function);
    d->vendor = info->vendor;
    d->device = info->device;
    d->subsystem_vendor = info->subsystem_vendor;
    d->subsystem_device = info->subsystem_device;
    d->class = info->class_code;
    d->dma_mask = info->dma_mask;
    for (i = 0; i < 6; i++) {
        if (!info->bar_size[i]) continue;
        d->resource[i].start = info->bar_start[i];
        d->resource[i].end = info->bar_start[i] + info->bar_size[i] - 1;
        d->resource[i].flags = info->bar_flags[i] ? info->bar_flags[i] : IORESOURCE_MEM;
    }
    d->dev.init_name = "nvgrm-gpu";
    d->dev.ukc_os_device = os_device;
    dma_set_mask_and_coherent(&d->dev, info->dma_mask ? info->dma_mask : DMA_BIT_MASK(32));
    /* configuration space through the KPI's PCI handle for the same function */
    d->ukc_kpi_dev = nvxnu_kpi_pci_find(info->domain, info->bus, info->slot, info->function, &v, &dv);
    if (d->ukc_kpi_dev && (v != info->vendor || dv != info->device)) d->ukc_kpi_dev = NULL;
    d->ukc_wrapped = true;
    INIT_LIST_HEAD(&n->link);
    publish(n);
    return d;
}

void ukc_pci_dev_unwrap(struct pci_dev *d)
{
    if (!d) return;
    WARN(atomic_read(&d->ukc_refs) != 1, "ukc: GPU pci_dev unwrapped with %d references\n", atomic_read(&d->ukc_refs));
    unpublish(node_of(d));
    kfree(node_of(d));
}

struct pci_dev *pci_get_domain_bus_and_slot(int domain, unsigned int bus, unsigned int devfn)
{
    struct ukc_pci_node *n, *found = NULL;
    unsigned short v = 0, dv = 0;
    void *h;
    unsigned long f;
    u32 cls = 0;
    spin_lock_irqsave(&g_pci_lock, f);
    list_for_each_entry(n, &g_pci_devs, link)
        if (n->dev.ukc_bus.domain_nr == domain && n->dev.ukc_bus.number == bus && n->dev.devfn == devfn) {
            found = n;
            pci_dev_get(&n->dev);
            break;
        }
    spin_unlock_irqrestore(&g_pci_lock, f);
    if (found) return &found->dev;
    might_sleep();
    h = nvxnu_kpi_pci_find((unsigned int)domain, bus, PCI_SLOT(devfn), PCI_FUNC(devfn), &v, &dv);
    if (!h) return NULL;
    n = kzalloc(sizeof(*n), GFP_KERNEL);
    if (!n) return NULL;
    fill(&n->dev, (unsigned int)domain, bus, PCI_SLOT(devfn), PCI_FUNC(devfn));
    n->dev.vendor = v;
    n->dev.device = dv;
    n->dev.ukc_kpi_dev = h;
    if (nvxnu_kpi_pci_cfg_read(h, PCI_CLASS_REVISION, 4, &cls) == 0) {
        n->dev.class = cls >> 8;
        n->dev.revision = (u8)cls;
    }
    INIT_LIST_HEAD(&n->link);
    return &n->dev;   /* not published: each lookup of a foreign device is its own reference-counted pci_dev */
}

void pci_dev_put(struct pci_dev *d)
{
    if (!d) return;
    if (!atomic_dec_and_test(&d->ukc_refs)) return;
    if (WARN_ON(d->ukc_wrapped)) { atomic_set(&d->ukc_refs, 1); return; }   /* NVGRM owns its GPU's pci_dev */
    kfree(node_of(d));
}

static int cfg_read(const struct pci_dev *d, int where, unsigned int size, u32 *val)
{
    if (!d->ukc_kpi_dev || where < 0 || nvxnu_kpi_pci_cfg_read(d->ukc_kpi_dev, (unsigned int)where, size, val) != 0) {
        *val = ~0u;
        return PCIBIOS_DEVICE_NOT_FOUND;
    }
    return PCIBIOS_SUCCESSFUL;
}

int pci_read_config_dword(const struct pci_dev *d, int where, u32 *val) { return cfg_read(d, where, 4, val); }
int pci_read_config_word(const struct pci_dev *d, int where, u16 *val)
{
    u32 v; int r = cfg_read(d, where, 2, &v); *val = (u16)v; return r;
}
int pci_read_config_byte(const struct pci_dev *d, int where, u8 *val)
{
    u32 v; int r = cfg_read(d, where, 1, &v); *val = (u8)v; return r;
}
int pci_write_config_dword(const struct pci_dev *d, int where, u32 val)
{
    if (!d->ukc_kpi_dev || where < 0 || nvxnu_kpi_pci_cfg_write(d->ukc_kpi_dev, (unsigned int)where, 4, val) != 0)
        return PCIBIOS_DEVICE_NOT_FOUND;
    return PCIBIOS_SUCCESSFUL;
}

bool pci_device_is_present(struct pci_dev *d)
{
    u32 v;
    return cfg_read(d, PCI_VENDOR_ID, 4, &v) == PCIBIOS_SUCCESSFUL && (v & 0xffff) != 0xffff;
}
