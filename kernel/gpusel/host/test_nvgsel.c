#include "nvgsel_core.h"

#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define LOC(b, d, f) ((uint32_t)(((b) << 8) | ((d) << 3) | (f)))

static struct nvgsel_gpu mk(uint64_t id, uint32_t loc, int ours, int integ, int boot, int heads)
{
    struct nvgsel_gpu g;
    memset(&g, 0, sizeof g);
    g.id = id; g.pci_loc = loc; g.ours = (uint8_t)ours; g.integrated = (uint8_t)integ; g.boot_display = (uint8_t)boot;
    g.heads_connected = (uint8_t)heads; g.online = 1; g.vendor = ours ? 0x10de : 0x8086;
    return g;
}

static void t_parse(void)
{
    struct nvgsel_policy p;
    CHECK(nvgsel_policy_parse(NULL, &p) == 0 && p.forced_pci == NVGSEL_NO_FORCE && !p.prefer_integrated);
    CHECK(nvgsel_policy_parse("auto", &p) == 0 && p.forced_pci == NVGSEL_NO_FORCE);
    CHECK(nvgsel_policy_parse("integrated", &p) == 0 && p.prefer_integrated == 1);
    CHECK(nvgsel_policy_parse("discrete", &p) == 0 && p.prefer_integrated == 0);
    CHECK(nvgsel_policy_parse("pci=01:00.0", &p) == 0 && p.forced_pci == LOC(1, 0, 0));
    CHECK(nvgsel_policy_parse("0a:1f.7", &p) == 0 && p.forced_pci == LOC(0xa, 0x1f, 7));
    CHECK(nvgsel_policy_parse("1:0.0", &p) == 0 && p.forced_pci == LOC(1, 0, 0));
    CHECK(nvgsel_policy_parse("01:20.0", &p) == -1);       /* device 0x20 does not exist */
    CHECK(nvgsel_policy_parse("01:00.8", &p) == -1);
    CHECK(nvgsel_policy_parse("01:00.0x", &p) == -1);
    CHECK(nvgsel_policy_parse("nvidia", &p) == -1);
    CHECK(nvgsel_policy_parse("auto", NULL) == -1);
}

static void t_single(void)
{
    struct nvgsel_gpu g[1] = { mk(0x100, LOC(1, 0, 0), 1, 0, 1, 1) };
    struct nvgsel_result r; struct nvgsel_state st;
    char line[200];

    nvgsel_state_init(&st);
    nvgsel_evaluate(&st, g, 1, NULL, &r);
    CHECK(r.primary == 0 && r.why == NVGSEL_WHY_ONLY && r.n == 1 && r.order[0] == 0 && !r.headless[0] && !r.low_power[0]);
    CHECK(nvgsel_resolve(g, &r, NVGSEL_REQ_DEFAULT, 0) == 0 && nvgsel_resolve(g, &r, NVGSEL_REQ_LOW_POWER, 0) == 0);
    CHECK(nvgsel_resolve(g, &r, NVGSEL_REQ_ID, 0x100) == 0 && nvgsel_resolve(g, &r, NVGSEL_REQ_ID, 0x999) == -1);
    nvgsel_describe(g, &r, line, sizeof line);
    CHECK(strcmp(line, "primary=0x100(only) 0x100:primary,screen") == 0);
    /* no GPU online */
    g[0].online = 0;
    nvgsel_evaluate(&st, g, 1, NULL, &r);
    CHECK(r.primary == -1 && r.why == NVGSEL_WHY_NONE && nvgsel_resolve(g, &r, NVGSEL_REQ_DEFAULT, 0) == -1);
    nvgsel_describe(g, &r, line, sizeof line);
    CHECK(strcmp(line, "primary=none(none) 0x100:offline") == 0);
    nvgsel_evaluate(NULL, g, 0, NULL, &r);
    CHECK(r.primary == -1 && r.n == 0);
}

static void t_auto_rules(void)
{
    struct nvgsel_gpu g[3];
    struct nvgsel_result r;

    /* boot display beats everything */
    g[0] = mk(0x1, LOC(0, 2, 0), 0, 1, 1, 0); g[1] = mk(0x2, LOC(1, 0, 0), 1, 0, 0, 2);
    nvgsel_evaluate(NULL, g, 2, NULL, &r);
    CHECK(r.primary == 0 && r.why == NVGSEL_WHY_BOOT_DISPLAY && r.order[1] == 1 && r.headless[0] && !r.headless[1]);
    /* no boot display: more monitors */
    g[0].boot_display = 0; g[0].heads_connected = 1;
    nvgsel_evaluate(NULL, g, 2, NULL, &r);
    CHECK(r.primary == 1 && r.why == NVGSEL_WHY_MOST_HEADS);
    /* same monitors: discrete over integrated, integrated when the policy says */
    g[0].heads_connected = 2;
    nvgsel_evaluate(NULL, g, 2, NULL, &r);
    CHECK(r.primary == 1 && r.why == NVGSEL_WHY_DISCRETE);
    struct nvgsel_policy pol; nvgsel_policy_parse("integrated", &pol);
    nvgsel_evaluate(NULL, g, 2, &pol, &r);
    CHECK(r.primary == 0 && r.why == NVGSEL_WHY_DISCRETE);
    /* two discrete cards, same everything: lowest location */
    g[0] = mk(0x1, LOC(3, 0, 0), 1, 0, 0, 1); g[1] = mk(0x2, LOC(1, 0, 0), 0, 0, 0, 1);
    nvgsel_evaluate(NULL, g, 2, NULL, &r);
    CHECK(r.primary == 1 && r.why == NVGSEL_WHY_LOWEST_LOC && r.order[0] == 1 && r.order[1] == 0);
    /* an offline GPU is never primary and is listed last */
    g[1].online = 0;
    g[2] = mk(0x3, LOC(5, 0, 0), 0, 0, 0, 0);
    nvgsel_evaluate(NULL, g, 3, NULL, &r);
    CHECK(r.primary == 0 && r.order[0] == 0 && r.order[1] == 2 && r.order[2] == 1);
    /* more than the maximum: ignored beyond it */
    struct nvgsel_gpu many[12];
    for (unsigned i = 0; i < 12; i++) many[i] = mk(i + 1, LOC(i + 1, 0, 0), 0, 0, 0, 0);
    nvgsel_evaluate(NULL, many, 12, NULL, &r);
    CHECK(r.n == NVGSEL_MAX_GPUS && r.primary == 0);
}

static void t_forced(void)
{
    struct nvgsel_gpu g[2] = { mk(0x1, LOC(0, 2, 0), 0, 1, 1, 1), mk(0x2, LOC(1, 0, 0), 1, 0, 0, 0) };
    struct nvgsel_result r; struct nvgsel_state st; struct nvgsel_policy pol;

    nvgsel_state_init(&st);
    nvgsel_policy_parse("pci=01:00.0", &pol);
    nvgsel_evaluate(&st, g, 2, &pol, &r);
    CHECK(r.primary == 1 && r.why == NVGSEL_WHY_FORCED && r.headless[1]);       /* forced even with no monitor */
    g[1].online = 0;                                                             /* the forced GPU is down: auto */
    nvgsel_evaluate(&st, g, 2, &pol, &r);
    CHECK(r.primary == 0 && r.why != NVGSEL_WHY_FORCED);
    nvgsel_policy_parse("pci=09:00.0", &pol);                                    /* not in the census */
    nvgsel_evaluate(&st, g, 2, &pol, &r);
    CHECK(r.primary == 0);
}

static void t_sticky(void)
{
    struct nvgsel_gpu g[2] = { mk(0x1, LOC(0, 2, 0), 0, 1, 0, 1), mk(0x2, LOC(1, 0, 0), 1, 0, 0, 1) };
    struct nvgsel_result r; struct nvgsel_state st;

    nvgsel_state_init(&st);
    nvgsel_evaluate(&st, g, 2, NULL, &r);
    CHECK(r.primary == 1 && r.why == NVGSEL_WHY_DISCRETE);
    /* the integrated GPU gets a second monitor: it wins by monitors, but only after NVGSEL_HOLD evaluations */
    g[0].heads_connected = 2;
    nvgsel_evaluate(&st, g, 2, NULL, &r); CHECK(r.primary == 1 && r.why == NVGSEL_WHY_KEPT);
    nvgsel_evaluate(&st, g, 2, NULL, &r); CHECK(r.primary == 1 && r.why == NVGSEL_WHY_KEPT);
    nvgsel_evaluate(&st, g, 2, NULL, &r); CHECK(r.primary == 0 && r.why == NVGSEL_WHY_MOST_HEADS);
    nvgsel_evaluate(&st, g, 2, NULL, &r); CHECK(r.primary == 0);
    /* a flap resets the count: challenger gone for one evaluation */
    g[0].heads_connected = 0; g[1].heads_connected = 2;
    nvgsel_evaluate(&st, g, 2, NULL, &r);
    CHECK(r.primary == 1 && r.why == NVGSEL_WHY_RECOVERY);                      /* the primary lost every monitor: at once */
    /* recovery does not apply while the primary still has a monitor */
    g[0].heads_connected = 1; g[1].heads_connected = 1;
    nvgsel_evaluate(&st, g, 2, NULL, &r); CHECK(r.primary == 1);
    g[0].heads_connected = 3;
    nvgsel_evaluate(&st, g, 2, NULL, &r); CHECK(r.primary == 1 && r.why == NVGSEL_WHY_KEPT);
    g[0].heads_connected = 1;                                                    /* challenger lost its edge */
    nvgsel_evaluate(&st, g, 2, NULL, &r); CHECK(r.primary == 1);
    g[0].heads_connected = 3;
    nvgsel_evaluate(&st, g, 2, NULL, &r); CHECK(r.primary == 1 && r.why == NVGSEL_WHY_KEPT);   /* count restarted */
    nvgsel_evaluate(&st, g, 2, NULL, &r); CHECK(r.primary == 1 && r.why == NVGSEL_WHY_KEPT);
    nvgsel_evaluate(&st, g, 2, NULL, &r); CHECK(r.primary == 0);
    /* the primary goes offline: switch at once, nothing to keep */
    g[0].online = 0;
    nvgsel_evaluate(&st, g, 2, NULL, &r); CHECK(r.primary == 1 && r.why == NVGSEL_WHY_ONLY);
}

static void t_resolve_and_log(void)
{
    struct nvgsel_gpu g[3] = { mk(0x1, LOC(0, 2, 0), 0, 1, 0, 0), mk(0x2, LOC(1, 0, 0), 1, 0, 1, 1), mk(0x3, LOC(2, 0, 0), 0, 0, 0, 0) };
    struct nvgsel_result r; struct nvgsel_log l; char line[300];

    nvgsel_evaluate(NULL, g, 3, NULL, &r);
    CHECK(r.primary == 1);
    CHECK(nvgsel_resolve(g, &r, NVGSEL_REQ_DEFAULT, 0) == 1);
    CHECK(nvgsel_resolve(g, &r, NVGSEL_REQ_LOW_POWER, 0) == 0);          /* the integrated GPU, even headless */
    CHECK(nvgsel_resolve(g, &r, NVGSEL_REQ_HIGH_PERF, 0) == 1);          /* primary is discrete */
    CHECK(nvgsel_resolve(g, &r, NVGSEL_REQ_NOT_HEADLESS, 0) == 1);
    CHECK(nvgsel_resolve(g, &r, NVGSEL_REQ_ID, 0x3) == 2 && nvgsel_resolve(g, &r, NVGSEL_REQ_ID, 0x4) == -1);
    g[2].online = 0;
    nvgsel_evaluate(NULL, g, 3, NULL, &r);
    CHECK(nvgsel_resolve(g, &r, NVGSEL_REQ_ID, 0x3) == -1);              /* offline GPU cannot be named */
    g[1].online = 0;
    nvgsel_evaluate(NULL, g, 3, NULL, &r);
    CHECK(r.primary == 0 && nvgsel_resolve(g, &r, NVGSEL_REQ_HIGH_PERF, 0) == 0);   /* no discrete left: the primary */
    nvgsel_describe(g, &r, line, sizeof line);
    CHECK(strcmp(line, "primary=0x1(only) 0x1:primary,headless,integrated 0x2:offline 0x3:offline") == 0);

    nvgsel_log_init(&l);
    CHECK(nvgsel_log_describe(&l, 5, line, sizeof line) == 0 && line[0] == 0);
    nvgsel_log_add(&l, 100, "Safari", NVGSEL_REQ_DEFAULT, &g[1]);
    nvgsel_log_add(&l, 101, "a-very-long-process-name-here", NVGSEL_REQ_LOW_POWER, &g[0]);
    nvgsel_log_add(&l, 7, "x", NVGSEL_REQ_ID, NULL);
    nvgsel_log_describe(&l, 2, line, sizeof line);
    CHECK(strcmp(line, "7:x:id>none;101:a-very-long-process-nam:low-power>0x1/other") == 0);
    for (unsigned i = 0; i < 40; i++) nvgsel_log_add(&l, i, "p", NVGSEL_REQ_DEFAULT, &g[1]);
    nvgsel_log_describe(&l, 100, line, 20);
    CHECK(strlen(line) == 19);                                           /* truncated, terminated */
    nvgsel_log_describe(&l, 100, line, sizeof line);
    unsigned semis = 0; for (char *c = line; *c; c++) semis += *c == ';';
    CHECK(semis <= NVGSEL_LOG_N - 1 && l.seq == 43);
    CHECK(strncmp(line, "39:p:default>0x2/ours;38:", 25) == 0);
}

int main(void)
{
    t_parse(); t_single(); t_auto_rules(); t_forced(); t_sticky(); t_resolve_and_log();
    printf("nvgsel: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
