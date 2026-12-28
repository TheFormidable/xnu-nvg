/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: devices, DMA mapping and scatterlists (linux/device.h, dma-mapping.h, dma-direct.h, scatterlist.h).
 * src/ukc_dma.c. A struct device that can do DMA wraps NVGRM's own device (dev->ukc_os_device, the os_device that
 * nvxnu_kpi_dma_map takes): UVM maps sysmem for the GPU with dma_map_page(&pci_dev->dev, ...), and that must be the
 * same IOMMU/DART view the RM uses. A device without it fails every mapping with DMA_MAPPING_ERROR. */
#ifndef UKC_DMA_H
#define UKC_DMA_H

struct device {
    struct device       *parent;
    const char          *init_name;
    u64                 *dma_mask;
    u64                  coherent_dma_mask;
    u64                  bus_dma_limit;
    void                *platform_data;
    void                *driver_data;
    void                *iommu;
    int                  numa_node;
    /* ukc */
    void                *ukc_os_device;   /* NVGRM's os_device for nvxnu_kpi_dma_* (NULL: no DMA) */
    u64                  ukc_dma_mask;
};
static inline void *dev_get_drvdata(const struct device *d) { return d->driver_data; }
static inline void dev_set_drvdata(struct device *d, void *p) { d->driver_data = p; }
static inline void *dev_get_platdata(const struct device *d) { return d->platform_data; }
static inline const char *dev_name(const struct device *d) { return d->init_name ? d->init_name : "nvgrm"; }
static inline struct device *get_device(struct device *d) { return d; }
static inline void put_device(struct device *d) { (void)d; }
#define dev_err(d, fmt, ...)    printk(KERN_ERR "%s: " fmt, dev_name(d), ##__VA_ARGS__)
#define dev_warn(d, fmt, ...)   printk(KERN_WARNING "%s: " fmt, dev_name(d), ##__VA_ARGS__)
#define dev_info(d, fmt, ...)   printk(KERN_INFO "%s: " fmt, dev_name(d), ##__VA_ARGS__)
#define dev_dbg(d, fmt, ...)    do { if (0) dev_info(d, fmt, ##__VA_ARGS__); } while (0)

struct dma_map_ops;
/* no Linux dma_map_ops: every ukc mapping goes through NVGRM's device (nv_is_dma_direct reads this) */
static inline const struct dma_map_ops *get_dma_ops(struct device *d) { (void)d; return NULL; }
enum dma_data_direction { DMA_BIDIRECTIONAL = 0, DMA_TO_DEVICE = 1, DMA_FROM_DEVICE = 2, DMA_NONE = 3 };
#define DMA_BIT_MASK(n)        (((n) == 64) ? ~0ULL : ((1ULL << (n)) - 1))
#define DMA_MAPPING_ERROR      (~(dma_addr_t)0)
#define DMA_ATTR_WEAK_ORDERING (1UL << 1)
#define DMA_ATTR_WRITE_COMBINE (1UL << 2)
#define DMA_ATTR_NO_KERNEL_MAPPING (1UL << 4)
#define DMA_ATTR_SKIP_CPU_SYNC (1UL << 5)
#define DMA_ATTR_NO_WARN       (1UL << 8)
dma_addr_t dma_map_page_attrs(struct device *dev, struct page *page, size_t offset, size_t size,
                              enum dma_data_direction dir, unsigned long attrs);
void dma_unmap_page_attrs(struct device *dev, dma_addr_t addr, size_t size, enum dma_data_direction dir,
                          unsigned long attrs);
#define dma_map_page(d, p, o, s, r)  dma_map_page_attrs((d), (p), (o), (s), (r), 0)
#define dma_unmap_page(d, a, s, r)   dma_unmap_page_attrs((d), (a), (s), (r), 0)
/* the CPU physical address behind a DMA address ukc mapped for dev; (phys_addr_t)-1 when ukc did not map it */
phys_addr_t dma_to_phys(struct device *dev, dma_addr_t addr);
static inline int dma_mapping_error(struct device *dev, dma_addr_t a) { (void)dev; return a == DMA_MAPPING_ERROR ? -ENOMEM : 0; }
void *dma_alloc_attrs(struct device *dev, size_t size, dma_addr_t *handle, gfp_t gfp, unsigned long attrs);
void dma_free_attrs(struct device *dev, size_t size, void *cpu, dma_addr_t handle, unsigned long attrs);
#define dma_alloc_coherent(d, s, h, g)  dma_alloc_attrs((d), (s), (h), (g), 0)
#define dma_free_coherent(d, s, c, h)   dma_free_attrs((d), (s), (c), (h), 0)
static inline int dma_set_mask(struct device *d, u64 m) { d->ukc_dma_mask = m; d->dma_mask = &d->ukc_dma_mask; return 0; }
static inline int dma_set_coherent_mask(struct device *d, u64 m) { d->coherent_dma_mask = m; return 0; }
static inline int dma_set_mask_and_coherent(struct device *d, u64 m) { dma_set_mask(d, m); return dma_set_coherent_mask(d, m); }
static inline u64 dma_get_mask(struct device *d) { return d->dma_mask ? *d->dma_mask : DMA_BIT_MASK(32); }
static inline bool dma_addressing_limited(struct device *d) { (void)d; return false; }
static inline bool dma_capable(struct device *d, dma_addr_t a, size_t s, bool is_ram) { (void)is_ram; return a + s - 1 <= dma_get_mask(d); }

/* scatterlist: an array of entries; the last has the end mark (no chaining) */
struct scatterlist {
    unsigned long   page_link;     /* struct page *, bit 1 = end */
    unsigned int    offset;
    unsigned int    length;
    dma_addr_t      dma_address;
    unsigned int    dma_length;
};
struct sg_table { struct scatterlist *sgl; unsigned int nents; unsigned int orig_nents; };
#define SG_END 0x02UL
static inline struct page *sg_page(struct scatterlist *sg) { return (struct page *)(sg->page_link & ~3UL); }
static inline void sg_assign_page(struct scatterlist *sg, struct page *p) { sg->page_link = (sg->page_link & 3UL) | (unsigned long)p; }
static inline void sg_set_page(struct scatterlist *sg, struct page *p, unsigned int len, unsigned int off)
{ sg_assign_page(sg, p); sg->offset = off; sg->length = len; }
static inline void sg_mark_end(struct scatterlist *sg) { sg->page_link |= SG_END; }
static inline void sg_unmark_end(struct scatterlist *sg) { sg->page_link &= ~SG_END; }
static inline bool sg_is_last(struct scatterlist *sg) { return (sg->page_link & SG_END) != 0; }
static inline phys_addr_t sg_phys(struct scatterlist *sg) { return page_to_phys(sg_page(sg)) + sg->offset; }
#define sg_dma_address(sg) ((sg)->dma_address)
#define sg_dma_len(sg)     ((sg)->dma_length)
struct scatterlist *sg_next(struct scatterlist *sg);
void sg_init_table(struct scatterlist *sgl, unsigned int nents);
int  sg_alloc_table(struct sg_table *t, unsigned int nents, gfp_t gfp);
void sg_free_table(struct sg_table *t);
int  sg_alloc_table_from_pages_segment(struct sg_table *t, struct page **pages, unsigned int n_pages,
                                       unsigned int offset, unsigned long size, unsigned int max_segment, gfp_t gfp);
static inline int sg_alloc_table_from_pages(struct sg_table *t, struct page **pages, unsigned int n, unsigned int off,
                                            unsigned long size, gfp_t gfp)
{ return sg_alloc_table_from_pages_segment(t, pages, n, off, size, UINT_MAX, gfp); }
#define for_each_sg(sglist, sg, nr, __i) for (__i = 0, sg = (sglist); __i < (nr); __i++, sg = sg_next(sg))
#define for_each_sgtable_sg(sgt, sg, i)  for_each_sg((sgt)->sgl, sg, (sgt)->orig_nents, i)
int  dma_map_sg_attrs(struct device *d, struct scatterlist *sg, int nents, enum dma_data_direction dir, unsigned long attrs);
void dma_unmap_sg_attrs(struct device *d, struct scatterlist *sg, int nents, enum dma_data_direction dir, unsigned long attrs);
#define dma_map_sg(d, s, n, r)   dma_map_sg_attrs((d), (s), (n), (r), 0)
#define dma_unmap_sg(d, s, n, r) dma_unmap_sg_attrs((d), (s), (n), (r), 0)
int  dma_map_sgtable(struct device *d, struct sg_table *t, enum dma_data_direction dir, unsigned long attrs);
static inline void dma_unmap_sgtable(struct device *d, struct sg_table *t, enum dma_data_direction dir, unsigned long attrs)
{ dma_unmap_sg_attrs(d, t->sgl, t->orig_nents, dir, attrs); }
void dma_sync_sg_for_cpu(struct device *d, struct scatterlist *sg, int nelems, enum dma_data_direction dir);
void dma_sync_sg_for_device(struct device *d, struct scatterlist *sg, int nelems, enum dma_data_direction dir);
static inline void dma_sync_sgtable_for_cpu(struct device *d, struct sg_table *t, enum dma_data_direction dir)
{ dma_sync_sg_for_cpu(d, t->sgl, t->orig_nents, dir); }
static inline void dma_sync_sgtable_for_device(struct device *d, struct sg_table *t, enum dma_data_direction dir)
{ dma_sync_sg_for_device(d, t->sgl, t->orig_nents, dir); }
/* DMA page iterator over a mapped table (one PAGE_SIZE step at a time) */
struct sg_dma_page_iter {
    struct scatterlist *sg;
    unsigned int        sg_pgoffset;
    unsigned int        nents;
    unsigned int        pg_advance;
};
bool __sg_page_iter_dma_next(struct sg_dma_page_iter *it);
void __sg_page_iter_start(struct sg_dma_page_iter *it, struct scatterlist *sgl, unsigned int nents, unsigned long pgoffset);
static inline dma_addr_t sg_page_iter_dma_address(struct sg_dma_page_iter *it)
{ return sg_dma_address(it->sg) + ((dma_addr_t)it->sg_pgoffset << PAGE_SHIFT); }
#define for_each_sg_dma_page(sglist, it, dma_nents, pgoffset) \
    for (__sg_page_iter_start((it), (sglist), (dma_nents), (pgoffset)); __sg_page_iter_dma_next(it);)
#define for_each_sgtable_dma_page(sgt, it, pgoffset) for_each_sg_dma_page((sgt)->sgl, it, (sgt)->nents, pgoffset)

#endif
