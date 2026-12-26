/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdio.h>
#include "../include/nvxnu_lograte.h"
static int fails, checks;
#define CHECK(c, m) do { checks++; if (!(c)) { fails++; printf("FAIL %s\n", m); } } while (0)
int main(void)
{
    CHECK(nvxnu_xid_of("NVRM: Xid (PCI:0000:01:00): 69, pid=123, name=WindowServer") == 69, "xid 69");
    CHECK(nvxnu_xid_of("NVRM: Xid (PCI:0000:01:00): 109, pid='<unknown>'") == 109, "xid 109");
    CHECK(nvxnu_xid_of("NVRM: GPU at PCI:0000:01:00: GPU-...") == -1, "not an xid");
    CHECK(nvxnu_xid_of("Xid (broken") == -1, "broken");
    struct nvxnu_lograte r = {0};
    unsigned int n, printed = 0;
    unsigned long long t = 5000000000ull;
    for (int i = 0; i < 300; i++) printed += (unsigned)nvxnu_lograte_admit(&r, "NVRM: line\n", t + (unsigned)i, &n);
    CHECK(printed == NVXNU_LOG_PER_S && r.dropped == 100, "200 printed, 100 dropped in one second");
    CHECK(nvxnu_lograte_admit(&r, "NVRM: Xid (PCI:0000:01:00): 31, x\n", t + 500, &n) == 1, "xid never dropped");
    CHECK(n == 100 && r.xid_total == 1 && r.xid_last == 31, "notice and xid counted");
    CHECK(nvxnu_lograte_admit(&r, "NVRM: line\n", t + 1000000000ull, &n) == 1 && n == 0, "next window prints");
    CHECK(r.dropped_total == 100, "total dropped");
    printf("lograte: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
