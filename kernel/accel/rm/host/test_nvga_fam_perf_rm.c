/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md §12), written from the clean-room specification (spec 09 §2),
 * NVIDIA's public open-gpu-kernel-modules 620.70.06 control headers and NVGA's own code only.
 *
 * Host test of rm/nvga_fam_perf_rm.c (PerformanceStatistics' RM reads) against a recording double of the RM ops, in
 * this test only: the kext always talks to NVGRM's real rm_kernel_rmapi_op. Checks the exact commands, sizes and
 * parameters sent (the thermal API version, opcodes and indexes, the GPUMON type and buffer size, the FB indexes), that
 * the answers are copied as they come, the sensor discovery and its retry, open and close of the telemetry's own
 * client, and the keys end to end through kext/nvga_fam_perf_core.c.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvga_fam_perf_rm.h"
#include "nvtypes.h"
#include "nvstatus.h"
#include "nvos.h"
#include "class/cl0000.h"
#include "class/cl0080.h"
#include "class/cl2080.h"
#include "ctrl/ctrl0000/ctrl0000gpu.h"
#include "ctrl/ctrl2080/ctrl2080fb.h"
#include "ctrl/ctrl2080/ctrl2080perf.h"
#include "ctrl/ctrl2080/ctrl2080thermal.h"
#include "nv-kernel-rmapi-ops.h"
#include "nv-modeset-interface.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- the double ---- */
#define KCLIENT 0xc1d00077u
#define GPU_ID  0x2d00u
#define SEC 1000000000ull
static struct {
    int stacks, opened, closed, client_freed, objects;
    uint32_t h_subdevice;
    /* every control: its command, object and size */
    uint32_t n_ctrl, last_cmd, last_obj, last_size, bad_size;
    /* thermal: what the double answers */
    uint32_t therm_status, therm_calls, n_sensors, n_targets, sensor_target[8], target_type[8];
    int32_t value;
    uint32_t read_unexecuted, read_other_sensor;
    NV2080_CTRL_THERMAL_SYSTEM_EXECUTE_V2_PARAMS last_therm;
    /* GPUMON */
    uint32_t util_status, util_calls, util_type, util_bufsize, tracker, count;
    uint64_t ts[72];
    uint32_t gr[72], fb[72], enc[72], dec[72];
    /* FB */
    uint32_t fb_status, fb_calls, fb_size, fb_index[8], kib_total, kib_heap, kib_free, fb_swap_index;
} R;

static void reset(void)
{
    memset(&R, 0, sizeof R);
    R.n_sensors = 3, R.n_targets = 2;
    R.sensor_target[0] = 1, R.sensor_target[1] = 0, R.sensor_target[2] = 0;
    R.target_type[0] = NV2080_CTRL_THERMAL_SYSTEM_TARGET_GPU, R.target_type[1] = NV2080_CTRL_THERMAL_SYSTEM_TARGET_MEMORY;
    R.value = 43;
    R.kib_total = 8u << 20, R.kib_heap = 7900000u, R.kib_free = 7400000u;
}

static int d_alloc_stack(nvidia_modeset_stack_ptr *sp) { R.stacks++; *sp = (nvidia_modeset_stack_ptr) 0x9; return 0; }
static void d_free_stack(nvidia_modeset_stack_ptr sp) { (void) sp; R.stacks--; }
static NvU32 d_enum(nv_gpu_info_t *g)
{
    memset(g, 0, sizeof *g);
    g[0].gpu_id = GPU_ID; g[0].pci_info.bus = 0x2d;
    return 1;
}
static int d_open(NvU32 id, nvidia_modeset_stack_ptr sp, NvBool r) { (void) sp; (void) r; if (id != GPU_ID) return -1; R.opened++; return 0; }
static void d_close(NvU32 id, nvidia_modeset_stack_ptr sp, NvBool r) { (void) id; (void) sp; (void) r; R.closed++; }

static void thermal(NV2080_CTRL_THERMAL_SYSTEM_EXECUTE_V2_PARAMS *t, NvU32 *status)
{
    R.therm_calls++;
    R.last_therm = *t;
    if (R.therm_status) { *status = R.therm_status; return; }
    if (t->clientAPIVersion != THERMAL_SYSTEM_API_VER || t->clientAPIRevision != THERMAL_SYSTEM_API_REV ||
        t->clientInstructionSizeOf != sizeof(NV2080_CTRL_THERMAL_SYSTEM_INSTRUCTION) ||
        t->instructionListSize > NV2080_CTRL_THERMAL_SYSTEM_INSTRUCTION_MAX_COUNT) {
        *status = NV_ERR_INVALID_PARAM_STRUCT; return;
    }
    t->successfulInstructions = 0;
    for (NvU32 i = 0; i < t->instructionListSize; i++) {
        NV2080_CTRL_THERMAL_SYSTEM_INSTRUCTION *in = &t->instructionList[i];
        NV2080_CTRL_THERMAL_SYSTEM_INSTRUCTION_OPERANDS *o = &in->operands;
        NvU32 res = NV_OK;
        switch (in->opcode) {
        case NV2080_CTRL_THERMAL_SYSTEM_GET_INFO_TARGETS_AVAILABLE_OPCODE: o->getInfoTargetsAvailable.availableTargets = R.n_targets; break;
        case NV2080_CTRL_THERMAL_SYSTEM_GET_INFO_SENSORS_AVAILABLE_OPCODE: o->getInfoSensorsAvailable.availableSensors = R.n_sensors; break;
        case NV2080_CTRL_THERMAL_SYSTEM_GET_INFO_SENSOR_TARGET_OPCODE:
            if (o->getInfoSensorTarget.sensorIndex >= R.n_sensors) res = NV_ERR_INVALID_ARGUMENT;
            else o->getInfoSensorTarget.targetIndex = R.sensor_target[o->getInfoSensorTarget.sensorIndex];
            break;
        case NV2080_CTRL_THERMAL_SYSTEM_GET_INFO_TARGET_TYPE_OPCODE:
            if (o->getInfoTargetType.targetIndex >= R.n_targets) res = NV_ERR_INVALID_ARGUMENT;
            else o->getInfoTargetType.type = R.target_type[o->getInfoTargetType.targetIndex];
            break;
        case NV2080_CTRL_THERMAL_SYSTEM_GET_STATUS_SENSOR_READING_OPCODE:
            if (R.read_unexecuted) continue;
            if (o->getStatusSensorReading.sensorIndex >= R.n_sensors) res = NV_ERR_INVALID_ARGUMENT;
            else o->getStatusSensorReading.value = R.value;
            if (R.read_other_sensor) o->getStatusSensorReading.sensorIndex++;
            break;
        default: res = NV_ERR_INVALID_ARGUMENT;
        }
        in->executed = 1;
        in->result = res;
        if (res == NV_OK) t->successfulInstructions++;
        else if (t->executeFlags != NV2080_CTRL_THERMAL_SYSTEM_EXECUTE_FLAGS_IGNORE_FAIL) { *status = res; return; }
    }
    *status = NV_OK;
}

static void gpumon(NV2080_CTRL_PERF_GET_GPUMON_PERFMON_UTIL_SAMPLES_V2_PARAMS *g, NvU32 *status)
{
    R.util_calls++;
    R.util_type = g->type;
    R.util_bufsize = g->bufSize;
    if (R.util_status) { *status = R.util_status; return; }
    if (g->bufSize != NV2080_CTRL_PERF_GPUMON_PERFMON_UTIL_BUFFER_SIZE) { *status = NV_ERR_INVALID_ARGUMENT; return; }
    g->count = R.count;
    g->tracker = R.tracker;
    for (unsigned i = 0; i < 72; i++) {
        memset(&g->samples[i], 0x5a, sizeof g->samples[i]);   /* pids, names: whatever the GSP leaves */
        g->samples[i].base.timeStamp = R.ts[i];
        g->samples[i].gr.util = R.gr[i];
        g->samples[i].fb.util = R.fb[i];
        g->samples[i].nvenc.util = R.enc[i];
        g->samples[i].nvdec.util = R.dec[i];
        g->samples[i].nvjpg.util = 9999;   /* engines NVGA does not publish */
        g->samples[i].nvofa.util = 9999;
    }
    *status = NV_OK;
}

static void fbinfo(NV2080_CTRL_FB_GET_INFO_V2_PARAMS *q, NvU32 *status)
{
    R.fb_calls++;
    R.fb_size = q->fbInfoListSize;
    if (R.fb_status) { *status = R.fb_status; return; }
    if (q->fbInfoListSize == 0 || q->fbInfoListSize > NV2080_CTRL_FB_INFO_MAX_LIST_SIZE) { *status = NV_ERR_INVALID_ARGUMENT; return; }
    for (NvU32 i = 0; i < q->fbInfoListSize && i < 8; i++) {
        R.fb_index[i] = q->fbInfoList[i].index;
        switch (q->fbInfoList[i].index) {
        case NV2080_CTRL_FB_INFO_INDEX_TOTAL_RAM_SIZE: q->fbInfoList[i].data = R.kib_total; break;
        case NV2080_CTRL_FB_INFO_INDEX_HEAP_SIZE: q->fbInfoList[i].data = R.kib_heap; break;
        case NV2080_CTRL_FB_INFO_INDEX_HEAP_FREE: q->fbInfoList[i].data = R.kib_free; break;
        default: q->fbInfoList[i].data = 0xdead;
        }
    }
    if (R.fb_swap_index) q->fbInfoList[1].index = NV2080_CTRL_FB_INFO_INDEX_RAM_SIZE;
    *status = NV_OK;
}

static void d_op(nvidia_modeset_stack_ptr sp, void *cmd)
{
    (void) sp;
    nvidia_kernel_rmapi_ops_t *o = cmd;
    switch (o->op) {
    case NV04_ALLOC: {
        NVOS64_PARAMETERS *a = &o->params.alloc;
        if (a->hClass == NV01_ROOT) { *(NvHandle *) NvP64_VALUE(a->pAllocParms) = KCLIENT; a->status = NV_OK; return; }
        if (a->hRoot != KCLIENT) { a->status = NV_ERR_INVALID_CLIENT; return; }
        if (a->hClass == NV20_SUBDEVICE_0) R.h_subdevice = a->hObjectNew;
        R.objects++; a->status = NV_OK; return;
    }
    case NV01_FREE:
        if (o->params.free.hObjectOld == KCLIENT) { R.client_freed++; R.objects = 0; }
        o->params.free.status = NV_OK; return;
    case NV04_CONTROL: {
        NVOS54_PARAMETERS *c = &o->params.control;
        void *p = NvP64_VALUE(c->params);
        R.last_cmd = c->cmd, R.last_obj = c->hObject, R.last_size = c->paramsSize;
        if (c->hClient != KCLIENT) { c->status = NV_ERR_INVALID_CLIENT; return; }
        switch (c->cmd) {
        case NV0000_CTRL_CMD_GPU_GET_ID_INFO_V2:
            ((NV0000_CTRL_GPU_GET_ID_INFO_V2_PARAMS *) p)->deviceInstance = 0; c->status = NV_OK; return;
        case NV2080_CTRL_CMD_FB_GET_SEMAPHORE_SURFACE_LAYOUT: c->status = NV_ERR_NOT_SUPPORTED; return;
        }
        R.n_ctrl++;
        if (c->hObject != R.h_subdevice || !R.h_subdevice) { c->status = NV_ERR_INVALID_OBJECT_HANDLE; return; }
        switch (c->cmd) {
        case NV2080_CTRL_CMD_THERMAL_SYSTEM_EXECUTE_V2:
            if (c->paramsSize != sizeof(NV2080_CTRL_THERMAL_SYSTEM_EXECUTE_V2_PARAMS)) break;
            thermal(p, &c->status); return;
        case NV2080_CTRL_CMD_PERF_GET_GPUMON_PERFMON_UTIL_SAMPLES_V2:
            if (c->paramsSize != sizeof(NV2080_CTRL_PERF_GET_GPUMON_PERFMON_UTIL_SAMPLES_V2_PARAMS)) break;
            gpumon(p, &c->status); return;
        case NV2080_CTRL_CMD_FB_GET_INFO_V2:
            if (c->paramsSize != sizeof(NV2080_CTRL_FB_GET_INFO_V2_PARAMS)) break;
            fbinfo(p, &c->status); return;
        default:
            c->status = NV_ERR_NOT_SUPPORTED; return;
        }
        R.bad_size++;
        c->status = NV_ERR_INVALID_PARAM_STRUCT; return;
    }
    }
    fprintf(stderr, "unexpected op 0x%x\n", o->op);
    abort();
}
static unsigned d_get_rm_ops(void *p)
{
    nvidia_modeset_rm_ops_t *o = p;
    if (strcmp(o->version_string, NVGA_RM_VERSION)) return NV_ERR_GENERIC;
    o->alloc_stack = d_alloc_stack; o->free_stack = d_free_stack; o->enumerate_gpus = d_enum;
    o->open_gpu = d_open; o->close_gpu = d_close; o->op = d_op;
    return NV_OK;
}

static unsigned logs;
static void s_log(void *ctx, const char *what, uint64_t a, uint64_t b) { (void) ctx; (void) what; (void) a; (void) b; logs++; }
static uint64_t s_now(void *ctx) { (void) ctx; return 1; }
static uint32_t s_copy(void *ctx, uint64_t c, uint64_t off, volatile void *va, uint64_t n, int to) { (void) ctx; (void) c; (void) off; (void) va; (void) n; (void) to; return 1; }

static struct nvg_rm_ptrs PTRS = { .abi = NVG_RM_PTRS_ABI, .size = sizeof(struct nvg_rm_ptrs), .version = NVGA_RM_VERSION,
                                   .get_rm_ops = d_get_rm_ops };
static struct nvga_rm_sys SYSI = { .copy = s_copy, .log = s_log, .now_ns = s_now };
static struct nvga_perf_rm P;

static void open_p(void)
{
    reset();
    memset(&P, 0, sizeof P);
    CHECK(nvga_perf_rm_open(&P, &PTRS, 0x2d, 0, 0, &SYSI) == NV_OK && P.open == 1);
    logs = 0;
}

static void test_open_close(void)
{
    open_p();
    CHECK(R.opened == 1 && R.stacks == 1 && R.objects == 2 && P.rm.h_subdevice == R.h_subdevice);
    CHECK(nvga_perf_rm_open(&P, &PTRS, 0x2d, 0, 0, &SYSI) == NV_OK && R.opened == 1);   /* already open: nothing */
    nvga_perf_rm_close(&P);
    CHECK(P.open == 0 && R.client_freed == 1 && R.closed == 1 && R.stacks == 0);
    nvga_perf_rm_close(&P);   /* twice: nothing more */
    CHECK(R.client_freed == 1 && R.closed == 1);
    /* closed: no control is sent, the reads say so */
    CHECK(nvga_perf_rm_read_temp(&P) == NVGA_PERF_NOT_OPEN);
    nvga_perf_rm_read_util(&P);
    nvga_perf_rm_read_fb(&P);
    CHECK(R.n_ctrl == 0 && P.util.status == NV_ERR_INVALID_STATE && P.fb.status == NV_ERR_INVALID_STATE);
    /* no GPU at that PCI function: refused, nothing left open */
    reset();
    memset(&P, 0, sizeof P);
    CHECK(nvga_perf_rm_open(&P, &PTRS, 0x2e, 0, 0, &SYSI) == NV_ERR_INVALID_DEVICE && P.open == 0);
    CHECK(R.opened == 0 && R.stacks == 0 && P.open_status == NV_ERR_INVALID_DEVICE);
}

static void test_temp(void)
{
    struct nvga_perf_state s;
    nvga_perf_init(&s);
    open_p();
    /* first read: the discovery (18 instructions, IGNORE_FAIL), then the reading of sensor 1 (target 0 = GPU) */
    CHECK(nvga_perf_rm_read_temp(&P) == NVGA_PERF_OK && R.therm_calls == 2 && P.discoveries == 1);
    CHECK(P.sensor_known && P.sensor == 1);
    CHECK(R.last_cmd == NV2080_CTRL_CMD_THERMAL_SYSTEM_EXECUTE_V2 && R.last_cmd == 0x20800513u && R.last_obj == P.rm.h_subdevice);
    CHECK(R.last_size == sizeof(NV2080_CTRL_THERMAL_SYSTEM_EXECUTE_V2_PARAMS) && R.bad_size == 0);
    CHECK(R.last_therm.instructionListSize == 1 && R.last_therm.executeFlags == NV2080_CTRL_THERMAL_SYSTEM_EXECUTE_FLAGS_DEFAULT);
    CHECK(R.last_therm.instructionList[0].opcode == NV2080_CTRL_THERMAL_SYSTEM_GET_STATUS_SENSOR_READING_OPCODE);
    CHECK(R.last_therm.instructionList[0].operands.getStatusSensorReading.sensorIndex == 1);
    CHECK(P.info.status == NV_OK && P.info.sensors.a == 3 && P.info.targets.a == 2);
    CHECK(P.info.sensor_target[0].b == 1 && P.info.sensor_target[1].b == 0);
    CHECK(P.info.sensor_target[5].executed == 1 && P.info.sensor_target[5].result == NV_ERR_INVALID_ARGUMENT);
    CHECK(P.info.target_type[0].b == NV2080_CTRL_THERMAL_SYSTEM_TARGET_GPU && P.info.target_type[1].b == NV2080_CTRL_THERMAL_SYSTEM_TARGET_MEMORY);
    CHECK(P.temp.status == NV_OK && P.temp.successful == 1 && P.temp.reading.a == 1 && (int32_t) P.temp.reading.b == 43);
    CHECK(nvga_perf_take_temp(&s, &P.temp, P.sensor, NULL) == NVGA_PERF_OK);
    struct nvga_perf_kv kv[NVGA_PERF_KEYS];
    nvga_perf_keys(&s, 0, kv);
    CHECK(kv[NVGA_PERF_K_TEMP].present && kv[NVGA_PERF_K_TEMP].value == 43);
    /* the discovery as sent: counts, sensors 0..7, targets 0..7 */
    open_p();
    R.therm_status = 0;
    R.n_sensors = 0;   /* nothing found: no reading is sent */
    CHECK(nvga_perf_rm_read_temp(&P) == NVGA_PERF_NO_SENSOR && R.therm_calls == 1 && logs == 1);
    const NV2080_CTRL_THERMAL_SYSTEM_EXECUTE_V2_PARAMS *t = &R.last_therm;
    CHECK(t->instructionListSize == 18 && t->executeFlags == NV2080_CTRL_THERMAL_SYSTEM_EXECUTE_FLAGS_IGNORE_FAIL);
    CHECK(t->clientAPIVersion == THERMAL_SYSTEM_API_VER && t->clientAPIRevision == THERMAL_SYSTEM_API_REV);
    CHECK(t->instructionList[0].opcode == NV2080_CTRL_THERMAL_SYSTEM_GET_INFO_TARGETS_AVAILABLE_OPCODE);
    CHECK(t->instructionList[1].opcode == NV2080_CTRL_THERMAL_SYSTEM_GET_INFO_SENSORS_AVAILABLE_OPCODE);
    for (unsigned i = 0; i < 8; i++) {
        CHECK(t->instructionList[2 + i].opcode == NV2080_CTRL_THERMAL_SYSTEM_GET_INFO_SENSOR_TARGET_OPCODE);
        CHECK(t->instructionList[2 + i].operands.getInfoSensorTarget.sensorIndex == i);
        CHECK(t->instructionList[10 + i].opcode == NV2080_CTRL_THERMAL_SYSTEM_GET_INFO_TARGET_TYPE_OPCODE);
        CHECK(t->instructionList[10 + i].operands.getInfoTargetType.targetIndex == i);
    }
    CHECK(!P.sensor_known && P.pick_why == NVGA_PERF_NO_SENSOR);
    /* a discovery failing again is not logged again */
    CHECK(nvga_perf_rm_read_temp(&P) == NVGA_PERF_NO_SENSOR && R.therm_calls == 2 && logs == 1);
    /* the next read discovers again, and then reads */
    R.n_sensors = 3;
    CHECK(nvga_perf_rm_read_temp(&P) == NVGA_PERF_OK && R.therm_calls == 4 && P.sensor == 1 && P.discoveries == 3);
    CHECK(P.pick_logged == 0);
    /* known: one control per read */
    CHECK(nvga_perf_rm_read_temp(&P) == NVGA_PERF_OK && R.therm_calls == 5 && P.discoveries == 3);
    /* the control fails: the answer says so, the sensor is kept */
    R.therm_status = NV_ERR_TIMEOUT;
    CHECK(nvga_perf_rm_read_temp(&P) == NVGA_PERF_OK && P.temp.status == NV_ERR_TIMEOUT && P.sensor_known);
    CHECK(nvga_perf_take_temp(&s, &P.temp, P.sensor, NULL) == NVGA_PERF_RM);
    nvga_perf_keys(&s, 0, kv);
    CHECK(!kv[NVGA_PERF_K_TEMP].present);
    /* discovery that fails as a whole */
    R.therm_status = NV_ERR_NOT_SUPPORTED;
    P.sensor_known = 0;
    CHECK(nvga_perf_rm_read_temp(&P) == NVGA_PERF_RM && P.info.status == NV_ERR_NOT_SUPPORTED);
    R.therm_status = 0;
    /* an impossible value is copied as it is (the core refuses it), and keeps the sensor */
    CHECK(nvga_perf_rm_read_temp(&P) == NVGA_PERF_OK);
    R.value = -1;
    CHECK(nvga_perf_rm_read_temp(&P) == NVGA_PERF_OK && (int32_t) P.temp.reading.b == -1 && P.sensor_known);
    CHECK(nvga_perf_take_temp(&s, &P.temp, P.sensor, NULL) == NVGA_PERF_RANGE);
    R.value = 200;
    CHECK(nvga_perf_rm_read_temp(&P) == NVGA_PERF_OK && nvga_perf_take_temp(&s, &P.temp, P.sensor, NULL) == NVGA_PERF_RANGE);
    /* a reading not executed, or for another sensor: refused by the core, and the sensor is looked for again */
    R.value = 55;
    R.read_unexecuted = 1;
    CHECK(nvga_perf_rm_read_temp(&P) == NVGA_PERF_OK && !P.sensor_known);
    CHECK(nvga_perf_take_temp(&s, &P.temp, P.sensor, NULL) == NVGA_PERF_NOT_RUN);
    R.read_unexecuted = 0;
    unsigned d = P.discoveries;
    R.read_other_sensor = 1;
    CHECK(nvga_perf_rm_read_temp(&P) == NVGA_PERF_OK && P.discoveries == d + 1 && !P.sensor_known);
    CHECK(nvga_perf_take_temp(&s, &P.temp, P.sensor, NULL) == NVGA_PERF_MISMATCH);
    R.read_other_sensor = 0;
    CHECK(nvga_perf_rm_read_temp(&P) == NVGA_PERF_OK && P.sensor_known);
    CHECK(nvga_perf_take_temp(&s, &P.temp, P.sensor, NULL) == NVGA_PERF_OK);
    nvga_perf_keys(&s, 0, kv);
    CHECK(kv[NVGA_PERF_K_TEMP].present && kv[NVGA_PERF_K_TEMP].value == 55);
    /* a GPU whose only sensor has another target */
    open_p();
    R.target_type[0] = NV2080_CTRL_THERMAL_SYSTEM_TARGET_BOARD;
    CHECK(nvga_perf_rm_read_temp(&P) == NVGA_PERF_NO_SENSOR && R.therm_calls == 1);
    CHECK(R.bad_size == 0);
    nvga_perf_rm_close(&P);
}

static void test_util(void)
{
    struct nvga_perf_state s;
    nvga_perf_init(&s);
    open_p();
    R.tracker = 3, R.count = 3;
    R.ts[0] = 99 * SEC, R.ts[1] = 100 * SEC + SEC / 2, R.ts[2] = 100 * SEC + SEC / 2 + 100;
    R.gr[1] = 3000, R.gr[2] = 5000, R.fb[2] = 1234, R.enc[2] = 50, R.dec[1] = 10000, R.dec[2] = 10000;
    nvga_perf_rm_read_util(&P);
    CHECK(R.util_calls == 1 && R.last_cmd == NV2080_CTRL_CMD_PERF_GET_GPUMON_PERFMON_UTIL_SAMPLES_V2 && R.last_cmd == 0x20802096u);
    CHECK(R.last_size == sizeof(NV2080_CTRL_PERF_GET_GPUMON_PERFMON_UTIL_SAMPLES_V2_PARAMS) && R.last_obj == P.rm.h_subdevice);
    CHECK(R.util_type == NV2080_CTRL_GPUMON_SAMPLE_TYPE_PERFMON_UTIL);
    CHECK(R.util_bufsize == NV2080_CTRL_PERF_GPUMON_PERFMON_UTIL_BUFFER_SIZE && R.util_bufsize == 72u * 776u);
    CHECK(P.util.status == NV_OK && P.util.tracker == 3 && P.util.count == 3);
    CHECK(P.util.s[2].ts_ns == R.ts[2] && P.util.s[2].gr == 5000 && P.util.s[2].fb == 1234 && P.util.s[2].enc == 50 && P.util.s[2].dec == 10000);
    CHECK(P.util.s[5].ts_ns == 0 && P.util.s[5].gr == 0);
    CHECK(nvga_perf_take_util(&s, &P.util, 7 * SEC, NULL) == NVGA_PERF_OK && s.util_n == 2);
    struct nvga_perf_kv kv[NVGA_PERF_KEYS];
    nvga_perf_keys(&s, 7 * SEC, kv);
    CHECK(kv[NVGA_PERF_K_DEVICE].value == 40 && kv[NVGA_PERF_K_CORE].value == 40 && kv[NVGA_PERF_K_MEMORY].value == 6);
    CHECK(kv[NVGA_PERF_K_VENC].value == 0 && kv[NVGA_PERF_K_VDEC].value == 100 && kv[NVGA_PERF_K_DEVICE].present);
    /* the RM's refusal is passed on and takes the five keys away */
    R.util_status = NV_ERR_NOT_SUPPORTED;
    nvga_perf_rm_read_util(&P);
    CHECK(P.util.status == NV_ERR_NOT_SUPPORTED && P.util.tracker == 0 && P.util.s[2].ts_ns == 0);
    CHECK(nvga_perf_take_util(&s, &P.util, 7 * SEC, NULL) == NVGA_PERF_RM);
    nvga_perf_keys(&s, 7 * SEC, kv);
    CHECK(!kv[NVGA_PERF_K_DEVICE].present && !kv[NVGA_PERF_K_VDEC].present);
    CHECK(R.bad_size == 0);
    nvga_perf_rm_close(&P);
}

static void test_fb(void)
{
    struct nvga_perf_state s;
    nvga_perf_init(&s);
    open_p();
    nvga_perf_rm_read_fb(&P);
    CHECK(R.fb_calls == 1 && R.last_cmd == NV2080_CTRL_CMD_FB_GET_INFO_V2 && R.last_cmd == 0x20801303u && R.fb_size == 3);
    CHECK(R.last_size == sizeof(NV2080_CTRL_FB_GET_INFO_V2_PARAMS) && R.last_obj == P.rm.h_subdevice);
    CHECK(R.fb_index[0] == NV2080_CTRL_FB_INFO_INDEX_TOTAL_RAM_SIZE && R.fb_index[1] == NV2080_CTRL_FB_INFO_INDEX_HEAP_SIZE);
    CHECK(R.fb_index[2] == NV2080_CTRL_FB_INFO_INDEX_HEAP_FREE);
    CHECK(P.fb.status == NV_OK && P.fb.kib[0] == R.kib_total && P.fb.kib[1] == R.kib_heap && P.fb.kib[2] == R.kib_free);
    CHECK(nvga_perf_take_fb(&s, &P.fb, NULL) == NVGA_PERF_OK);
    struct nvga_perf_kv kv[NVGA_PERF_KEYS];
    nvga_perf_keys(&s, 0, kv);
    CHECK(kv[NVGA_PERF_K_VRAM_USED].value == 500000ull * 1024 && kv[NVGA_PERF_K_VRAM_FREE].value == 7400000ull * 1024);
    /* an answer for another index is refused by the core */
    R.fb_swap_index = 1;
    nvga_perf_rm_read_fb(&P);
    CHECK(P.fb.index[1] == NV2080_CTRL_FB_INFO_INDEX_RAM_SIZE && nvga_perf_take_fb(&s, &P.fb, NULL) == NVGA_PERF_MISMATCH);
    R.fb_swap_index = 0;
    /* free above the heap: refused */
    R.kib_free = R.kib_heap + 1;
    nvga_perf_rm_read_fb(&P);
    CHECK(nvga_perf_take_fb(&s, &P.fb, NULL) == NVGA_PERF_RANGE);
    R.fb_status = NV_ERR_INVALID_LOCK_STATE;
    nvga_perf_rm_read_fb(&P);
    CHECK(P.fb.status == NV_ERR_INVALID_LOCK_STATE && nvga_perf_take_fb(&s, &P.fb, NULL) == NVGA_PERF_RM);
    nvga_perf_keys(&s, 0, kv);
    CHECK(!kv[NVGA_PERF_K_VRAM_USED].present && !kv[NVGA_PERF_K_VRAM_FREE].present);
    CHECK(R.bad_size == 0);
    nvga_perf_rm_close(&P);
    CHECK(R.client_freed == 1 && R.closed == 1 && R.stacks == 0);
}

int main(void)
{
    test_open_close();
    test_temp();
    test_util();
    test_fb();
    printf("test_nvga_fam_perf_rm: %d/%d\n", checks - fails, checks);
    return fails != 0;
}
