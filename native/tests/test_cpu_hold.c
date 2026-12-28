/* SPDX-License-Identifier: GPL-3.0-only */
/* B5 (device rebuild): the facade keeps the app's old CPU range between the old memory's end and the rebind
 * (vfd nvg_vfd_cpu_hold), the rebind replaces that reservation and a later one replaces the alias in place. The alias
 * itself exists on the Mac only (mach_vm_remap): on Linux the reservation's rules are checked and the rebind answers 5. */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "../vfd.h"
#ifdef __APPLE__
#include <mach/mach.h>
#include <mach/mach_vm.h>
#endif

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
enum { N = 4 << 20 };
#define A(p) ((uint64_t)(uintptr_t)(p))

static uint8_t *anon(void)
{
    void *p = mmap(NULL, N, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? NULL : p;
}
/* 1 when anyone can still map [a, a + N) (left free) */
static int is_free(void *a)
{
#ifdef __APPLE__
    mach_vm_address_t x = (mach_vm_address_t)(uintptr_t)a;
    if (mach_vm_allocate(mach_task_self(), &x, N, VM_FLAGS_FIXED) != KERN_SUCCESS) return 0;
    mach_vm_deallocate(mach_task_self(), x, N);
    return 1;
#else
    void *p = mmap(a, N, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == MAP_FAILED) return 0;
    munmap(p, N);
    return p == a;
#endif
}

int main(void)
{
    uint8_t *old = anon(), *now = anon(), *next = anon();
    CHECK(old && now && next);
    if (!old || !now || !next) return 1;
    memset(now, 0x5a, N); memset(next, 0xa5, N);
    munmap(old, N);                                   /* the old device's mapping ended: a hole */
    CHECK(is_free(old));
    CHECK(nvg_vfd_cpu_hold(A(old), N, 0) == 0);
    CHECK(!is_free(old));                             /* nothing else lands there */
    CHECK(nvg_vfd_cpu_hold(A(old), N, 0) == 0);       /* held already */
    CHECK(nvg_vfd_cpu_hold(A(now), N, 0) == 16);      /* a range something else holds is never taken */
    CHECK(now[0] == 0x5a && now[N - 1] == 0x5a);
    CHECK(nvg_vfd_cpu_hold(A(old) + 1, N, 0) == 22);
#ifdef __APPLE__
    CHECK(nvg_vfd_cpu_rebind(A(old), A(now), N) == 0);
    CHECK(old[0] == 0x5a && old[N - 1] == 0x5a);
    old[7] = 0x11; CHECK(now[7] == 0x11);             /* the same pages, both ways */
    now[9] = 0x22; CHECK(old[9] == 0x22);
    /* the next rebuild: the alias is still mapped there and is replaced in place */
    CHECK(nvg_vfd_cpu_hold(A(old), N, 1) == 0);
    CHECK(!is_free(old));
    CHECK(nvg_vfd_cpu_rebind(A(old), A(next), N) == 0);
    CHECK(old[0] == 0xa5);
    old[3] = 0x33; CHECK(next[3] == 0x33 && now[3] == 0x5a);
    CHECK(nvg_vfd_cpu_unbind(A(old), N) == 0);        /* its memory was freed: the alias ends */
    CHECK(is_free(old));
    /* without a hold a range something took is refused, as before */
    uint8_t *taken = anon();
    CHECK(taken && nvg_vfd_cpu_rebind(A(taken), A(now), N) == 16);
    CHECK(taken && taken[0] == 0);
#else
    CHECK(nvg_vfd_cpu_rebind(A(old), A(now), N) == 5);   /* no alias on this host: the range stays reserved */
    CHECK(!is_free(old));
    CHECK(nvg_vfd_cpu_unbind(A(old), N) == 0);
    CHECK(is_free(old));
#endif
    printf("test_cpu_hold: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
