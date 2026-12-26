/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md §12), written from the clean-room specification (spec 09 §2),
 * NVIDIA's public open-gpu-kernel-modules 620.70.06 control headers and NVGA's own code only.
 *
 * PerformanceStatistics: checks and last good values (nvga_fam_perf_core.h).
 */
#include "nvga_fam_perf_core.h"

static const char *const nvga_perf_names[NVGA_PERF_KEYS] = {
    "Temperature(C)",
    "Device Utilization %",
    "GPU Core Utilization %",
    "GPU Memory Utilization %",
    "GPU Video Engine Utilization %",
    "GPU Video Decode Utilization %",
    "vramUsedBytes",
    "vramFreeBytes",
};

static void zero(void *p, unsigned long n)
{
    volatile unsigned char *b = (volatile unsigned char *) p;   /* never turned into a memset the kext must define */
    while (n--)
        *b++ = 0;
}

void nvga_perf_init(struct nvga_perf_state *s)
{
    zero(s, sizeof *s);
    s->temp_why = s->util_why = s->vram_why = NVGA_PERF_NOT_OPEN;
}

/* A failure: the keys go, the run of failures grows, and its first one is the one to log. */
static void failed(uint32_t *ok, uint32_t *why_out, uint32_t *fails, uint32_t why, int *log_first)
{
    *ok = 0;
    *why_out = why;
    if (log_first)
        *log_first = *fails == 0;
    if (*fails != 0xffffffffu)
        (*fails)++;
}

static void good(uint32_t *ok, uint32_t *why_out, uint32_t *fails, int *log_first)
{
    *ok = 1;
    *why_out = NVGA_PERF_OK;
    *fails = 0;
    if (log_first)
        *log_first = 0;
}

static int ran(const struct nvga_perf_insn *i)
{
    return i->executed == 1 && i->result == 0;
}

uint32_t nvga_perf_pick_sensor(const struct nvga_perf_therm_info *info, uint32_t *sensor)
{
    if (info->status != 0)
        return NVGA_PERF_RM;
    if (!ran(&info->sensors) || !ran(&info->targets))
        return NVGA_PERF_NOT_RUN;
    const uint32_t ns = info->sensors.a < NVGA_PERF_SENSORS ? info->sensors.a : NVGA_PERF_SENSORS;
    const uint32_t nt = info->targets.a;
    for (uint32_t i = 0; i < ns; i++) {
        const struct nvga_perf_insn *st = &info->sensor_target[i];
        if (!ran(st) || st->a != i)
            continue;
        const uint32_t t = st->b;
        if (t >= nt || t >= NVGA_PERF_SENSORS)
            continue;
        const struct nvga_perf_insn *ty = &info->target_type[t];
        if (ran(ty) && ty->a == t && ty->b == NVGA_PERF_THERM_TARGET_GPU) {
            *sensor = i;
            return NVGA_PERF_OK;
        }
    }
    return NVGA_PERF_NO_SENSOR;
}

uint32_t nvga_perf_take_temp(struct nvga_perf_state *s, const struct nvga_perf_therm_read *r, uint32_t sensor,
                             int *log_first)
{
    uint32_t why = NVGA_PERF_OK;
    s->temp_reads++;
    if (r->status != 0)
        why = NVGA_PERF_RM;
    else if (!ran(&r->reading) || r->successful < 1)
        why = NVGA_PERF_NOT_RUN;
    else if (r->reading.a != sensor)
        why = NVGA_PERF_MISMATCH;
    else {
        const int32_t c = (int32_t) r->reading.b;   /* the operand is an NvS32 */
        if (c < NVGA_PERF_TEMP_MIN_C || c > NVGA_PERF_TEMP_MAX_C)
            why = NVGA_PERF_RANGE;
        else
            s->temp_c = c;
    }
    if (why != NVGA_PERF_OK)
        failed(&s->temp_ok, &s->temp_why, &s->temp_fails, why, log_first);
    else
        good(&s->temp_ok, &s->temp_why, &s->temp_fails, log_first);
    return why;
}

void nvga_perf_temp_fail(struct nvga_perf_state *s, uint32_t why, int *log_first)
{
    failed(&s->temp_ok, &s->temp_why, &s->temp_fails, why, log_first);
}

uint32_t nvga_perf_take_util(struct nvga_perf_state *s, const struct nvga_perf_util_raw *r, uint64_t now_ns,
                             int *log_first)
{
    uint32_t why = NVGA_PERF_OK;
    s->util_reads++;
    /* The header says tracker is a slot; the GSP of 620.70.06 on the RTX 5050 answers count 0 and tracker as a byte
     * offset into samples[] (K1 13/14-dic: 3880, 24832, 26384 = slots 5, 32, 34 of 776 bytes), as the reference driver
     * also found on an RTX 3080. A multiple of the sample size inside the ring is taken as that slot. */
    uint32_t tracker = r->tracker;
    if (tracker >= NVGA_PERF_RING && r->sample_bytes && tracker % r->sample_bytes == 0 &&
        tracker / r->sample_bytes < NVGA_PERF_RING)
        tracker /= r->sample_bytes;
    if (r->status != 0)
        why = NVGA_PERF_RM;
    else if (tracker >= NVGA_PERF_RING || r->count > NVGA_PERF_RING)
        why = NVGA_PERF_BAD_RING;
    if (why != NVGA_PERF_OK) {
        failed(&s->util_ok, &s->util_why, &s->util_fails, why, log_first);
        return why;
    }
    /* the newest sample is the one before tracker (NVIDIA's ctrl2080perf.h, full ring or not) */
    uint32_t k = (tracker + NVGA_PERF_RING - 1) % NVGA_PERF_RING;
    const uint64_t newest = r->s[k].ts_ns;
    if (newest == 0) {
        failed(&s->util_ok, &s->util_why, &s->util_fails, NVGA_PERF_NO_SAMPLE, log_first);
        return NVGA_PERF_NO_SAMPLE;
    }
    if (newest == s->util_fw_ts) {
        /* The firmware sampled nothing new (spec 09 §2.2): the sample is still a valid one, but its time is not
         * refreshed, so it ages and stops being published 5 s after it was new. Also after a failed read in between:
         * an answer that comes back with the same old stamp must not look alive. */
        good(&s->util_ok, &s->util_why, &s->util_fails, log_first);
        s->util_why = NVGA_PERF_SAME_STAMP;
        return NVGA_PERF_SAME_STAMP;
    }
    uint64_t sum_gr = 0, sum_fb = 0, sum_enc = 0, sum_dec = 0, prev = newest;
    uint32_t n = 0;
    for (uint32_t step = 0; step < NVGA_PERF_RING; step++) {
        const struct nvga_perf_util_sample *e = &r->s[k];
        if (e->ts_ns == 0 || e->ts_ns > prev || newest - e->ts_ns >= NVGA_PERF_UTIL_WINDOW_NS)
            break;
        if (e->gr > NVGA_PERF_UTIL_MAX || e->fb > NVGA_PERF_UTIL_MAX || e->enc > NVGA_PERF_UTIL_MAX ||
            e->dec > NVGA_PERF_UTIL_MAX) {
            failed(&s->util_ok, &s->util_why, &s->util_fails, NVGA_PERF_RANGE, log_first);
            return NVGA_PERF_RANGE;
        }
        sum_gr += e->gr, sum_fb += e->fb, sum_enc += e->enc, sum_dec += e->dec;
        n++;
        prev = e->ts_ns;
        k = (k + NVGA_PERF_RING - 1) % NVGA_PERF_RING;
    }
    /* n >= 1: the newest sample itself is always in the window */
    s->gr = (uint32_t) ((sum_gr + n / 2) / n);
    s->fb = (uint32_t) ((sum_fb + n / 2) / n);
    s->enc = (uint32_t) ((sum_enc + n / 2) / n);
    s->dec = (uint32_t) ((sum_dec + n / 2) / n);
    s->util_n = n;
    s->util_fw_ts = newest;
    s->util_host_ns = now_ns;
    good(&s->util_ok, &s->util_why, &s->util_fails, log_first);
    return NVGA_PERF_OK;
}

uint32_t nvga_perf_take_fb(struct nvga_perf_state *s, const struct nvga_perf_fb_raw *r, int *log_first)
{
    static const uint32_t asked[NVGA_PERF_FB_N] = {
        NVGA_PERF_FB_INDEX_TOTAL_RAM_SIZE, NVGA_PERF_FB_INDEX_HEAP_SIZE, NVGA_PERF_FB_INDEX_HEAP_FREE,
    };
    uint32_t why = NVGA_PERF_OK;
    s->vram_reads++;
    if (r->status != 0)
        why = NVGA_PERF_RM;
    for (uint32_t i = 0; why == NVGA_PERF_OK && i < NVGA_PERF_FB_N; i++)
        if (r->index[i] != asked[i])
            why = NVGA_PERF_MISMATCH;
    if (why == NVGA_PERF_OK) {
        const uint32_t total = r->kib[NVGA_PERF_FB_TOTAL], heap = r->kib[NVGA_PERF_FB_HEAP];
        const uint32_t free_kib = r->kib[NVGA_PERF_FB_FREE];
        /* NVIDIA's header: the heap is the RAM less what the RM keeps; free is what is left of it */
        if (total == 0 || heap == 0 || heap > total || free_kib > heap)
            why = NVGA_PERF_RANGE;
        else {
            s->vram_used = (uint64_t) (heap - free_kib) << 10;
            s->vram_free = (uint64_t) free_kib << 10;
        }
    }
    if (why != NVGA_PERF_OK)
        failed(&s->vram_ok, &s->vram_why, &s->vram_fails, why, log_first);
    else
        good(&s->vram_ok, &s->vram_why, &s->vram_fails, log_first);
    return why;
}

void nvga_perf_forget(struct nvga_perf_state *s, uint32_t why)
{
    /* not a failed read: the runs start again, so that the first failure of the next client is logged */
    s->temp_ok = s->util_ok = s->vram_ok = 0;
    s->temp_why = s->util_why = s->vram_why = why;
    s->temp_fails = s->util_fails = s->vram_fails = 0;
}

static uint64_t pct(uint32_t hundredths)
{
    return ((uint64_t) hundredths + 50) / 100;
}

uint32_t nvga_perf_keys(const struct nvga_perf_state *s, uint64_t now_ns, struct nvga_perf_kv out[NVGA_PERF_KEYS])
{
    /* continuous time does not go back; a host time ahead of now (never expected) is taken as not fresh */
    const uint32_t util = s->util_ok && now_ns >= s->util_host_ns && now_ns - s->util_host_ns <= NVGA_PERF_UTIL_MAX_AGE_NS;
    for (uint32_t k = 0; k < NVGA_PERF_KEYS; k++) {
        out[k].key = nvga_perf_names[k];
        out[k].unit = "%";
        out[k].bits = 32;
        out[k].present = 0;
        out[k].value = 0;
    }
    out[NVGA_PERF_K_TEMP].unit = "C";
    if (s->temp_ok) {
        out[NVGA_PERF_K_TEMP].present = 1;
        out[NVGA_PERF_K_TEMP].value = (uint64_t) (uint32_t) s->temp_c;   /* 1..125 */
    }
    const uint32_t u[5] = { s->gr, s->gr, s->fb, s->enc, s->dec };
    for (uint32_t k = NVGA_PERF_K_DEVICE; k <= NVGA_PERF_K_VDEC; k++) {
        out[k].present = util;
        out[k].value = util ? pct(u[k - NVGA_PERF_K_DEVICE]) : 0;
    }
    for (uint32_t k = NVGA_PERF_K_VRAM_USED; k <= NVGA_PERF_K_VRAM_FREE; k++) {
        out[k].unit = "bytes";
        out[k].bits = 64;
        out[k].present = s->vram_ok;
    }
    if (s->vram_ok) {
        out[NVGA_PERF_K_VRAM_USED].value = s->vram_used;
        out[NVGA_PERF_K_VRAM_FREE].value = s->vram_free;
    }
    return NVGA_PERF_KEYS;
}

const char *nvga_perf_key_name(uint32_t k)
{
    return k < NVGA_PERF_KEYS ? nvga_perf_names[k] : 0;
}

const char *nvga_perf_why_name(uint32_t why)
{
    static const char *const names[] = {
        "ok", "rm-error", "not-executed", "out-of-range", "no-gpu-sensor", "no-sample", "bad-ring", "same-stamp",
        "mismatch", "rm-not-open",
    };
    return why < sizeof names / sizeof names[0] ? names[why] : "?";
}

/* ---- pacing of the RM reads ---- */

void nvga_perf_pace_init(struct nvga_perf_pace *p)
{
    p->not_before_ns = 0; p->slow_in_row = 0; p->stopped = 0; p->slow_reads = 0; p->skipped = 0;
}

uint32_t nvga_perf_pace_due(struct nvga_perf_pace *p, uint64_t now_ns)
{
    if (p->stopped || now_ns < p->not_before_ns) {
        p->skipped++;
        return 0;
    }
    return 1;
}

uint32_t nvga_perf_pace_after(struct nvga_perf_pace *p, uint64_t start_ns, uint64_t end_ns)
{
    const uint64_t took = end_ns > start_ns ? end_ns - start_ns : 0;
    if (took <= NVGA_PERF_HANG_NS) {
        p->slow_in_row = 0;
        return 0;
    }
    p->slow_reads++;
    p->not_before_ns = end_ns + NVGA_PERF_BACKOFF_NS;
    if (++p->slow_in_row >= NVGA_PERF_SLOW_STOP)
        p->stopped = 1;
    return 1;
}
