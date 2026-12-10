/* NVGSel core: which GPU is the primary one, in what order a program sees the GPUs, and why. Pure policy, no IOKit and no
 * NVIDIA headers: the kexts and the Metal frontal feed it a census of the GPUs and publish its answer; it moves nothing.
 * Designed for the cases the single-GPU target never meets (iGPU + NVIDIA, NVIDIA + AMD, a GPU with no monitor), so every
 * rule is exercised by host tests rather than by the one card on the test machine. */
#ifndef NVGSEL_CORE_H
#define NVGSEL_CORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NVGSEL_MAX_GPUS 8u
#define NVGSEL_NO_FORCE 0xffffffffu
#define NVGSEL_HOLD     3u          /* evaluations a better candidate must win in a row before the primary changes */
#define NVGSEL_LOG_N    32u

/* One GPU of the census. pci_loc = bus << 8 | device << 3 | function. */
struct nvgsel_gpu {
    uint64_t id;                    /* registry entry id of its accelerator (what MTLDevice.registryID shows) */
    uint32_t pci_loc;
    uint16_t vendor;
    uint8_t  ours;                  /* driven by this stack (NVGRM/NVGA/NVGMetal) */
    uint8_t  integrated;            /* shares memory with the CPU: Metal "low power" */
    uint8_t  removable;             /* eGPU */
    uint8_t  boot_display;          /* the firmware console (GOP / vtFb) is on this GPU */
    uint8_t  heads_connected;       /* heads with a monitor lit or lightable right now */
    uint8_t  online;                /* the driver is up (an offline GPU is never primary) */
};

enum nvgsel_why {
    NVGSEL_WHY_NONE = 0,            /* no GPU online */
    NVGSEL_WHY_FORCED,              /* boot-arg / user choice, and that GPU is online */
    NVGSEL_WHY_KEPT,                /* the previous primary is still the best, or the challenger has not held long enough */
    NVGSEL_WHY_BOOT_DISPLAY,
    NVGSEL_WHY_MOST_HEADS,
    NVGSEL_WHY_DISCRETE,
    NVGSEL_WHY_LOWEST_LOC,
    NVGSEL_WHY_RECOVERY,            /* the primary lost every monitor and another GPU has one: switched at once */
    NVGSEL_WHY_ONLY,
};
const char *nvgsel_why_name(enum nvgsel_why w);

struct nvgsel_policy {
    uint32_t forced_pci;            /* NVGSEL_NO_FORCE for auto */
    int8_t   prefer_integrated;     /* auto mode, tie-break: 1 integrated first, 0 discrete first (default 0) */
};

/* "auto", "discrete", "integrated", "pci=<bus>:<dev>.<fn>" (hex) or "<bus>:<dev>.<fn>". NULL or "" = auto. Returns 0 ok, -1 bad. */
int nvgsel_policy_parse(const char *s, struct nvgsel_policy *out);

struct nvgsel_state {
    uint32_t primary_pci;           /* NVGSEL_NO_FORCE: none yet */
    uint32_t challenger_pci;
    uint32_t challenger_n;
};

struct nvgsel_result {
    int      primary;               /* index into the census, -1 none */
    enum nvgsel_why why;
    uint8_t  n;
    uint8_t  order[NVGSEL_MAX_GPUS];   /* census indexes, the order a program lists them (primary first) */
    uint8_t  headless[NVGSEL_MAX_GPUS];/* no monitor on it */
    uint8_t  low_power[NVGSEL_MAX_GPUS];
};

void nvgsel_state_init(struct nvgsel_state *st);

/* Evaluates the census. With st non-NULL the previous primary is kept unless it lost every monitor while another GPU has
 * one (recovery, at once), the forced GPU changed, or the same challenger won NVGSEL_HOLD evaluations in a row: a monitor
 * replug does not make the primary flap. st NULL = stateless (first evaluation). */
void nvgsel_evaluate(struct nvgsel_state *st, const struct nvgsel_gpu *g, unsigned n, const struct nvgsel_policy *pol,
                     struct nvgsel_result *r);

/* What a program asked for. */
enum nvgsel_req_kind {
    NVGSEL_REQ_DEFAULT = 0,         /* MTLCreateSystemDefaultDevice: the primary */
    NVGSEL_REQ_LOW_POWER,           /* preferred device is low power: an integrated GPU if any, else the primary */
    NVGSEL_REQ_HIGH_PERF,           /* a discrete GPU, the primary when it is one */
    NVGSEL_REQ_ID,                  /* a registry id the program already holds */
    NVGSEL_REQ_NOT_HEADLESS,        /* a GPU with a monitor (a display-bound app) */
};
/* Census index granted, -1 when nothing can serve it (NVGSEL_REQ_ID not in the census, or no GPU online). */
int nvgsel_resolve(const struct nvgsel_gpu *g, const struct nvgsel_result *r, enum nvgsel_req_kind k, uint64_t id);

/* ---- the per-process selection log ------------------------------------------------------------------------- */
struct nvgsel_log_entry {
    uint32_t seq, pid;
    uint8_t  kind, granted_ours;    /* granted_ours: 0/1; 2 = none granted */
    uint64_t granted_id;
    char     proc[24];
};
struct nvgsel_log {
    struct nvgsel_log_entry e[NVGSEL_LOG_N];
    uint32_t seq;                   /* entries ever added */
};
void nvgsel_log_init(struct nvgsel_log *l);
void nvgsel_log_add(struct nvgsel_log *l, uint32_t pid, const char *proc, enum nvgsel_req_kind k, const struct nvgsel_gpu *granted);
/* Newest first, at most max entries as "pid:name:kind>0xID/ours;..." into buf, NUL terminated; returns the length. */
size_t nvgsel_log_describe(const struct nvgsel_log *l, unsigned max, char *buf, size_t n);

/* One line for the registry: "primary=0x100(ok:boot-display) 0x100:primary,screen 0x200:integrated,headless". */
size_t nvgsel_describe(const struct nvgsel_gpu *g, const struct nvgsel_result *r, char *buf, size_t n);

#ifdef __cplusplus
}
#endif

#endif
