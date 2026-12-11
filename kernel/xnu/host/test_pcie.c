/* Host test of nvxnu_pcie.h and nvxnu_rtd3.h: the same code the kext uses, with fixtures from the specifications. */
#include <stdio.h>
#include <string.h>
#include "nvxnu_pcie.h"
#include "nvxnu_rtd3.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

/* link: Gen4 x16 card in a Gen3 x8 slot */
static void test_link(void)
{
    struct nvxnu_pcie_link l;
    char t[160];
    nvxnu_pcie_link_decode(4u | (16u << 4), 3u | (8u << 4), &l);
    CHECK(l.max_speed == 4 && l.max_width == 16 && l.cur_speed == 3 && l.cur_width == 8);
    CHECK(nvxnu_pcie_link_narrow(&l));
    nvxnu_pcie_link_text(t, sizeof t, &l);
    CHECK(strstr(t, "x8 8.0 GT/s") && strstr(t, "x16 16.0 GT/s") && strstr(t, "below capability"));
    nvxnu_pcie_link_decode(4u | (16u << 4), 4u | (16u << 4), &l);
    CHECK(!nvxnu_pcie_link_narrow(&l));
    nvxnu_pcie_link_text(t, sizeof t, &l);
    CHECK(!strstr(t, "below"));
    CHECK(nvxnu_pcie_gts10(1) == 25 && nvxnu_pcie_gts10(5) == 320 && nvxnu_pcie_gts10(6) == 640 && nvxnu_pcie_gts10(9) == 0);
}

static struct nvxnu_aspm_end end(uint32_t devcap_l1, uint32_t support, uint32_t exit_code, uint32_t ctl)
{
    struct nvxnu_aspm_end e;
    e.present = 1;
    e.devcap = devcap_l1 << 9;
    e.lnkcap = (support << 10) | (exit_code << 15);
    e.lnkctl = ctl;
    return e;
}

static void test_aspm(void)
{
    uint32_t ec = 0, uc = 0;
    struct nvxnu_aspm_end ep = end(7, 3, 2, 0x40), up = end(0, 2, 3, 0x1);   /* up: L1 only, exits in 4-8 us */
    CHECK(nvxnu_aspm_plan(&ep, &up, &ec, &uc) == NVXNU_ASPM_ENABLE);
    CHECK(ec == (0x40u | 2u) && uc == (0x1u | 2u));                /* other bits kept, L0s untouched */
    CHECK(nvxnu_aspm_plan(NULL, &up, &ec, &uc) == NVXNU_ASPM_NO_CAP);
    { struct nvxnu_aspm_end x = ep; x.present = 0; CHECK(nvxnu_aspm_plan(&x, &up, &ec, &uc) == NVXNU_ASPM_NO_CAP); }
    { struct nvxnu_aspm_end x = ep; x.lnkcap &= ~(2u << 10); CHECK(nvxnu_aspm_plan(&x, &up, &ec, &uc) == NVXNU_ASPM_ENDPOINT_NO_L1); }
    { struct nvxnu_aspm_end x = up; x.lnkcap &= ~(2u << 10); CHECK(nvxnu_aspm_plan(&ep, &x, &ec, &uc) == NVXNU_ASPM_UPSTREAM_NO_L1); }
    /* the card accepts up to 2-4 us (code 2); the upstream exits in 4-8 us: refused */
    { struct nvxnu_aspm_end a = end(2, 3, 1, 0); CHECK(nvxnu_aspm_plan(&a, &up, &ec, &uc) == NVXNU_ASPM_LATENCY); }
    /* the card accepts 4-8 us: the worst of both ends is 4-8 us, enabled */
    { struct nvxnu_aspm_end a = end(3, 3, 1, 0); CHECK(nvxnu_aspm_plan(&a, &up, &ec, &uc) == NVXNU_ASPM_ENABLE); }
    /* code 7 on the exit side (over 64 us) is never acceptable except with no limit */
    { struct nvxnu_aspm_end a = end(6, 3, 1, 0), u = end(0, 2, 7, 0); CHECK(nvxnu_aspm_plan(&a, &u, &ec, &uc) == NVXNU_ASPM_LATENCY); }
    { struct nvxnu_aspm_end a = end(7, 3, 1, 0), u = end(0, 2, 7, 0); CHECK(nvxnu_aspm_plan(&a, &u, &ec, &uc) == NVXNU_ASPM_ENABLE); }
    { struct nvxnu_aspm_end a = ep, u = up; a.lnkctl |= 2; u.lnkctl |= 2; CHECK(nvxnu_aspm_plan(&a, &u, &ec, &uc) == NVXNU_ASPM_ALREADY); }
    { struct nvxnu_aspm_end a = ep, u = up; a.lnkctl |= 2; CHECK(nvxnu_aspm_plan(&a, &u, &ec, &uc) == NVXNU_ASPM_ENABLE); }
    CHECK(strstr(nvxnu_aspm_why_text(NVXNU_ASPM_LATENCY), "latency"));
    CHECK(nvxnu_aspm_l1_exit_ns(0) == 1000 && nvxnu_aspm_l1_exit_ns(6) == 64000 && nvxnu_aspm_l1_exit_ns(15) == 1000000);
    CHECK(nvxnu_aspm_l1_accept_ns(7) == 0xffffffffu);
}

static void test_bar(void)
{
    uint64_t a = 0, s = 0;
    /* a 32-bit BAR of 16 MiB reads back 0xff000000 (flags 0); a 64-bit prefetchable BAR of 8 GiB */
    CHECK(nvxnu_bar_size_from_probe(0xff000000u, 0, 0) == (16ull << 20));
    CHECK(nvxnu_bar_size_from_probe(0x0000000cu, 0xfffffffeu, 1) == (8ull << 30));          /* low bits are flags */
    CHECK(nvxnu_bar_size_from_probe(0xf000000cu, 0xffffffffu, 1) == (256ull << 20));
    CHECK(nvxnu_bar_size_from_probe(0xffffff01u, 0, 0) == 0);                                  /* I/O BAR */
    CHECK(nvxnu_bar_size_from_probe(0x0, 0, 0) == 0);                                          /* reads no size bits */
    CHECK(nvxnu_bar_size_from_probe(0xffffffffu, 0xffffffffu, 1) == 0);                        /* dead device */
    CHECK(nvxnu_bar_size_from_probe(0x0, 0x0, 1) == 0);
    {
        const uint32_t cells[] = {
            0x82000010u, 0, 0xfb000000u, 0, 0x01000000u,         /* BAR0: 32-bit memory, 16 MiB */
            0x83000014u, 0x7u, 0xc0000000u, 0x2u, 0x00000000u,   /* BAR1: 64-bit memory at 0x7c0000000, 8 GiB */
            0x81000020u, 0, 0x0000e000u, 0, 0x00000080u,         /* I/O */
            0x83000018u, 0, 0, 0, 0x10000000u,                   /* no address */
        };
        CHECK(nvxnu_assigned_lookup(cells, 20, 0x10, &a, &s) && a == 0xfb000000ull && s == 0x1000000ull);
        CHECK(nvxnu_assigned_lookup(cells, 20, 0x14, &a, &s) && a == 0x7c0000000ull && s == (8ull << 30));
        CHECK(!nvxnu_assigned_lookup(cells, 20, 0x20, &a, &s));       /* I/O space is not memory */
        CHECK(!nvxnu_assigned_lookup(cells, 20, 0x18, &a, &s));       /* zero address */
        CHECK(!nvxnu_assigned_lookup(cells, 7, 0x14, &a, &s));        /* a partial entry is ignored */
        CHECK(!nvxnu_assigned_lookup(NULL, 20, 0x10, &a, &s));
    }
    CHECK(!strcmp(nvxnu_rebar_state(0, 8ull << 30), "none"));
    CHECK(!strcmp(nvxnu_rebar_state(1, 256ull << 20), "off"));
    CHECK(!strcmp(nvxnu_rebar_state(1, 8ull << 30), "on"));
}

/* rtd3 with fakes */
struct fake { int busy, off_ok, on_ok, suspended, log[16], n; };
static int f_busy(void *c) { return ((struct fake *)c)->busy; }
static void f_susp(void *c) { struct fake *f = c; f->suspended = 1; f->log[f->n++] = 'S'; }
static void f_res(void *c) { struct fake *f = c; f->suspended = 0; f->log[f->n++] = 'R'; }
static int f_off(void *c) { struct fake *f = c; f->log[f->n++] = 'O'; return f->off_ok; }
static int f_on(void *c) { struct fake *f = c; f->log[f->n++] = 'N'; return f->on_ok; }

static void test_rtd3(void)
{
    struct fake f = { 0, 1, 1, 0, {0}, 0 };
    struct nvxnu_rtd3_ops o = { &f, f_busy, f_susp, f_res, f_off, f_on };
    struct nvxnu_rtd3 s;
    int i, r = 0;

    nvxnu_rtd3_init(&s, 0, 1);                       /* not enabled: never powers off */
    for (i = 0; i < 100; i++) CHECK(nvxnu_rtd3_tick(&s, &o, 10) == NVXNU_RTD3_NONE);
    CHECK(s.state == NVXNU_RTD3_ON && f.n == 0);

    nvxnu_rtd3_init(&s, 1, 0);                       /* no resource */
    for (i = 0; i < 100; i++) CHECK(nvxnu_rtd3_tick(&s, &o, 10) == NVXNU_RTD3_NONE);
    CHECK(f.n == 0);

    nvxnu_rtd3_init(&s, 1, 1);
    f.busy = 1;
    for (i = 0; i < 20; i++) nvxnu_rtd3_tick(&s, &o, 10);
    CHECK(s.idle_s == 0 && s.state == NVXNU_RTD3_ON);
    f.busy = 0;
    for (i = 0; i < 5; i++) CHECK(nvxnu_rtd3_tick(&s, &o, 10) == NVXNU_RTD3_NONE);   /* 50 s */
    CHECK(nvxnu_rtd3_tick(&s, &o, 10) == NVXNU_RTD3_POWERED_OFF);                   /* 60 s */
    CHECK(s.state == NVXNU_RTD3_OFF && !nvxnu_rtd3_reachable(&s) && s.offs == 1);
    CHECK(f.n == 2 && f.log[0] == 'S' && f.log[1] == 'O');                           /* suspend, then _OFF */
    CHECK(nvxnu_rtd3_tick(&s, &o, 10) == NVXNU_RTD3_NONE && f.n == 2);               /* off and idle: nothing */
    f.busy = 1; f.n = 0;
    CHECK(nvxnu_rtd3_tick(&s, &o, 10) == NVXNU_RTD3_WOKE);
    CHECK(f.n == 2 && f.log[0] == 'N' && f.log[1] == 'R');                           /* _ON first, resume after */
    CHECK(nvxnu_rtd3_reachable(&s) && s.idle_s == 0 && s.ons == 1);

    /* a failed _OFF resumes at once and the card stays on */
    f.busy = 0; f.off_ok = 0; f.n = 0; s.idle_s = 0;
    for (i = 0; i < 5; i++) nvxnu_rtd3_tick(&s, &o, 10);
    r = nvxnu_rtd3_tick(&s, &o, 10);
    CHECK(r == NVXNU_RTD3_OFF_FAILED && s.state == NVXNU_RTD3_ON && s.off_failures == 1 && !f.suspended);
    CHECK(f.n == 3 && f.log[0] == 'S' && f.log[1] == 'O' && f.log[2] == 'R');
    /* a failed _ON leaves the card marked off and does not resume it */
    f.off_ok = 1; f.n = 0;
    for (i = 0; i < 5; i++) nvxnu_rtd3_tick(&s, &o, 10);
    CHECK(nvxnu_rtd3_tick(&s, &o, 10) == NVXNU_RTD3_POWERED_OFF);
    f.busy = 1; f.on_ok = 0; f.n = 0;
    CHECK(nvxnu_rtd3_tick(&s, &o, 10) == NVXNU_RTD3_WAKE_FAILED);
    CHECK(s.state == NVXNU_RTD3_OFF && f.n == 1 && f.log[0] == 'N' && s.on_failures == 1);
    f.on_ok = 1;
    CHECK(nvxnu_rtd3_tick(&s, &o, 10) == NVXNU_RTD3_WOKE);

    CHECK(nvxnu_rtd3_heads_lit(1, 2, 0) == 1 && nvxnu_rtd3_heads_lit(1, 2, 1) == 3);
    CHECK(nvxnu_rtd3_clients(2, 3) == 5);
}

int main(void)
{
    test_link(); test_aspm(); test_bar(); test_rtd3();
    printf("test_pcie: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
