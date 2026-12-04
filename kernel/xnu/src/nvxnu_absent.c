/*
 * XNU layer for NVIDIA's RM (K0e): Linux memory features macOS does not have. Each answers as Linux built without
 * the feature, so the RM takes the path it has for such kernels. Linux: kernel-open/nvidia/os-interface.c, nv-dma.c,
 * nv-dmabuf.c, nv.c (behaviour observed, not copied).
 *
 * - dma-buf and DRM GEM objects (sharing buffers between drivers by fd): no such objects on macOS.
 * - NUMA-onlined GPU memory and its struct-page operations: only coherent (Grace) platforms online GPU memory.
 * - Memory-failure page offlining, IOMMU SVA (PASID), coherent device pagemaps, the fabric sysmem window.
 */
#include "os-interface.h"
#include "nv.h"
#include "nvxnu_internal.h"

/* --- dma-buf / DRM: Linux without CONFIG_DMA_SHARED_BUFFER and CONFIG_DRM ----------------------------------- */

NV_STATUS NV_API_CALL nv_dma_import_dma_buf(nv_dma_device_t *dma_dev, struct dma_buf *dma_buf, NvBool is_ro,
                                            NvU32 *size, struct sg_table **sgt, nv_dma_buf_t **import_priv)
{
    (void)dma_dev; (void)dma_buf; (void)is_ro; (void)size; (void)sgt; (void)import_priv;
    return NV_ERR_NOT_SUPPORTED;
}

NV_STATUS NV_API_CALL nv_dma_import_from_fd(nv_dma_device_t *dma_dev, NvS32 fd, NvBool is_ro, NvU32 *size,
                                            struct sg_table **sgt, nv_dma_buf_t **import_priv)
{
    (void)dma_dev; (void)fd; (void)is_ro; (void)size; (void)sgt; (void)import_priv;
    return NV_ERR_NOT_SUPPORTED;
}

void NV_API_CALL nv_dma_release_dma_buf(nv_dma_buf_t *import_priv) { (void)import_priv; }

NV_STATUS NV_API_CALL nv_dma_import_sgt(nv_dma_device_t *dma_dev, struct sg_table *sgt, struct drm_gem_object *gem)
{
    (void)dma_dev; (void)sgt; (void)gem;
    return NV_ERR_NOT_SUPPORTED;
}

void NV_API_CALL nv_dma_release_sgt(struct sg_table *sgt, struct drm_gem_object *gem) { (void)sgt; (void)gem; }

/* Only reached after one of the imports above succeeded, which cannot happen here. */
NV_STATUS NV_API_CALL nv_register_sgt(nv_state_t *nv, NvU64 *phys_addr, NvU64 page_count, NvU32 cache_type,
                                      void **priv_data, struct sg_table *import_sgt, void *import_priv,
                                      NvBool is_peer_mmio)
{
    (void)nv; (void)phys_addr; (void)page_count; (void)cache_type; (void)priv_data; (void)import_sgt;
    (void)import_priv; (void)is_peer_mmio;
    return NV_ERR_NOT_SUPPORTED;
}

void NV_API_CALL nv_unregister_sgt(nv_state_t *nv, struct sg_table **import_sgt, void **import_priv, void *priv_data)
{
    (void)nv; (void)priv_data;
    if (import_sgt) *import_sgt = NULL;
    if (import_priv) *import_priv = NULL;
}

/* --- NUMA-onlined GPU memory -------------------------------------------------------------------------------- */

/* Linux without the node allocation flags; macOS has no NUMA node made of GPU memory. */
NV_STATUS NV_API_CALL os_alloc_pages_node(NvS32 nid, NvU32 size, NvU32 flags, NvU64 *pAddress)
{
    (void)nid; (void)size; (void)flags; (void)pAddress;
    return NV_ERR_NOT_SUPPORTED;
}

/* These take an address os_alloc_pages_node returned, and it never returns one here. Should the RM ever call them,
 * they log it and touch nothing. */
NV_STATUS NV_API_CALL os_get_page(NvU64 address)
{
    (void)address;
    NVXNU_STUB_HIT("os_get_page");
    return NV_ERR_NOT_SUPPORTED;
}

NV_STATUS NV_API_CALL os_put_page(NvU64 address)
{
    (void)address;
    NVXNU_STUB_HIT("os_put_page");
    return NV_ERR_NOT_SUPPORTED;
}

NvU32 NV_API_CALL os_get_page_refcount(NvU64 address)
{
    (void)address;
    NVXNU_STUB_HIT("os_get_page_refcount");
    return 0;
}

NvU32 NV_API_CALL os_count_tail_pages(NvU64 address)
{
    (void)address;
    NVXNU_STUB_HIT("os_count_tail_pages");
    return 1;
}

/* Linux without CONFIG_MEMORY_FAILURE. */
NV_STATUS NV_API_CALL os_offline_page_at_address(NvU64 address)
{
    nv_printf(NV_DBG_ERRORS, "NVRM: memory_failure_queue() not supported by kernel. page offlining failed. "
                             "address: 0x%llx\n", address);
    return NV_ERR_NOT_SUPPORTED;
}

/* --- IOMMU SVA: Linux without CONFIG_IOMMU_SVA (and a dGPU has no ATS here) --------------------------------- */

NV_STATUS NV_API_CALL os_iommu_sva_bind(void *arg, void **handle, NvU32 *pasid)
{
    nv_state_t *nv = arg;

    if (pasid == NULL || handle == NULL)
        return NV_ERR_INVALID_ARGUMENT;
    *pasid = 0;
    *handle = NULL;
    if (nv != NULL)
        nv_printf(NV_DBG_ERRORS, "NVRM: IOMMU SVA bind failed\n");
    return NV_ERR_INVALID_STATE;
}

void NV_API_CALL os_iommu_sva_unbind(void *handle) { (void)handle; }

/* --- coherent device pagemaps: Linux without NV_MEMORY_DEVICE_COHERENT_PRESENT ----------------------------- */

void *NV_API_CALL nv_dma_get_dev_pagemap(NvU64 phys_addr) { (void)phys_addr; return NULL; }
void  NV_API_CALL nv_dma_put_dev_pagemap(void *pgmap)    { (void)pgmap; }

/* --- the fabric sysmem window: needs the GPU's CPU NUMA node, which a dGPU here does not have -------------- */

NV_STATUS NV_API_CALL nv_dma_init_sysmem_window_for_fabric_access(nv_state_t *nv, NvU64 alignment, NvU64 *dma_addr,
                                                                  NvU64 *dma_size, NvBool *dma_identity)
{
    (void)nv;
    if (dma_addr == NULL || dma_size == NULL || dma_identity == NULL || alignment == 0)
        return NV_ERR_INVALID_ARGUMENT;
    return NV_ERR_NOT_SUPPORTED;  /* as Linux when the node is not online */
}

void NV_API_CALL nv_dma_destroy_sysmem_window_for_fabric_access(nv_state_t *nv, NvU64 dma_addr, NvU64 dma_size)
{
    (void)nv; (void)dma_addr; (void)dma_size;  /* never created */
}
