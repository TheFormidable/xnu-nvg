/* SPDX-License-Identifier: GPL-3.0-only
 * Host test for the RMT v1 allowlist (rmt_table.c), the NVG Binding ABI v2 and the NGI v1 header.
 * Every allowlist row is checked against the request constants and struct sizes of the ABI headers vfd and the guest
 * ABI are built from, so the table cannot drift from what xnu-nvg really accepts. No GPU, no kernel, no IOKit. */
#include "../../include/rmt_abi.h"
#include "../../include/nvg_binding_abi.h"
#include "../../include/nvg_api.h"
#include "../rm_root.h"
#include "../rm_hierarchy.h"
#include "../rm_map.h"
#include "../rm_dma.h"
#include "../rm_event.h"
#include "../rm_register.h"
#include "../rm_version.h"
#include "../rm_card.h"
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void row(uint64_t request, uint32_t escape, size_t struct_size, const char *what)
{
    const struct rmt_ioctl *e = rmt_ioctl_find(request);
    CHECK(e != NULL, "%s 0x%llx missing from the allowlist", what, (unsigned long long)request);
    if (!e) return;
    CHECK(e->escape == escape, "%s escape 0x%x, header says 0x%x", what, e->escape, escape);
    CHECK(e->escape == RMT_IOC_NR(e->request), "%s escape is not the request's nr", what);
    CHECK(RMT_IOC_TYPE(e->request) == RMT_IOC_RM_TYPE, "%s type is not 'F'", what);
    CHECK(e->size == struct_size, "%s size %u, struct is %zu", what, e->size, struct_size);
    if (!(e->kind & RMT_IOCTL_VARIABLE)) {
        CHECK(RMT_IOC_SIZE(e->request) == struct_size, "%s request encodes %u bytes, struct is %zu", what,
              RMT_IOC_SIZE(e->request), struct_size);
        CHECK(rmt_ioctl_allowed(request), "%s not allowed", what);
    }
}

int main(void)
{
    /* every row, against the headers */
    row(NVG_IOCTL_RM_FREE, NVG_ESC_RM_FREE, sizeof(struct nvg_rm_free), "RM_FREE");
    row(NVG_IOCTL_RM_CONTROL, NVG_ESC_RM_CONTROL, sizeof(struct nvg_rm_control), "RM_CONTROL");
    row(NVG_IOCTL_RM_ALLOC, NVG_ESC_RM_ALLOC, sizeof(struct nvg_rm_alloc), "RM_ALLOC");
    row(NVG_IOCTL_RM_ALLOC64, NVG_ESC_RM_ALLOC, sizeof(struct nvg_rm_alloc64), "RM_ALLOC64");
    row(NVG_IOCTL_ALLOC_MEMORY_FD, NVG_ESC_ALLOC_MEMORY_FD, sizeof(struct nvg_linux_alloc_mem), "ALLOC_MEMORY");
    row(NVG_IOCTL_DUP_OBJECT, 0x34u, sizeof(struct nvg_dup55), "DUP_OBJECT");
    row(NVG_IOCTL_RM_SHARE, 0x35u, sizeof(struct nvg_share57), "SHARE");
    row(NVG_IOCTL_HEAP32, NVG_ESC_HEAP32, sizeof(struct nvg_heap32), "VID_HEAP_CONTROL");
    row(NVG_IOCTL_MAP_MEMORY_FD, NVG_ESC_MAP, sizeof(struct nvg_linux_map_mem), "MAP_MEMORY");
    row(NVG_IOCTL_UNMAP_MEMORY, NVG_ESC_UNMAP, sizeof(struct nvg_linux_unmap_mem), "UNMAP_MEMORY");
    row(NVG_IOCTL_CONTEXT_DMA39, 0x54u, sizeof(struct nvg_context_dma39), "CONTEXT_DMA");
    row(NVG_IOCTL_DMA_MAP, NVG_ESC_DMA_MAP, sizeof(struct nvg_dma_map), "DMA_MAP");
    row(NVG_IOCTL_DMA_UNMAP, NVG_ESC_DMA_UNMAP, sizeof(struct nvg_dma_unmap), "DMA_UNMAP");
    row(NVG_IOCTL_UPDATE_MAPPING, 0x5eu, sizeof(struct nvg_linux_update_map), "UPDATE_MAPPING");
    row(NVG_IOCTL_REGISTER_FD, NVG_ESC_REGISTER_FD, sizeof(struct nvg_rm_register), "REGISTER_FD");
    row(NVG_IOCTL_ALLOC_OS_EVENT, NVG_ESC_ALLOC_OS_EVENT, sizeof(struct nvg_os_event), "ALLOC_OS_EVENT");
    row(NVG_IOCTL_FREE_OS_EVENT, NVG_ESC_FREE_OS_EVENT, sizeof(struct nvg_os_event), "FREE_OS_EVENT");
    row(NVG_IOCTL_CHECK_VERSION, NVG_ESC_CHECK_VERSION, sizeof(struct nvg_rm_version), "CHECK_VERSION");
    row(NVG_IOCTL_ATTACH_GPUS_FD, 0xd4u, sizeof(struct nvg_attach_fd), "ATTACH_GPUS_TO_FD");
    row(NVG_IOCTL_NUMA_INFO, 0xd7u, sizeof(struct nvg_numa_info), "NUMA_INFO");
    row(UINT64_C(0xc00046c8) | ((uint64_t)sizeof(struct nvg_rm_card) << 16), NVG_ESC_CARD_INFO,
        sizeof(struct nvg_rm_card), "CARD_INFO");

    /* the table holds exactly those rows, without duplicates */
    CHECK(rmt_ioctl_count == 21, "allowlist has %zu rows, expected 21", rmt_ioctl_count);
    for (size_t i = 0; i < rmt_ioctl_count; i++)
        for (size_t j = i + 1; j < rmt_ioctl_count; j++)
            CHECK(rmt_ioctls[i].request != rmt_ioctls[j].request, "duplicate row %s", rmt_ioctls[i].name);

    /* refusals: wrong size, wrong type, wrong direction, unknown escape, too many cards */
    CHECK(!rmt_ioctl_allowed(NVG_IOCTL_RM_CONTROL ^ (UINT64_C(0x8) << 16)), "RM_CONTROL with a wrong size allowed");
    CHECK(!rmt_ioctl_allowed((NVG_IOCTL_RM_CONTROL & ~UINT64_C(0xff00)) | 0x4100u), "wrong ioctl type allowed");
    CHECK(!rmt_ioctl_allowed(NVG_IOCTL_RM_CONTROL & ~UINT64_C(0xc0000000)), "direction none allowed");
    CHECK(!rmt_ioctl_allowed(UINT64_C(0xc0204699)), "unknown escape 0x99 allowed");
    CHECK(!rmt_ioctl_allowed(UINT64_C(0)), "request 0 allowed");
    uint64_t cards = UINT64_C(0xc00046c8);
    CHECK(rmt_ioctl_allowed(cards | ((uint64_t)(4 * sizeof(struct nvg_rm_card)) << 16)), "4 cards refused");
    CHECK(!rmt_ioctl_allowed(cards | ((uint64_t)(sizeof(struct nvg_rm_card) + 1) << 16)), "ragged card size allowed");
    CHECK(!rmt_ioctl_allowed(cards), "0 cards allowed");
    CHECK(NVG_CARD_MAX * sizeof(struct nvg_rm_card) <= 0x3fffu, "NVG_CARD_MAX does not fit the size field");
    CHECK(rmt_ioctl_allowed(cards | ((uint64_t)(NVG_CARD_MAX * sizeof(struct nvg_rm_card)) << 16)), "NVG_CARD_MAX refused");

    /* binding ABI v2: bands do not overlap and stay below the address table */
    CHECK(nvg_binding_band_ok(NVG_BIND_BUFFER_FIRST, NVG_BIND_BUFFER_COUNT, NVG_BIND_TEXTURE_FIRST), "buffers overlap textures");
    CHECK(nvg_binding_band_ok(NVG_BIND_TEXTURE_FIRST, NVG_BIND_TEXTURE_COUNT, NVG_BIND_SAMPLER_FIRST), "textures overlap samplers");
    CHECK(nvg_binding_band_ok(NVG_BIND_SAMPLER_FIRST, NVG_BIND_SAMPLER_COUNT, NVG_BIND_STORAGE_FIRST), "samplers overlap storage");
    CHECK(nvg_binding_band_ok(NVG_BIND_STORAGE_FIRST, NVG_BIND_STORAGE_COUNT, NVG_BIND_ADDRESS_TABLE), "storage overlaps the table");
    CHECK(NVG_ADDRESS_TABLE_ENTRIES < NVG_BIND_BUFFER_COUNT, "address table larger than the buffer band");
    CHECK(NVG_PUSH_CONSTANT_BYTES % 4 == 0, "push constants not word sized");

    /* NGI v1: every struct starts with its header, and the versions are what the docs say */
    CHECK(offsetof(nvg_runtime_open_info, h) == 0 && offsetof(nvg_caps, h) == 0 && offsetof(nvg_shader_blob, h) == 0 &&
          offsetof(nvg_health, h) == 0 && offsetof(nvg_telemetry, h) == 0, "NGI struct without leading header");
    CHECK(NVG_API_VERSION == 0x10000u, "NGI version");
    CHECK(NVG_BINDING_ABI_VERSION == 0x20000u, "binding ABI version");
    CHECK(sizeof(((nvg_shader_blob *)0)->identity) == 32, "shader identity is not SHA-256 sized");

    printf("RMT_TABLE %s rows=%zu failures=%d\n", failures ? "FAIL" : "PASS", rmt_ioctl_count, failures);
    return failures ? 1 : 0;
}
