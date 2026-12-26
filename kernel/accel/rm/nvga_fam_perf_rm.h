/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md §12), written from the clean-room specification (spec 09 §2),
 * NVIDIA's public open-gpu-kernel-modules 620.70.06 control headers and NVGA's own code only.
 *
 * PerformanceStatistics (spec 09 §2): the RM reads. NVGA's telemetry has its own kernel RM client, device and subdevice
 * on the accelerator's GPU (nvga_rm_open, the open NVGA's surfaces use), so that its controls, which may wait for the
 * GSP firmware, never run under the family's lock and never share a stack with the client NVGA's surfaces use under
 * it. The kext (kext/nvga_fam_perf.cpp) opens it only once NVGA's own client is open (the GPU is then open already:
 * this client never powers it up), and closes it first in stop().
 *
 * Three controls on the subdevice, all public in 620.70.06 and served on a GSP GPU such as Blackwell (GB207):
 *   NV2080_CTRL_CMD_THERMAL_SYSTEM_EXECUTE_V2 (0x20800513): kernel RM; the instructions it does not have cached go to
 *     the GSP (..._EXECUTE_V2_PHYSICAL);
 *   NV2080_CTRL_CMD_PERF_GET_GPUMON_PERFMON_UTIL_SAMPLES_V2 (0x20802096): kernel RM forwards it to the GSP
 *     (subdeviceCtrlCmdPerfGetGpumonPerfmonUtilSamplesV2_KERNEL), which fills the ring of 72 samples;
 *   NV2080_CTRL_CMD_FB_GET_INFO_V2 (0x20801303): kernel RM, from its own heap/PMA accounting.
 * Their answers are copied, unchecked, into the plain structures of kext/nvga_fam_perf_core.h; the checks are there.
 * Plain C; no Apple header; NVIDIA's headers only in the .c.
 */
#ifndef NVGA_FAM_PERF_RM_H
#define NVGA_FAM_PERF_RM_H
#include <stdint.h>
#include "nvga_rm.h"
#include "nvga_fam_perf_core.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The largest parameters sent (NV2080_CTRL_PERF_GET_GPUMON_PERFMON_UTIL_SAMPLES_V2_PARAMS, 55 888 bytes in 620.70.06;
 * static assertion in the .c), kept here rather than on a kernel stack. */
#define NVGA_PERF_RM_SCRATCH_WORDS 7168u   /* 57 344 bytes */

struct nvga_perf_rm {
    struct nvga_rm rm;                 /* the telemetry's own RM client                                    */
    uint32_t open;                     /* 1 after nvga_perf_rm_open succeeded                              */
    uint32_t open_status;              /* nvga_rm_open's last status                                       */
    uint32_t sensor_known, sensor;     /* the GPU's thermal sensor (nvga_perf_pick_sensor)                 */
    uint32_t pick_why;                 /* the last discovery's verdict                                     */
    uint32_t pick_logged;              /* that verdict + 1 once logged (0: nothing logged)                 */
    uint32_t discoveries;
    struct nvga_perf_therm_info info;  /* the last discovery's raw answer                                  */
    struct nvga_perf_therm_read temp;  /* raw answers of the last reads                                    */
    struct nvga_perf_util_raw util;
    struct nvga_perf_fb_raw fb;
    uint64_t scratch[NVGA_PERF_RM_SCRATCH_WORDS];
};

/* Open the telemetry's client on the GPU at that PCI function. 0 or the RM's status (nothing left open). */
uint32_t nvga_perf_rm_open(struct nvga_perf_rm *p, const struct nvg_rm_ptrs *ptrs, uint32_t bus, uint32_t slot,
                           uint32_t function, const struct nvga_rm_sys *sys);
void     nvga_perf_rm_close(struct nvga_perf_rm *p);

/* Temperature: discovers the GPU's sensor first if it is not known (one EXECUTE_V2 of 18 instructions with
 * IGNORE_FAIL), then reads it (one GET_STATUS_SENSOR_READING). NVGA_PERF_OK when the reading was asked (p->temp holds
 * the answer, for nvga_perf_take_temp with p->sensor), or the discovery's verdict (nothing read). A reading the RM did
 * not run, or ran for another sensor, makes the next call discover again. */
uint32_t nvga_perf_rm_read_temp(struct nvga_perf_rm *p);
/* Utilization: the GPUMON ring, into p->util (for nvga_perf_take_util). */
void     nvga_perf_rm_read_util(struct nvga_perf_rm *p);
/* VRAM: TOTAL_RAM_SIZE, HEAP_SIZE and HEAP_FREE, into p->fb (for nvga_perf_take_fb). */
void     nvga_perf_rm_read_fb(struct nvga_perf_rm *p);

#ifdef __cplusplus
}
#endif
#endif
