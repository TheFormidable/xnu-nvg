/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md §12), written from the clean-room specification (spec 09 §2) and
 * NVIDIA's public 620.70.06 control headers only.
 *
 * Host test of kext/nvga_fam_perf_core.c: which PerformanceStatistics keys NVGA publishes from the raw answers of the
 * RM controls, and that a bad or missing answer removes the key instead of publishing a made-up value. Exit 0 when
 * every check passed.
 */
#include <stdio.h>
#include <string.h>
#include "nvga_fam_perf_core.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define SEC 1000000000ull
#define MS  1000000ull

static struct nvga_perf_kv KV[NVGA_PERF_KEYS];
static const struct nvga_perf_kv *keys(const struct nvga_perf_state *s, uint64_t now)
{
    memset(KV, 0xa5, sizeof KV);
    CHECK(nvga_perf_keys(s, now, KV) == NVGA_PERF_KEYS);
    return KV;
}

/* ---- sensor choice ---- */

static struct nvga_perf_insn ok1(uint32_t a, uint32_t b) { struct nvga_perf_insn i = { 1, 0, a, b }; return i; }

static void info_base(struct nvga_perf_therm_info *in, uint32_t sensors, uint32_t targets)
{
    memset(in, 0, sizeof *in);
    in->targets = ok1(targets, 0);
    in->sensors = ok1(sensors, 0);
}

static void test_pick(void)
{
    struct nvga_perf_therm_info in;
    uint32_t s = 99;
    /* sensor 0 -> target 1 (memory), sensor 1 -> target 0 (GPU): sensor 1 */
    info_base(&in, 3, 2);
    in.sensor_target[0] = ok1(0, 1);
    in.sensor_target[1] = ok1(1, 0);
    in.sensor_target[2] = ok1(2, 0);
    in.target_type[0] = ok1(0, NVGA_PERF_THERM_TARGET_GPU);
    in.target_type[1] = ok1(1, 0x2);
    CHECK(nvga_perf_pick_sensor(&in, &s) == NVGA_PERF_OK && s == 1);
    /* the first GPU sensor wins */
    in.sensor_target[0] = ok1(0, 0);
    CHECK(nvga_perf_pick_sensor(&in, &s) == NVGA_PERF_OK && s == 0);
    /* an instruction not executed, or with an error, does not count */
    in.sensor_target[0].executed = 0;
    CHECK(nvga_perf_pick_sensor(&in, &s) == NVGA_PERF_OK && s == 1);
    in.sensor_target[0] = ok1(0, 0);
    in.sensor_target[0].result = 0x1f;   /* NV_ERR_INVALID_ARGUMENT */
    CHECK(nvga_perf_pick_sensor(&in, &s) == NVGA_PERF_OK && s == 1);
    /* an answer for another sensor than asked is ignored */
    in.sensor_target[1] = ok1(5, 0);
    CHECK(nvga_perf_pick_sensor(&in, &s) == NVGA_PERF_OK && s == 2);
    /* sensors past the number available are not looked at */
    info_base(&in, 1, 2);
    in.sensor_target[0] = ok1(0, 1);
    in.sensor_target[1] = ok1(1, 0);
    in.target_type[0] = ok1(0, NVGA_PERF_THERM_TARGET_GPU);
    in.target_type[1] = ok1(1, 0x8);
    s = 99;
    CHECK(nvga_perf_pick_sensor(&in, &s) == NVGA_PERF_NO_SENSOR && s == 99);
    /* nor targets past the number of targets */
    info_base(&in, 2, 1);
    in.sensor_target[0] = ok1(0, 1);
    in.target_type[1] = ok1(1, NVGA_PERF_THERM_TARGET_GPU);
    CHECK(nvga_perf_pick_sensor(&in, &s) == NVGA_PERF_NO_SENSOR);
    /* a target index past the table */
    info_base(&in, 2, 100);
    in.sensor_target[0] = ok1(0, NVGA_PERF_SENSORS);
    CHECK(nvga_perf_pick_sensor(&in, &s) == NVGA_PERF_NO_SENSOR);
    /* more sensors than looked at: only the first 8 */
    info_base(&in, 50, 1);
    in.sensor_target[7] = ok1(7, 0);
    in.target_type[0] = ok1(0, NVGA_PERF_THERM_TARGET_GPU);
    CHECK(nvga_perf_pick_sensor(&in, &s) == NVGA_PERF_OK && s == 7);
    /* target type answered for another target */
    info_base(&in, 1, 1);
    in.sensor_target[0] = ok1(0, 0);
    in.target_type[0] = ok1(3, NVGA_PERF_THERM_TARGET_GPU);
    CHECK(nvga_perf_pick_sensor(&in, &s) == NVGA_PERF_NO_SENSOR);
    /* the control, or the counts, failed */
    info_base(&in, 1, 1);
    in.sensor_target[0] = ok1(0, 0);
    in.target_type[0] = ok1(0, NVGA_PERF_THERM_TARGET_GPU);
    CHECK(nvga_perf_pick_sensor(&in, &s) == NVGA_PERF_OK && s == 0);
    in.status = 0x56;   /* NV_ERR_NOT_SUPPORTED */
    CHECK(nvga_perf_pick_sensor(&in, &s) == NVGA_PERF_RM);
    in.status = 0;
    in.sensors.executed = 0;
    CHECK(nvga_perf_pick_sensor(&in, &s) == NVGA_PERF_NOT_RUN);
    in.sensors = ok1(1, 0);
    in.targets.result = 1;
    CHECK(nvga_perf_pick_sensor(&in, &s) == NVGA_PERF_NOT_RUN);
    /* no sensors at all */
    info_base(&in, 0, 0);
    CHECK(nvga_perf_pick_sensor(&in, &s) == NVGA_PERF_NO_SENSOR);
}

/* ---- temperature ---- */

static struct nvga_perf_therm_read reading(uint32_t sensor, int32_t c)
{
    struct nvga_perf_therm_read r;
    memset(&r, 0, sizeof r);
    r.successful = 1;
    r.reading = ok1(sensor, (uint32_t) c);
    return r;
}

static void test_temp(void)
{
    struct nvga_perf_state s;
    nvga_perf_init(&s);
    /* nothing before the first read */
    const struct nvga_perf_kv *k = keys(&s, 0);
    for (uint32_t i = 0; i < NVGA_PERF_KEYS; i++)
        CHECK(k[i].present == 0 && k[i].key && strcmp(k[i].key, nvga_perf_key_name(i)) == 0);
    CHECK(s.temp_why == NVGA_PERF_NOT_OPEN && strcmp(nvga_perf_why_name(s.temp_why), "rm-not-open") == 0);
    int first = -1;
    struct nvga_perf_therm_read r = reading(2, 47);
    CHECK(nvga_perf_take_temp(&s, &r, 2, &first) == NVGA_PERF_OK && first == 0);
    k = keys(&s, 0);
    CHECK(k[NVGA_PERF_K_TEMP].present && k[NVGA_PERF_K_TEMP].value == 47 && k[NVGA_PERF_K_TEMP].bits == 32);
    CHECK(strcmp(k[NVGA_PERF_K_TEMP].key, "Temperature(C)") == 0 && strcmp(k[NVGA_PERF_K_TEMP].unit, "C") == 0);
    /* the limits of spec 09 §2.1: 1..125 published, 0, 126, negatives and 0xffffffff not */
    const int32_t good[] = { 1, 20, 100, 125 };
    for (unsigned i = 0; i < sizeof good / sizeof good[0]; i++) {
        r = reading(2, good[i]);
        CHECK(nvga_perf_take_temp(&s, &r, 2, NULL) == NVGA_PERF_OK);
        k = keys(&s, 0);
        CHECK(k[NVGA_PERF_K_TEMP].present && k[NVGA_PERF_K_TEMP].value == (uint64_t) good[i]);
    }
    const int32_t bad[] = { 0, 126, -1, -40, 1000, (int32_t) 0x7fffffff, (int32_t) 0x80000000u };
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        r = reading(2, 60);
        CHECK(nvga_perf_take_temp(&s, &r, 2, NULL) == NVGA_PERF_OK);
        r = reading(2, bad[i]);
        CHECK(nvga_perf_take_temp(&s, &r, 2, NULL) == NVGA_PERF_RANGE);
        CHECK(keys(&s, 0)[NVGA_PERF_K_TEMP].present == 0);   /* gone, not 0 and not the last value */
    }
    /* each kind of failure removes the key; only the first of a run is to be logged */
    r = reading(2, 50);
    CHECK(nvga_perf_take_temp(&s, &r, 2, &first) == NVGA_PERF_OK && first == 0);
    r.status = 0x65;   /* NV_ERR_TIMEOUT */
    CHECK(nvga_perf_take_temp(&s, &r, 2, &first) == NVGA_PERF_RM && first == 1);
    CHECK(keys(&s, 0)[NVGA_PERF_K_TEMP].present == 0);
    r = reading(2, 50);
    r.reading.executed = 0;
    CHECK(nvga_perf_take_temp(&s, &r, 2, &first) == NVGA_PERF_NOT_RUN && first == 0);
    r = reading(2, 50);
    r.reading.result = 0x1f;
    CHECK(nvga_perf_take_temp(&s, &r, 2, &first) == NVGA_PERF_NOT_RUN && first == 0);
    r = reading(2, 50);
    r.successful = 0;
    CHECK(nvga_perf_take_temp(&s, &r, 2, &first) == NVGA_PERF_NOT_RUN && first == 0);
    r = reading(3, 50);   /* the RM answered for another sensor */
    CHECK(nvga_perf_take_temp(&s, &r, 2, &first) == NVGA_PERF_MISMATCH && first == 0);
    CHECK(s.temp_fails == 5 && keys(&s, 0)[NVGA_PERF_K_TEMP].present == 0);
    /* a good read ends the run: the key is back with the new value, the next failure is logged again */
    r = reading(2, 51);
    CHECK(nvga_perf_take_temp(&s, &r, 2, &first) == NVGA_PERF_OK && first == 0 && s.temp_fails == 0);
    CHECK(keys(&s, 0)[NVGA_PERF_K_TEMP].value == 51);
    nvga_perf_temp_fail(&s, NVGA_PERF_NO_SENSOR, &first);
    CHECK(first == 1 && keys(&s, 0)[NVGA_PERF_K_TEMP].present == 0 && s.temp_why == NVGA_PERF_NO_SENSOR);
    nvga_perf_temp_fail(&s, NVGA_PERF_NO_SENSOR, &first);
    CHECK(first == 0);
    /* temperature does not age: spec 09 §2 limits only the utilization's age */
    r = reading(2, 64);
    CHECK(nvga_perf_take_temp(&s, &r, 2, NULL) == NVGA_PERF_OK);
    CHECK(keys(&s, 1000 * SEC)[NVGA_PERF_K_TEMP].present && KV[NVGA_PERF_K_TEMP].value == 64);
    CHECK(s.temp_reads == 27);
}

/* ---- utilization ---- */

static struct nvga_perf_util_raw U;
static void ring_clear(void) { memset(&U, 0, sizeof U); U.count = NVGA_PERF_RING; }
static void put(uint32_t i, uint64_t ts, uint32_t gr, uint32_t fb, uint32_t enc, uint32_t dec)
{
    U.s[i].ts_ns = ts, U.s[i].gr = gr, U.s[i].fb = fb, U.s[i].enc = enc, U.s[i].dec = dec;
}

static int util_keys(const struct nvga_perf_state *s, uint64_t now, uint64_t d, uint64_t c, uint64_t m, uint64_t e,
                     uint64_t v)
{
    const struct nvga_perf_kv *k = keys(s, now);
    for (uint32_t i = NVGA_PERF_K_DEVICE; i <= NVGA_PERF_K_VDEC; i++)
        if (!k[i].present || k[i].bits != 32 || strcmp(k[i].unit, "%"))
            return 0;
    return k[NVGA_PERF_K_DEVICE].value == d && k[NVGA_PERF_K_CORE].value == c && k[NVGA_PERF_K_MEMORY].value == m &&
           k[NVGA_PERF_K_VENC].value == e && k[NVGA_PERF_K_VDEC].value == v;
}

static int util_absent(const struct nvga_perf_state *s, uint64_t now)
{
    const struct nvga_perf_kv *k = keys(s, now);
    for (uint32_t i = NVGA_PERF_K_DEVICE; i <= NVGA_PERF_K_VDEC; i++)
        if (k[i].present)
            return 0;
    return 1;
}

static void test_util(void)
{
    struct nvga_perf_state s;
    nvga_perf_init(&s);
    int first = -1;
    const uint64_t T = 1000 * SEC, H = 77 * SEC;   /* firmware time, host time */

    /* one sample, ring not full (tracker 1): exactly that sample; (v + 50) / 100 */
    ring_clear();
    put(0, T, 4949, 50, 49, 10000);
    U.tracker = 1;
    CHECK(nvga_perf_take_util(&s, &U, H, &first) == NVGA_PERF_OK && first == 0 && s.util_n == 1);
    CHECK(util_keys(&s, H, 49, 49, 1, 0, 100));
    CHECK(strcmp(KV[NVGA_PERF_K_DEVICE].key, "Device Utilization %") == 0);
    CHECK(strcmp(KV[NVGA_PERF_K_CORE].key, "GPU Core Utilization %") == 0);
    CHECK(strcmp(KV[NVGA_PERF_K_MEMORY].key, "GPU Memory Utilization %") == 0);
    CHECK(strcmp(KV[NVGA_PERF_K_VENC].key, "GPU Video Engine Utilization %") == 0);
    CHECK(strcmp(KV[NVGA_PERF_K_VDEC].key, "GPU Video Decode Utilization %") == 0);
    /* rounding: 49 -> 0, 50 -> 1, 9949 -> 99, 9950 -> 100, 0 and 10000 */
    const uint32_t in[] = { 0, 49, 50, 149, 150, 9949, 9950, 10000 };
    const uint64_t outp[] = { 0, 0, 1, 1, 2, 99, 100, 100 };
    for (unsigned i = 0; i < sizeof in / sizeof in[0]; i++) {
        ring_clear();
        put(0, T + 1 + i, in[i], in[i], in[i], in[i]);
        U.tracker = 1;
        CHECK(nvga_perf_take_util(&s, &U, H, NULL) == NVGA_PERF_OK);
        CHECK(util_keys(&s, H, outp[i], outp[i], outp[i], outp[i], outp[i]));
    }

    /* the last second of samples is averaged; older ones and the zeroed rest of the ring are not */
    ring_clear();
    put(0, T + 10 * SEC - 1500 * MS, 9000, 9000, 9000, 9000);   /* 1.5 s before the newest: out */
    put(1, T + 10 * SEC - 1 * SEC, 8000, 8000, 8000, 8000);     /* exactly 1 s before: out */
    put(2, T + 10 * SEC - 900 * MS, 1000, 0, 100, 0);
    put(3, T + 10 * SEC - 500 * MS, 2000, 10, 200, 0);
    put(4, T + 10 * SEC, 3001, 20, 301, 0);
    U.tracker = 5;
    CHECK(nvga_perf_take_util(&s, &U, H + SEC, NULL) == NVGA_PERF_OK && s.util_n == 3);
    CHECK(s.gr == 2000 && s.fb == 10 && s.enc == 200 && s.dec == 0);
    CHECK(util_keys(&s, H + SEC, 20, 20, 0, 2, 0));

    /* full ring, newest just before tracker, wrapping round the end of the array */
    ring_clear();
    for (uint32_t i = 0; i < NVGA_PERF_RING; i++)   /* 100 ms apart, oldest at tracker = 10 */
        put((10 + i) % NVGA_PERF_RING, T + 20 * SEC + (uint64_t) i * 100 * MS, i < 62 ? 0 : 10000, 0, 0, 0);
    U.tracker = 10;
    CHECK(nvga_perf_take_util(&s, &U, H + 2 * SEC, NULL) == NVGA_PERF_OK);
    CHECK(s.util_n == 10 && s.gr == 10000);   /* the last 10 (indexes 71, 0..8, 9) are all 100 % */
    U.tracker = 0;   /* newest at index 71 */
    for (uint32_t i = 0; i < NVGA_PERF_RING; i++)
        put(i, T + 30 * SEC + (uint64_t) i * 100 * MS, i % 2 ? 10000 : 0, 0, 0, 0);
    CHECK(nvga_perf_take_util(&s, &U, H + 3 * SEC, NULL) == NVGA_PERF_OK && s.util_n == 10 && s.gr == 5000);
    CHECK(util_keys(&s, H + 3 * SEC, 50, 50, 0, 0, 0));

    /* stamps that go up again while going back (the old end of a ring being rewritten) stop the walk */
    ring_clear();
    put(0, T + 40 * SEC, 6000, 0, 0, 0);
    put(NVGA_PERF_RING - 1, T + 40 * SEC + 1, 10000, 0, 0, 0);
    U.tracker = 1;
    CHECK(nvga_perf_take_util(&s, &U, H + 4 * SEC, NULL) == NVGA_PERF_OK && s.util_n == 1 && s.gr == 6000);

    /* spec 09 §2.2: the same firmware stamp refreshes nothing; 5 s after it was new, the keys go */
    const uint64_t h0 = H + 4 * SEC;
    CHECK(nvga_perf_take_util(&s, &U, h0 + 1 * SEC, &first) == NVGA_PERF_SAME_STAMP && first == 0);
    CHECK(s.util_host_ns == h0 && util_keys(&s, h0 + 5 * SEC, 60, 60, 0, 0, 0));
    CHECK(util_absent(&s, h0 + 5 * SEC + 1));
    CHECK(strcmp(nvga_perf_why_name(s.util_why), "same-stamp") == 0);
    /* a new stamp brings them back */
    put(1, T + 41 * SEC, 7000, 0, 0, 0);
    U.tracker = 2;
    CHECK(nvga_perf_take_util(&s, &U, h0 + 6 * SEC, NULL) == NVGA_PERF_OK);
    CHECK(util_keys(&s, h0 + 6 * SEC, 70, 70, 0, 0, 0));
    /* a host time behind the sample's (never expected with continuous time): not fresh */
    CHECK(util_absent(&s, h0 + 6 * SEC - 1));

    /* a failed read takes all five away at once (spec 09 §2.2: not valid -> withdraw) */
    U.status = 0x56;
    CHECK(nvga_perf_take_util(&s, &U, h0 + 7 * SEC, &first) == NVGA_PERF_RM && first == 1);
    CHECK(util_absent(&s, h0 + 7 * SEC));
    /* and an answer coming back with the same old stamp afterwards does not look alive */
    U.status = 0;
    CHECK(nvga_perf_take_util(&s, &U, h0 + 8 * SEC, &first) == NVGA_PERF_SAME_STAMP && first == 0);
    CHECK(s.util_host_ns == h0 + 6 * SEC && util_keys(&s, h0 + 8 * SEC, 70, 70, 0, 0, 0));
    CHECK(util_absent(&s, h0 + 11 * SEC + 1));

    /* above 10000 in any engine of the window: not valid, all five go, nothing of it is kept */
    const uint32_t eng[4][4] = { { 10001, 0, 0, 0 }, { 0, 10001, 0, 0 }, { 0, 0, 10001, 0 }, { 0, 0, 0, 0xffffffffu } };
    for (unsigned j = 0; j < 4; j++) {
        ring_clear();
        put(0, T + 50 * SEC + j * SEC, 100, 100, 100, 100);
        U.tracker = 1;
        CHECK(nvga_perf_take_util(&s, &U, h0 + 9 * SEC, NULL) == NVGA_PERF_OK);
        put(1, T + 50 * SEC + j * SEC + 100 * MS, eng[j][0], eng[j][1], eng[j][2], eng[j][3]);
        U.tracker = 2;
        CHECK(nvga_perf_take_util(&s, &U, h0 + 9 * SEC, NULL) == NVGA_PERF_RANGE);
        CHECK(util_absent(&s, h0 + 9 * SEC) && s.gr == 100);
        /* an older sample over 10000 inside the window spoils it too */
        ring_clear();
        put(0, T + 60 * SEC + j * SEC, eng[j][0], eng[j][1], eng[j][2], eng[j][3]);
        put(1, T + 60 * SEC + j * SEC + 100 * MS, 0, 0, 0, 0);
        U.tracker = 2;
        CHECK(nvga_perf_take_util(&s, &U, h0 + 9 * SEC, NULL) == NVGA_PERF_RANGE);
    }

    /* no sample yet (time stamp 0), tracker or count outside the ring */
    ring_clear();
    U.tracker = 0;
    CHECK(nvga_perf_take_util(&s, &U, h0, NULL) == NVGA_PERF_NO_SAMPLE && util_absent(&s, h0));
    put(5, T, 1, 1, 1, 1);
    U.tracker = 5;   /* the one before tracker is empty */
    CHECK(nvga_perf_take_util(&s, &U, h0, NULL) == NVGA_PERF_NO_SAMPLE);
    U.tracker = NVGA_PERF_RING;
    CHECK(nvga_perf_take_util(&s, &U, h0, NULL) == NVGA_PERF_BAD_RING);
    U.tracker = 6;
    U.count = NVGA_PERF_RING + 1;
    CHECK(nvga_perf_take_util(&s, &U, h0, NULL) == NVGA_PERF_BAD_RING);
    U.count = 3;
    CHECK(nvga_perf_take_util(&s, &U, h0, NULL) == NVGA_PERF_OK && util_keys(&s, h0, 0, 0, 0, 0, 0));
    /* the GSP's tracker in bytes (K1: count 0, tracker 3880 = slot 5 of 776-byte samples): the slot it names */
    ring_clear();
    put(4, T + 10 * SEC, 2500, 0, 0, 0);
    U.count = 0; U.sample_bytes = 776; U.tracker = 5 * 776;
    CHECK(nvga_perf_take_util(&s, &U, h0 + 10 * SEC, NULL) == NVGA_PERF_OK && util_keys(&s, h0 + 10 * SEC, 25, 25, 0, 0, 0));
    U.tracker = 5 * 776 + 4;   /* not a whole sample */
    CHECK(nvga_perf_take_util(&s, &U, h0 + 10 * SEC, NULL) == NVGA_PERF_BAD_RING);
    U.tracker = NVGA_PERF_RING * 776;   /* past the ring */
    CHECK(nvga_perf_take_util(&s, &U, h0 + 10 * SEC, NULL) == NVGA_PERF_BAD_RING);
    U.sample_bytes = 0;
}

/* ---- VRAM ---- */

static struct nvga_perf_fb_raw fb(uint32_t total, uint32_t heap, uint32_t free_kib)
{
    struct nvga_perf_fb_raw r;
    memset(&r, 0, sizeof r);
    r.index[0] = NVGA_PERF_FB_INDEX_TOTAL_RAM_SIZE, r.kib[0] = total;
    r.index[1] = NVGA_PERF_FB_INDEX_HEAP_SIZE, r.kib[1] = heap;
    r.index[2] = NVGA_PERF_FB_INDEX_HEAP_FREE, r.kib[2] = free_kib;
    return r;
}

static void test_vram(void)
{
    struct nvga_perf_state s;
    nvga_perf_init(&s);
    int first = -1;
    /* 8 GiB card, 7.5 GiB heap, 6 GiB free */
    struct nvga_perf_fb_raw r = fb(8u << 20, 7680u << 10, 6u << 20);
    CHECK(nvga_perf_take_fb(&s, &r, &first) == NVGA_PERF_OK && first == 0);
    const struct nvga_perf_kv *k = keys(&s, 0);
    CHECK(k[NVGA_PERF_K_VRAM_USED].present && k[NVGA_PERF_K_VRAM_USED].value == 1536ull << 20);
    CHECK(k[NVGA_PERF_K_VRAM_FREE].present && k[NVGA_PERF_K_VRAM_FREE].value == 6ull << 30);
    CHECK(k[NVGA_PERF_K_VRAM_USED].bits == 64 && strcmp(k[NVGA_PERF_K_VRAM_USED].unit, "bytes") == 0);
    CHECK(strcmp(k[NVGA_PERF_K_VRAM_USED].key, "vramUsedBytes") == 0 && strcmp(k[NVGA_PERF_K_VRAM_FREE].key, "vramFreeBytes") == 0);
    /* the largest values in KiB fit 64-bit bytes */
    r = fb(0xffffffffu, 0xffffffffu, 0);
    CHECK(nvga_perf_take_fb(&s, &r, NULL) == NVGA_PERF_OK && keys(&s, 0)[NVGA_PERF_K_VRAM_USED].value == 0xffffffffull << 10);
    /* edges: everything free, nothing free */
    r = fb(100, 100, 100);
    CHECK(nvga_perf_take_fb(&s, &r, NULL) == NVGA_PERF_OK && keys(&s, 0)[NVGA_PERF_K_VRAM_USED].value == 0);
    r = fb(100, 100, 0);
    CHECK(nvga_perf_take_fb(&s, &r, NULL) == NVGA_PERF_OK && keys(&s, 0)[NVGA_PERF_K_VRAM_FREE].value == 0);
    /* impossible answers: both keys go */
    const uint32_t bad[][3] = { { 0, 0, 0 }, { 100, 0, 0 }, { 0, 100, 0 }, { 100, 101, 0 }, { 100, 100, 101 } };
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        r = fb(100, 90, 10);
        CHECK(nvga_perf_take_fb(&s, &r, NULL) == NVGA_PERF_OK);
        r = fb(bad[i][0], bad[i][1], bad[i][2]);
        CHECK(nvga_perf_take_fb(&s, &r, NULL) == NVGA_PERF_RANGE);
        k = keys(&s, 0);
        CHECK(!k[NVGA_PERF_K_VRAM_USED].present && !k[NVGA_PERF_K_VRAM_FREE].present);
    }
    /* an entry whose index the RM changed, or the control failing */
    r = fb(100, 90, 10);
    CHECK(nvga_perf_take_fb(&s, &r, NULL) == NVGA_PERF_OK);
    for (unsigned i = 0; i < NVGA_PERF_FB_N; i++) {
        r = fb(100, 90, 10);
        r.index[i] = 0x7;   /* RAM_SIZE */
        CHECK(nvga_perf_take_fb(&s, &r, &first) == NVGA_PERF_MISMATCH && first == (i == 0));
    }
    r = fb(100, 90, 10);
    r.status = 0x1f;
    CHECK(nvga_perf_take_fb(&s, &r, &first) == NVGA_PERF_RM && first == 0 && !keys(&s, 0)[NVGA_PERF_K_VRAM_FREE].present);
    r = fb(100, 90, 10);
    CHECK(nvga_perf_take_fb(&s, &r, &first) == NVGA_PERF_OK && first == 0 && keys(&s, 0)[NVGA_PERF_K_VRAM_FREE].value == 10240);
    /* VRAM does not age either */
    CHECK(keys(&s, 999 * SEC)[NVGA_PERF_K_VRAM_FREE].present);
}

/* ---- the whole set, and forgetting ---- */

static void test_all(void)
{
    struct nvga_perf_state s;
    nvga_perf_init(&s);
    struct nvga_perf_therm_read t = reading(0, 45);
    struct nvga_perf_fb_raw f = fb(8u << 20, 8000000u, 7000000u);
    ring_clear();
    put(0, 5 * SEC, 2500, 1200, 0, 300);
    U.tracker = 1;
    CHECK(nvga_perf_take_temp(&s, &t, 0, NULL) == NVGA_PERF_OK);
    CHECK(nvga_perf_take_util(&s, &U, 10 * SEC, NULL) == NVGA_PERF_OK);
    CHECK(nvga_perf_take_fb(&s, &f, NULL) == NVGA_PERF_OK);
    const struct nvga_perf_kv *k = keys(&s, 11 * SEC);
    unsigned present = 0;
    for (uint32_t i = 0; i < NVGA_PERF_KEYS; i++)
        present += k[i].present;
    CHECK(present == NVGA_PERF_KEYS);
    CHECK(k[NVGA_PERF_K_TEMP].value == 45 && k[NVGA_PERF_K_DEVICE].value == 25 && k[NVGA_PERF_K_CORE].value == 25);
    CHECK(k[NVGA_PERF_K_MEMORY].value == 12 && k[NVGA_PERF_K_VENC].value == 0 && k[NVGA_PERF_K_VDEC].value == 3);
    CHECK(k[NVGA_PERF_K_VRAM_USED].value == 1000000ull * 1024 && k[NVGA_PERF_K_VRAM_FREE].value == 7000000ull * 1024);
    /* only utilization ages */
    k = keys(&s, 16 * SEC);
    CHECK(k[NVGA_PERF_K_TEMP].present && !k[NVGA_PERF_K_DEVICE].present && k[NVGA_PERF_K_VRAM_USED].present);
    t.status = 0x65;
    int first = -1;
    CHECK(nvga_perf_take_temp(&s, &t, 0, &first) == NVGA_PERF_RM && first == 1 && s.temp_fails == 1);
    nvga_perf_forget(&s, NVGA_PERF_NOT_OPEN);
    CHECK(s.temp_fails == 0 && s.util_fails == 0 && s.vram_fails == 0 && s.util_why == NVGA_PERF_NOT_OPEN);
    CHECK(nvga_perf_take_temp(&s, &t, 0, &first) == NVGA_PERF_RM && first == 1);   /* logged again after a forget */
    k = keys(&s, 11 * SEC);
    present = 0;
    for (uint32_t i = 0; i < NVGA_PERF_KEYS; i++)
        present += k[i].present;
    CHECK(present == 0);
    CHECK(nvga_perf_key_name(NVGA_PERF_KEYS) == NULL && strcmp(nvga_perf_why_name(99), "?") == 0);
    for (uint32_t w = 0; w <= NVGA_PERF_NOT_OPEN; w++)
        CHECK(strcmp(nvga_perf_why_name(w), "?") != 0);
}

static void test_pace(void)
{
    struct nvga_perf_pace p;
    const uint64_t SC = 1000000000ull, MI = 1000000ull;
    nvga_perf_pace_init(&p);
    CHECK(nvga_perf_pace_due(&p, 0) == 1 && nvga_perf_pace_due(&p, 5 * SC) == 1);
    CHECK(nvga_perf_pace_after(&p, 10 * SC, 10 * SC + 40 * MI) == 0 && p.slow_in_row == 0);       /* fast: nothing changes */
    CHECK(nvga_perf_pace_after(&p, 10 * SC, 10 * SC + NVGA_PERF_HANG_NS) == 0);                   /* exactly the limit is fast */
    CHECK(nvga_perf_pace_after(&p, 20 * SC, 20 * SC + 700 * MI) == 1 && p.slow_in_row == 1 && p.slow_reads == 1);
    CHECK(nvga_perf_pace_due(&p, 21 * SC) == 0 && p.skipped == 1);                              /* paused 20 s after the end */
    CHECK(nvga_perf_pace_due(&p, 20 * SC + 700 * MI + NVGA_PERF_BACKOFF_NS - 1) == 0);
    CHECK(nvga_perf_pace_due(&p, 20 * SC + 700 * MI + NVGA_PERF_BACKOFF_NS) == 1);              /* over: reads again */
    CHECK(nvga_perf_pace_after(&p, 50 * SC, 50 * SC + 20 * MI) == 0 && p.slow_in_row == 0);       /* a fast read ends the run */
    CHECK(nvga_perf_pace_after(&p, 60 * SC, 61 * SC) == 1 && nvga_perf_pace_after(&p, 90 * SC, 91 * SC) == 1);
    CHECK(p.stopped == 0 && p.slow_in_row == 2);
    CHECK(nvga_perf_pace_after(&p, 120 * SC, 124 * SC) == 1 && p.stopped == 1);                  /* third in a row: stop */
    CHECK(nvga_perf_pace_due(&p, 1000 * SC) == 0);                                              /* stopped for the boot */
    CHECK(nvga_perf_pace_after(&p, 5 * SC, 4 * SC) == 0);                                        /* a clock step back is not slow */
    nvga_perf_pace_init(&p);
    CHECK(p.stopped == 0 && p.not_before_ns == 0 && nvga_perf_pace_due(&p, 0) == 1);
}

int main(void)
{
    test_pace();
    test_pick();
    test_temp();
    test_util();
    test_vram();
    test_all();
    printf("test_nvga_fam_perf: %d/%d\n", checks - failures, checks);
    return failures != 0;
}
