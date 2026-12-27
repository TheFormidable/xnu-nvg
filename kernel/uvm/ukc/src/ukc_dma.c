// SPDX-License-Identifier: GPL-3.0-only
// ukc: DMA mapping (ukc/dma.h) through NVGRM's own device.
//
// A struct device maps only when it wraps NVGRM's os_device (ukc_pci_dev_wrap sets dev->ukc_os_device): every mapping
// goes through nvxnu_kpi_dma_map on that device, the same IOMMU/DART view the RM uses for the GPU. A mapping must be
// one bus-contiguous run (Linux's dma_map_page gives one address for the whole range); when the platform's mapper
// cannot give that, the mapping fails with DMA_MAPPING_ERROR, as it does when the bus address is beyond the device's
// DMA mask. Live mappings are kept in a table: unmap needs the KPI handle, and dma_to_phys answers from it.
#include "ukc_internal.h"

struct ukc_dma_map {
    struct rb_node  node;
    struct device  *dev;
    dma_addr_t      bus;
    size_t          size;
    phys_addr_t     phys;
    void           *handle;
};

static DEFINE_RWLOCK(g_dma_lock);
static struct rb_root g_dma = RB_ROOT;
static atomic_long_t g_dma_live;

static int key_cmp(const struct device *d1, dma_addr_t b1, const struct device *d2, dma_addr_t b2)
{
    if (d1 != d2) return (unsigned long)d1 < (unsigned long)d2 ? -1 : 1;
    if (b1 != b2) return b1 < b2 ? -1 : 1;
    return 0;
}

/* the mapping of dev holding bus address a, with the lock held */
static struct ukc_dma_map *find_locked(struct device *dev, dma_addr_t a)
{
    struct rb_node *n = g_dma.rb_node;
    struct ukc_dma_map *best = NULL;
    while (n) {
        struct ukc_dma_map *m = rb_entry(n, struct ukc_dma_map, node);
        if (key_cmp(dev, a, m->dev, m->bus) < 0) n = n->rb_left;
        else { best = m; n = n->rb_right; }
    }
    if (best && best->dev == dev && a - best->bus < best->size) return best;
    return NULL;
}

static void insert(struct ukc_dma_map *m)
{
    struct rb_node **link = &g_dma.rb_node, *parent = NULL;
    unsigned long f;
    write_lock_irqsave(&g_dma_lock, f);
    while (*link) {
        struct ukc_dma_map *o = rb_entry(*link, struct ukc_dma_map, node);
        parent = *link;
        link = key_cmp(m->dev, m->bus, o->dev, o->bus) < 0 ? &(*link)->rb_left : &(*link)->rb_right;
    }
    rb_link_node(&m->node, parent, link);
    rb_insert_color(&m->node, &g_dma);
    write_unlock_irqrestore(&g_dma_lock, f);
    atomic_long_inc(&g_dma_live);
}

/* phys .. phys+size (page-aligned, physically contiguous) mapped for dev as one bus run */
static dma_addr_t map_phys(struct device *dev, phys_addr_t phys, size_t size, bool read_only)
{
    unsigned long long *pa, bus = 0;
    struct ukc_dma_map *m;
    size_t i, n = size >> PAGE_SHIFT;
    if (!dev || !dev->ukc_os_device || n == 0 || (phys & ~PAGE_MASK) ||
        (size & ~PAGE_MASK) || size - 1 > (phys_addr_t)-1 - phys || ukc_in_atomic())
        return DMA_MAPPING_ERROR;
    m = kzalloc(sizeof(*m), GFP_KERNEL);
    pa = kmalloc_array(n, sizeof(*pa), GFP_KERNEL);
    if (!m || !pa) { kfree(m); kfree(pa); return DMA_MAPPING_ERROR; }
    for (i = 0; i < n; i++) pa[i] = phys + (i << PAGE_SHIFT);
    m->handle = nvxnu_kpi_dma_map(dev->ukc_os_device, pa, n, 1, read_only, &bus);
    kfree(pa);
    if (!m->handle) { kfree(m); return DMA_MAPPING_ERROR; }
    if (bus == DMA_MAPPING_ERROR || size - 1 > (dma_addr_t)-1 - bus ||
        (dev->dma_mask && (bus > *dev->dma_mask || size - 1 > *dev->dma_mask - bus))) {
        nvxnu_kpi_dma_unmap(m->handle);
        kfree(m);
        return DMA_MAPPING_ERROR;
    }
    m->dev = dev; m->bus = bus; m->size = size; m->phys = phys;
    insert(m);
    return bus;
}

static void unmap(struct device *dev, dma_addr_t addr, size_t size, const char *who)
{
    struct ukc_dma_map *m;
    unsigned long f;
    write_lock_irqsave(&g_dma_lock, f);
    m = find_locked(dev, addr);
    if (m && m->bus == addr) rb_erase(&m->node, &g_dma);
    else m = NULL;
    write_unlock_irqrestore(&g_dma_lock, f);
    if (!m) { WARN(1, "ukc: %s(%llx): not a live mapping\n", who, (unsigned long long)addr); return; }
    WARN(m->size != PAGE_ALIGN(size), "ukc: %s(%llx): size %zu, mapped %zu\n", who, (unsigned long long)addr, size,
         m->size);
    atomic_long_dec(&g_dma_live);
    nvxnu_kpi_dma_unmap(m->handle);
    kfree(m);
}

dma_addr_t dma_map_page_attrs(struct device *dev, struct page *page, size_t offset, size_t size,
                              enum dma_data_direction dir, unsigned long attrs)
{
    phys_addr_t phys;
    dma_addr_t bus;
    size_t first, span;
    (void)attrs;
    if (!page || size == 0 || dir == DMA_NONE) return DMA_MAPPING_ERROR;
    /* the range must be physically contiguous: one page, or inside one alloc_pages allocation */
    if (!ukc_page_range_contig(page, offset, size)) {
        WARN_ONCE(1, "ukc: dma_map_page of %zu bytes across physically separate pages\n", size);
        return DMA_MAPPING_ERROR;
    }
    phys = page_to_phys(page);
    if (offset > (phys_addr_t)-1 - phys) return DMA_MAPPING_ERROR;
    phys += offset;
    first = phys & ~PAGE_MASK;
    if (size > (size_t)-1 - first || first + size > (size_t)-1 - (PAGE_SIZE - 1))
        return DMA_MAPPING_ERROR;
    span = PAGE_ALIGN(first + size);
    bus = map_phys(dev, phys - first, span, dir == DMA_TO_DEVICE);
    return bus == DMA_MAPPING_ERROR ? bus : bus + first;
}

void dma_unmap_page_attrs(struct device *dev, dma_addr_t addr, size_t size, enum dma_data_direction dir,
                          unsigned long attrs)
{
    (void)dir; (void)attrs;
    size_t first = addr & ~PAGE_MASK;
    if (!size || size > (size_t)-1 - first || first + size > (size_t)-1 - (PAGE_SIZE - 1)) {
        WARN_ONCE(1, "ukc: invalid DMA unmap span");
        return;
    }
    unmap(dev, addr & PAGE_MASK, PAGE_ALIGN(first + size), "dma_unmap_page");
}

phys_addr_t dma_to_phys(struct device *dev, dma_addr_t addr)
{
    struct ukc_dma_map *m;
    phys_addr_t p = (phys_addr_t)-1;
    unsigned long f;
    read_lock_irqsave(&g_dma_lock, f);
    m = find_locked(dev, addr);
    if (m) p = m->phys + (addr - m->bus);
    read_unlock_irqrestore(&g_dma_lock, f);
    return p;
}

/* coherent memory: on x86 PCIe snoops the CPU caches, so write-back pages mapped for the device are coherent */
void *dma_alloc_attrs(struct device *dev, size_t size, dma_addr_t *handle, gfp_t gfp, unsigned long attrs)
{
    unsigned int order;
    phys_addr_t mask = dev && dev->coherent_dma_mask ? dev->coherent_dma_mask : DMA_BIT_MASK(32);
    struct page *p;
    dma_addr_t bus;
    (void)attrs;
    if (!dev || !dev->ukc_os_device || !handle || size == 0 ||
        size > (size_t)-1 - (PAGE_SIZE - 1)) return NULL;
    *handle = DMA_MAPPING_ERROR;
    order = get_order(size);
    if (order >= sizeof(size_t) * 8 - PAGE_SHIFT) return NULL;
    p = ukc_alloc_contig(gfp | __GFP_ZERO, order, mask);
    if (!p) return NULL;
    bus = map_phys(dev, page_to_phys(p), PAGE_SIZE << order, false);
    if (bus == DMA_MAPPING_ERROR || bus > mask || size - 1 > mask - bus) {
        if (bus != DMA_MAPPING_ERROR) unmap(dev, bus, PAGE_SIZE << order, "dma_alloc_attrs");
        __free_pages(p, order);
        return NULL;
    }
    *handle = bus;
    return page_address(p);
}

void dma_free_attrs(struct device *dev, size_t size, void *cpu, dma_addr_t handle, unsigned long attrs)
{
    unsigned int order;
    struct page *p;
    (void)attrs;
    if (!cpu || !dev || !size || size > (size_t)-1 - (PAGE_SIZE - 1)) return;
    order = get_order(size);
    if (order >= sizeof(size_t) * 8 - PAGE_SHIFT) return;
    p = ukc_virt_to_page(cpu);
    if (!p || page_address(p) != cpu || dma_to_phys(dev, handle) != page_to_phys(p)) {
        WARN(1, "ukc: dma_free_attrs(%p): CPU/DMA mapping mismatch\n", cpu);
        return;
    }
    unmap(dev, handle, PAGE_SIZE << order, "dma_free_attrs");
    __free_pages(p, order);
}

long ukc_dma_live_mappings(void) { return atomic_long_read(&g_dma_live); }

void ukc_dma_exit(void)
{
    WARN(atomic_long_read(&g_dma_live) != 0, "ukc: %ld DMA mappings still live at exit\n",
         atomic_long_read(&g_dma_live));
}
