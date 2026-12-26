/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md §12), written from the clean-room specification (spec 09 §2),
 * NVIDIA's public open-gpu-kernel-modules control headers from the selected release and NVGA's own code only.
 *
 * PerformanceStatistics: the RM reads (nvga_fam_perf_rm.h).
 */
#include "nvga_fam_perf_rm.h"
#include "nvga_rm_int.h"

#include "ctrl/ctrl2080/ctrl2080thermal.h"
#include "ctrl/ctrl2080/ctrl2080perf.h"
#include "ctrl/ctrl2080/ctrl2080fb.h"

/* what kext/nvga_fam_perf_core.h repeats without NVIDIA's headers */
_Static_assert(NVGA_PERF_RING == NV2080_CTRL_PERF_GPUMON_SAMPLE_COUNT_PERFMON_UTIL, "GPUMON ring");
_Static_assert(NVGA_PERF_THERM_TARGET_GPU == NV2080_CTRL_THERMAL_SYSTEM_TARGET_GPU, "thermal target GPU");
_Static_assert(NVGA_PERF_FB_INDEX_TOTAL_RAM_SIZE == NV2080_CTRL_FB_INFO_INDEX_TOTAL_RAM_SIZE, "FB index");
_Static_assert(NVGA_PERF_FB_INDEX_HEAP_SIZE == NV2080_CTRL_FB_INFO_INDEX_HEAP_SIZE, "FB index");
_Static_assert(NVGA_PERF_FB_INDEX_HEAP_FREE == NV2080_CTRL_FB_INFO_INDEX_HEAP_FREE, "FB index");
_Static_assert(NVGA_PERF_FB_N <= NV2080_CTRL_FB_INFO_MAX_LIST_SIZE, "FB list");
/* discovery: 2 counts + 8 sensor targets + 8 target types */
_Static_assert(2 + 2 * NVGA_PERF_SENSORS <= NV2080_CTRL_THERMAL_SYSTEM_INSTRUCTION_MAX_COUNT, "thermal list");
_Static_assert(sizeof(NV2080_CTRL_PERF_GET_GPUMON_PERFMON_UTIL_SAMPLES_V2_PARAMS) <= NVGA_PERF_RM_SCRATCH_WORDS * 8, "scratch");
_Static_assert(sizeof(NV2080_CTRL_THERMAL_SYSTEM_EXECUTE_V2_PARAMS) <= NVGA_PERF_RM_SCRATCH_WORDS * 8, "scratch");
_Static_assert(sizeof(NV2080_CTRL_FB_GET_INFO_V2_PARAMS) <= NVGA_PERF_RM_SCRATCH_WORDS * 8, "scratch");
/* the two operand words read from every instruction are the first two of each operand struct used */
_Static_assert(sizeof(NV2080_CTRL_THERMAL_SYSTEM_GET_INFO_SENSOR_TARGET_OPERANDS) == 8, "operands");
_Static_assert(sizeof(NV2080_CTRL_THERMAL_SYSTEM_GET_INFO_TARGET_TYPE_OPERANDS) == 8, "operands");
_Static_assert(sizeof(NV2080_CTRL_THERMAL_SYSTEM_GET_STATUS_SENSOR_READING_OPERANDS) == 8, "operands");

uint32_t nvga_perf_rm_open(struct nvga_perf_rm *p, const struct nvg_rm_ptrs *ptrs, uint32_t bus, uint32_t slot,
                           uint32_t function, const struct nvga_rm_sys *sys)
{
    if (p->open)
        return NV_OK;
    p->sensor_known = 0;
    p->open_status = nvga_rm_open(&p->rm, ptrs, 0, bus, slot, function, sys);
    p->open = p->open_status == NV_OK;
    return p->open_status;
}

void nvga_perf_rm_close(struct nvga_perf_rm *p)
{
    if (p->open)
        nvga_rm_close(&p->rm);
    p->open = 0;
    p->sensor_known = 0;
}

static NV2080_CTRL_THERMAL_SYSTEM_EXECUTE_V2_PARAMS *therm_params(struct nvga_perf_rm *p, uint32_t flags, uint32_t n)
{
    NV2080_CTRL_THERMAL_SYSTEM_EXECUTE_V2_PARAMS *t = (NV2080_CTRL_THERMAL_SYSTEM_EXECUTE_V2_PARAMS *) (void *) p->scratch;
    nvga_zero(t, sizeof *t);
    t->clientAPIVersion = THERMAL_SYSTEM_API_VER;
    t->clientAPIRevision = THERMAL_SYSTEM_API_REV;
    t->clientInstructionSizeOf = sizeof(NV2080_CTRL_THERMAL_SYSTEM_INSTRUCTION);
    t->executeFlags = flags;
    t->instructionListSize = n;
    return t;
}

static void insn_set(NV2080_CTRL_THERMAL_SYSTEM_INSTRUCTION *i, uint32_t opcode, uint32_t index)
{
    i->opcode = opcode;
    i->operands.space[0] = index;   /* sensorIndex / targetIndex: the first word of each operand struct */
}

static struct nvga_perf_insn insn_get(const NV2080_CTRL_THERMAL_SYSTEM_INSTRUCTION *i)
{
    struct nvga_perf_insn r;
    r.executed = i->executed;
    r.result = i->result;
    r.a = i->operands.space[0];
    r.b = i->operands.space[1];
    return r;
}

static uint32_t therm_send(struct nvga_perf_rm *p, NV2080_CTRL_THERMAL_SYSTEM_EXECUTE_V2_PARAMS *t)
{
    return nvga_rm_control(&p->rm, p->rm.h_subdevice, NV2080_CTRL_CMD_THERMAL_SYSTEM_EXECUTE_V2, t, sizeof *t);
}

static uint32_t discover(struct nvga_perf_rm *p)
{
    const uint32_t n = 2 + 2 * NVGA_PERF_SENSORS;
    NV2080_CTRL_THERMAL_SYSTEM_EXECUTE_V2_PARAMS *t = therm_params(p, NV2080_CTRL_THERMAL_SYSTEM_EXECUTE_FLAGS_IGNORE_FAIL, n);
    insn_set(&t->instructionList[0], NV2080_CTRL_THERMAL_SYSTEM_GET_INFO_TARGETS_AVAILABLE_OPCODE, 0);
    insn_set(&t->instructionList[1], NV2080_CTRL_THERMAL_SYSTEM_GET_INFO_SENSORS_AVAILABLE_OPCODE, 0);
    for (uint32_t i = 0; i < NVGA_PERF_SENSORS; i++) {
        insn_set(&t->instructionList[2 + i], NV2080_CTRL_THERMAL_SYSTEM_GET_INFO_SENSOR_TARGET_OPCODE, i);
        insn_set(&t->instructionList[2 + NVGA_PERF_SENSORS + i], NV2080_CTRL_THERMAL_SYSTEM_GET_INFO_TARGET_TYPE_OPCODE, i);
    }
    struct nvga_perf_therm_info *in = &p->info;
    nvga_zero(in, sizeof *in);
    in->status = therm_send(p, t);
    if (in->status == NV_OK) {
        in->targets = insn_get(&t->instructionList[0]);
        in->sensors = insn_get(&t->instructionList[1]);
        for (uint32_t i = 0; i < NVGA_PERF_SENSORS; i++) {
            in->sensor_target[i] = insn_get(&t->instructionList[2 + i]);
            in->target_type[i] = insn_get(&t->instructionList[2 + NVGA_PERF_SENSORS + i]);
        }
    }
    p->discoveries++;
    p->pick_why = nvga_perf_pick_sensor(in, &p->sensor);
    p->sensor_known = p->pick_why == NVGA_PERF_OK;
    /* logged once per verdict: a discovery that keeps failing is retried on every read, quietly */
    if (!p->sensor_known && p->pick_logged != p->pick_why + 1)
        nvga_lg(&p->rm, "perf: no GPU thermal sensor", in->status, p->pick_why);
    p->pick_logged = p->sensor_known ? 0 : p->pick_why + 1;
    return p->pick_why;
}

uint32_t nvga_perf_rm_read_temp(struct nvga_perf_rm *p)
{
    if (!p->open)
        return NVGA_PERF_NOT_OPEN;
    if (!p->sensor_known) {
        const uint32_t why = discover(p);
        if (why != NVGA_PERF_OK)
            return why;
    }
    NV2080_CTRL_THERMAL_SYSTEM_EXECUTE_V2_PARAMS *t = therm_params(p, NV2080_CTRL_THERMAL_SYSTEM_EXECUTE_FLAGS_DEFAULT, 1);
    insn_set(&t->instructionList[0], NV2080_CTRL_THERMAL_SYSTEM_GET_STATUS_SENSOR_READING_OPCODE, p->sensor);
    struct nvga_perf_therm_read *r = &p->temp;
    nvga_zero(r, sizeof *r);
    r->status = therm_send(p, t);
    if (r->status == NV_OK) {
        r->successful = t->successfulInstructions;
        r->reading = insn_get(&t->instructionList[0]);
        /* the RM did not read the sensor found: look for it again next time (a read that failed as a whole, or a
         * value out of range, keeps it) */
        if (r->reading.executed != 1 || r->reading.result != NV_OK || r->reading.a != p->sensor)
            p->sensor_known = 0;
    }
    return NVGA_PERF_OK;
}

void nvga_perf_rm_read_util(struct nvga_perf_rm *p)
{
    struct nvga_perf_util_raw *u = &p->util;
    nvga_zero(u, sizeof *u);
    if (!p->open) {
        u->status = NV_ERR_INVALID_STATE;
        return;
    }
    NV2080_CTRL_PERF_GET_GPUMON_PERFMON_UTIL_SAMPLES_V2_PARAMS *g =
        (NV2080_CTRL_PERF_GET_GPUMON_PERFMON_UTIL_SAMPLES_V2_PARAMS *) (void *) p->scratch;
    nvga_zero(g, sizeof *g);
    g->type = NV2080_CTRL_GPUMON_SAMPLE_TYPE_PERFMON_UTIL;
    g->bufSize = NV2080_CTRL_PERF_GPUMON_PERFMON_UTIL_BUFFER_SIZE;
    u->status = nvga_rm_control(&p->rm, p->rm.h_subdevice, NV2080_CTRL_CMD_PERF_GET_GPUMON_PERFMON_UTIL_SAMPLES_V2, g,
                                sizeof *g);
    if (u->status != NV_OK)
        return;
    u->count = g->count;
    u->tracker = g->tracker;
    u->sample_bytes = (uint32_t) sizeof g->samples[0];
    for (uint32_t i = 0; i < NVGA_PERF_RING; i++) {
        const NV2080_CTRL_PERF_GPUMON_PERFMON_UTIL_SAMPLE *s = &g->samples[i];
        u->s[i].ts_ns = s->base.timeStamp;
        u->s[i].gr = s->gr.util;
        u->s[i].fb = s->fb.util;
        u->s[i].enc = s->nvenc.util;
        u->s[i].dec = s->nvdec.util;
    }
}

void nvga_perf_rm_read_fb(struct nvga_perf_rm *p)
{
    static const uint32_t index[NVGA_PERF_FB_N] = {
        NV2080_CTRL_FB_INFO_INDEX_TOTAL_RAM_SIZE, NV2080_CTRL_FB_INFO_INDEX_HEAP_SIZE, NV2080_CTRL_FB_INFO_INDEX_HEAP_FREE,
    };
    struct nvga_perf_fb_raw *f = &p->fb;
    nvga_zero(f, sizeof *f);
    if (!p->open) {
        f->status = NV_ERR_INVALID_STATE;
        return;
    }
    NV2080_CTRL_FB_GET_INFO_V2_PARAMS *q = (NV2080_CTRL_FB_GET_INFO_V2_PARAMS *) (void *) p->scratch;
    nvga_zero(q, sizeof *q);
    q->fbInfoListSize = NVGA_PERF_FB_N;
    for (uint32_t i = 0; i < NVGA_PERF_FB_N; i++)
        q->fbInfoList[i].index = index[i];
    f->status = nvga_rm_control(&p->rm, p->rm.h_subdevice, NV2080_CTRL_CMD_FB_GET_INFO_V2, q, sizeof *q);
    if (f->status != NV_OK)
        return;
    for (uint32_t i = 0; i < NVGA_PERF_FB_N; i++) {
        f->index[i] = q->fbInfoList[i].index;
        f->kib[i] = q->fbInfoList[i].data;
    }
}
