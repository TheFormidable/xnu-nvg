/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md §12), written from the clean-room specification (spec 09 §2),
 * NVIDIA's public open-gpu-kernel-modules 620.70.06 control headers and NVGA's own code only.
 *
 * PerformanceStatistics (spec 09 §2): the pure part. What NVGA adds to the family's PerformanceStatistics dictionary,
 * decided from the raw answers of three RM controls and nothing else (Isaac's rule: no value is ever made up; a key
 * whose control did not answer well is absent until the next good answer, never 0 and never an estimate):
 *
 *   key (ioreg)                        value                                       RM control (620.70.06)
 *   Temperature(C)                     GPU sensor reading, degrees C, 1..125       NV2080_CTRL_CMD_THERMAL_SYSTEM_EXECUTE_V2
 *   Device Utilization %               graphics engine, percent                    NV2080_CTRL_CMD_PERF_GET_GPUMON_PERFMON_UTIL_SAMPLES_V2
 *   GPU Core Utilization %             graphics engine, percent                      (the same samples)
 *   GPU Memory Utilization %           framebuffer, percent                          (the same samples)
 *   GPU Video Engine Utilization %     video encoder, percent                        (the same samples)
 *   GPU Video Decode Utilization %     video decoder, percent                        (the same samples)
 *   vramUsedBytes                      heap size - heap free, bytes                NV2080_CTRL_CMD_FB_GET_INFO_V2
 *   vramFreeBytes                      heap free, bytes                              (the same list)
 *
 * The rm/ side (rm/nvga_fam_perf_rm.c) sends the controls and copies their answers, field for field, into the plain
 * structures below (no NVIDIA header here); this file checks them and keeps the last good values; the kext
 * (nvga_fam_perf.cpp) merges nvga_perf_keys() into the dictionary. Plain C, valid C++, no Apple header, no libc, no
 * floating point.
 */
#ifndef NVGA_FAM_PERF_CORE_H
#define NVGA_FAM_PERF_CORE_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Cadence (spec 09 §2): the merge into the dictionary every 250 ms, the utilization every second, both first 5 s after
 * start. The temperature is read with the merge's period (spec 09 §2.1), but by the sampler, off the family's work loop:
 * through NVGRM it is an RM control that may wait for the GSP firmware. */
#define NVGA_PERF_FIRST_MS        5000u
#define NVGA_PERF_MERGE_MS        250u
#define NVGA_PERF_SAMPLE_MS       250u
#define NVGA_PERF_UTIL_EVERY      4u                          /* samples: utilization and VRAM every 4 x 250 ms   */
#define NVGA_PERF_UTIL_MAX_AGE_NS (5ull * 1000 * 1000 * 1000)   /* spec 09 §2.2: published only up to 5 s old       */
#define NVGA_PERF_UTIL_WINDOW_NS  (1ull * 1000 * 1000 * 1000)   /* firmware samples averaged: the last second       */

#define NVGA_PERF_TEMP_MIN_C      1                           /* spec 09 §2.1: outside 1..125 is not published    */
#define NVGA_PERF_TEMP_MAX_C      125
#define NVGA_PERF_UTIL_MAX        10000u                      /* hundredths of a percent                          */

/* NV2080_CTRL_PERF_GPUMON_SAMPLE_COUNT_PERFMON_UTIL and the thermal opcodes and target type, as 620.70.06 defines
 * them (rm/nvga_fam_perf_rm.c checks each against NVIDIA's header with a static assertion). */
#define NVGA_PERF_RING                 72u
#define NVGA_PERF_THERM_TARGET_GPU     0x00000001u
#define NVGA_PERF_SENSORS              8u   /* sensors and targets looked at when choosing the GPU's sensor */

/* ---- raw answers (filled by rm/nvga_fam_perf_rm.c from the control's parameters, unchecked) ---- */

/* One NV2080_CTRL_THERMAL_SYSTEM_INSTRUCTION: executed and result as the RM set them, and the two first words of its
 * operands (a: the index the client gave; b: what the RM returned in the second word). */
struct nvga_perf_insn {
    uint32_t executed, result;
    uint32_t a, b;
};

/* NV2080_CTRL_CMD_THERMAL_SYSTEM_EXECUTE_V2 with IGNORE_FAIL: GET_INFO_TARGETS_AVAILABLE (a = count),
 * GET_INFO_SENSORS_AVAILABLE (a = count), GET_INFO_SENSOR_TARGET for sensors 0..7 (a = sensor, b = target) and
 * GET_INFO_TARGET_TYPE for targets 0..7 (a = target, b = type). */
struct nvga_perf_therm_info {
    uint32_t status;                                    /* the control's status (0: NV_OK)                  */
    struct nvga_perf_insn targets, sensors;
    struct nvga_perf_insn sensor_target[NVGA_PERF_SENSORS];
    struct nvga_perf_insn target_type[NVGA_PERF_SENSORS];
};

/* NV2080_CTRL_CMD_THERMAL_SYSTEM_EXECUTE_V2: one GET_STATUS_SENSOR_READING (a = sensor, b = the NvS32 value). */
struct nvga_perf_therm_read {
    uint32_t status, successful;
    struct nvga_perf_insn reading;
};

/* One NV2080_CTRL_PERF_GPUMON_PERFMON_UTIL_SAMPLE: its time stamp (ns, firmware) and the util field of four engines
 * (hundredths of a percent). */
struct nvga_perf_util_sample {
    uint64_t ts_ns;
    uint32_t gr, fb, enc, dec;
};

/* NV2080_CTRL_CMD_PERF_GET_GPUMON_PERFMON_UTIL_SAMPLES_V2: the ring as returned. */
struct nvga_perf_util_raw {
    uint32_t status;
    uint32_t count, tracker;
    uint32_t sample_bytes;   /* sizeof(NV2080_CTRL_PERF_GPUMON_PERFMON_UTIL_SAMPLE): a tracker given in bytes is a slot times it */
    struct nvga_perf_util_sample s[NVGA_PERF_RING];
};

/* NV2080_CTRL_CMD_FB_GET_INFO_V2 with three entries: TOTAL_RAM_SIZE, HEAP_SIZE, HEAP_FREE (KiB). index[i] is what
 * the RM left in entry i's index field (it must still be the one asked). */
#define NVGA_PERF_FB_TOTAL 0u
#define NVGA_PERF_FB_HEAP  1u
#define NVGA_PERF_FB_FREE  2u
#define NVGA_PERF_FB_N     3u
struct nvga_perf_fb_raw {
    uint32_t status;
    uint32_t index[NVGA_PERF_FB_N], kib[NVGA_PERF_FB_N];
};
/* The FB info indexes sent, in that order (NV2080_CTRL_FB_INFO_INDEX_*; checked in rm/ against NVIDIA's header). */
#define NVGA_PERF_FB_INDEX_TOTAL_RAM_SIZE 0x08u
#define NVGA_PERF_FB_INDEX_HEAP_SIZE      0x09u
#define NVGA_PERF_FB_INDEX_HEAP_FREE      0x16u

/* ---- verdicts ---- */
#define NVGA_PERF_OK          0u
#define NVGA_PERF_RM          1u   /* the control failed (status != NV_OK)                                       */
#define NVGA_PERF_NOT_RUN     2u   /* the instruction was not executed, or failed                                */
#define NVGA_PERF_RANGE       3u   /* a value outside what the spec or the RM's own documentation allows         */
#define NVGA_PERF_NO_SENSOR   4u   /* no sensor whose target is the GPU                                          */
#define NVGA_PERF_NO_SAMPLE   5u   /* the ring holds no sample (time stamp 0)                                    */
#define NVGA_PERF_BAD_RING    6u   /* tracker or count outside the ring                                          */
#define NVGA_PERF_SAME_STAMP  7u   /* the newest firmware sample is the one already taken: nothing refreshed     */
#define NVGA_PERF_MISMATCH    8u   /* the answer is not for what was asked (sensor, FB index)                    */
#define NVGA_PERF_NOT_OPEN    9u   /* no read yet: NVGA's RM client is not open                                  */

/* ---- state: the last good values ---- */
struct nvga_perf_state {
    /* Temperature(C) */
    uint32_t temp_ok;
    int32_t temp_c;
    uint32_t temp_why, temp_fails;          /* last verdict; failures in a row (the kext logs the first) */
    /* the five utilization keys */
    uint32_t util_ok;
    uint64_t util_fw_ts;                     /* newest firmware time stamp taken                           */
    uint64_t util_host_ns;                   /* host continuous time when that time stamp was new          */
    uint32_t gr, fb, enc, dec;               /* averaged, hundredths of a percent                         */
    uint32_t util_n;                         /* samples in that average                                    */
    uint32_t util_why, util_fails;
    /* vramUsedBytes, vramFreeBytes */
    uint32_t vram_ok;
    uint64_t vram_used, vram_free;
    uint32_t vram_why, vram_fails;
    /* counters (nvga-perf) */
    uint64_t temp_reads, util_reads, vram_reads;
};

void nvga_perf_init(struct nvga_perf_state *s);

/* The GPU's sensor (spec 09 §2.1: the core's sensor, the one iStat shows): the first sensor below the number available
 * whose GET_INFO_SENSOR_TARGET ran, and whose target, below the number of targets, has type GPU by GET_INFO_TARGET_TYPE.
 * NVGA_PERF_OK and *sensor, or why not. */
uint32_t nvga_perf_pick_sensor(const struct nvga_perf_therm_info *info, uint32_t *sensor);

/* Take one answer each. The return value is the verdict (NVGA_PERF_OK when the value was taken); on any other, the
 * key(s) go away until the next good answer. *log_first (may be NULL) is set to 1 on the first failure of a run, the
 * only one the kext logs (spec 09 §2.1). A failure of the sensor discovery is given with nvga_perf_temp_fail. */
uint32_t nvga_perf_take_temp(struct nvga_perf_state *s, const struct nvga_perf_therm_read *r, uint32_t sensor,
                             int *log_first);
void     nvga_perf_temp_fail(struct nvga_perf_state *s, uint32_t why, int *log_first);
/* now_ns: host continuous time of the read. The newest sample is the one before tracker; the samples of the last
 * NVGA_PERF_UTIL_WINDOW_NS before it (by firmware time, going back while the time stamps decrease) are averaged. Any of
 * those above 10000: the sample is not valid. A newest time stamp equal to the one already taken refreshes nothing
 * (NVGA_PERF_SAME_STAMP: the values stay, and age). */
uint32_t nvga_perf_take_util(struct nvga_perf_state *s, const struct nvga_perf_util_raw *r, uint64_t now_ns,
                             int *log_first);
uint32_t nvga_perf_take_fb(struct nvga_perf_state *s, const struct nvga_perf_fb_raw *r, int *log_first);
/* No RM client (not open yet, or stop): every key goes, with that verdict; the runs of failures start again. */
void     nvga_perf_forget(struct nvga_perf_state *s, uint32_t why);

/* ---- pacing of the RM reads ---- */
/* A control the firmware does not answer holds the RM's locks until the RM gives up (about 6 s); asked again every 250 ms it
 * keeps WindowServer and every other client waiting on those locks, and stalls shutdown. The time a read takes includes the
 * wait for those locks, so one slow read can also be someone else (a mode set, a channel recovery) holding them. So: a read
 * that took longer than NVGA_PERF_HANG_NS pauses the sampler for NVGA_PERF_BACKOFF_NS; NVGA_PERF_SLOW_STOP slow reads in a
 * row stop it for this boot; a fast read starts the count again. The keys already published age out as always (5 s for
 * utilization), they are never made up in the meantime. Same idea as the reference driver's utilization pacing, own numbers and code. */
#define NVGA_PERF_HANG_NS     (500ull * 1000 * 1000)
#define NVGA_PERF_BACKOFF_NS  (20ull * 1000 * 1000 * 1000)
#define NVGA_PERF_SLOW_STOP   3u

struct nvga_perf_pace {
    uint64_t not_before_ns;     /* no read before this host time                                            */
    uint32_t slow_in_row, stopped;
    uint64_t slow_reads, skipped;   /* counters for nvga-perf                                               */
};
void     nvga_perf_pace_init(struct nvga_perf_pace *p);
/* 1 when a read may be made at now_ns; 0 (counted in skipped) while paused or after a stop. */
uint32_t nvga_perf_pace_due(struct nvga_perf_pace *p, uint64_t now_ns);
/* After a pass of reads that began at start_ns and ended at end_ns: 1 when it was slow (and the pause starts at end_ns). */
uint32_t nvga_perf_pace_after(struct nvga_perf_pace *p, uint64_t start_ns, uint64_t end_ns);

/* ---- the keys ---- */
#define NVGA_PERF_K_TEMP     0u
#define NVGA_PERF_K_DEVICE   1u
#define NVGA_PERF_K_CORE     2u
#define NVGA_PERF_K_MEMORY   3u
#define NVGA_PERF_K_VENC     4u
#define NVGA_PERF_K_VDEC     5u
#define NVGA_PERF_K_VRAM_USED 6u
#define NVGA_PERF_K_VRAM_FREE 7u
#define NVGA_PERF_KEYS       8u

struct nvga_perf_kv {
    const char *key;
    const char *unit;     /* "C", "%", "bytes" (documentation and nvga-perf; ioreg shows only the number)        */
    uint32_t bits;        /* OSNumber width: 32 or 64                                                            */
    uint32_t present;     /* 0: remove the key from the dictionary                                               */
    uint64_t value;       /* the number when present (Temperature(C) is >= 1 here, so unsigned is exact)          */
};

/* Every key NVGA owns, in NVGA_PERF_K_* order, present or not, as of now_ns (host continuous time): utilization older
 * than 5 s is not present. A percentage is (v + 50) / 100 of the hundredths (spec 09 §2.2). Returns NVGA_PERF_KEYS. */
uint32_t nvga_perf_keys(const struct nvga_perf_state *s, uint64_t now_ns, struct nvga_perf_kv out[NVGA_PERF_KEYS]);
/* The name of key k (NULL past the last), for removing them all. */
const char *nvga_perf_key_name(uint32_t k);
/* A verdict's name, for the log and nvga-perf. */
const char *nvga_perf_why_name(uint32_t why);

#ifdef __cplusplus
}
#endif
#endif
