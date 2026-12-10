/* host test for nvg_sealed.h: the rule on synthetic regions, then on this process's own mappings */
#include "nvg_sealed.h"
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL %s\n", m); fails++; } } while (0)
struct fake { struct nvg_seal_region r[4]; int n; };
static int fq(void *ctx, uint64_t a, struct nvg_seal_region *o)
{
    struct fake *f = ctx;
    for (int i = 0; i < f->n; i++) if (f->r[i].start + f->r[i].size > a) { *o = f->r[i]; return 0; }
    return 1;
}
int main(void)
{
    struct fake f = { { { 0x1000, 0x2000, 1, 2, 0 }, { 0x3000, 0x1000, 1, 1, 0 } }, 2 };
    CHECK(nvg_seal_range(0x1000, 0x3000, fq, &f), "private + cow, adjacent");
    CHECK(!nvg_seal_range(0x1000, 0x4000, fq, &f), "past the last region");
    f.r[1].start = 0x4000; CHECK(!nvg_seal_range(0x1000, 0x3000, fq, &f), "hole"); f.r[1].start = 0x3000;
    f.r[0].protection = 3; CHECK(!nvg_seal_range(0x1000, 0x3000, fq, &f), "writable"); f.r[0].protection = 1;
    f.r[0].share_mode = 4; CHECK(!nvg_seal_range(0x1000, 0x3000, fq, &f), "shared"); f.r[0].share_mode = 2;
    f.r[0].share_mode = 3; CHECK(!nvg_seal_range(0x1000, 0x3000, fq, &f), "empty"); f.r[0].share_mode = 2;
    f.r[0].external_pager = 1; CHECK(!nvg_seal_range(0x1000, 0x3000, fq, &f), "pager"); f.r[0].external_pager = 0;
    f.r[0].protection = 0; CHECK(!nvg_seal_range(0x1000, 0x3000, fq, &f), "unreadable"); f.r[0].protection = 1;
    CHECK(!nvg_seal_range(0, 0x1000, fq, &f) && !nvg_seal_range(0x1000, 0, fq, &f), "null or empty");
    char why[160];
    f.r[0].share_mode = 4;
    CHECK(!nvg_seal_range(0x1000, 0x3000, fq, &f) && nvg_seal_range_readonly(0x1000, 0x3000, fq, &f, why, sizeof why) &&
          strstr(why, "share mode 4"), "shared read-only: not sealed, read only, described");
    f.r[1].protection = 3;
    CHECK(!nvg_seal_range_readonly(0x1000, 0x3000, fq, &f, why, sizeof why), "a writable region is not read only");
    f.r[1].protection = 1; f.r[0].share_mode = 2;
    f.r[1].start = 0x4000; CHECK(!nvg_seal_range_readonly(0x1000, 0x3000, fq, &f, why, sizeof why) && strstr(why, "hole"), "hole described");
    f.r[1].start = 0x3000;
#ifdef __APPLE__
    size_t n = 64u << 20;   /* a 4K RGBA16F frame's worth */
    unsigned char *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    memset(p, 7, n);
    CHECK(!nvg_seal_range_here(p, n), "writable anonymous memory is not sealed");
    mprotect(p, n, PROT_READ);
    CHECK(nvg_seal_range_here(p, n), "read-only private anonymous memory is sealed");
    munmap(p, n);
    /* the same pages mapped a second time (as memory shared with a client would be): not sealed */
    unsigned char *s = mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
    memset(s, 1, 1 << 20);
    mach_vm_address_t twin = 0; vm_prot_t cur, max;
    kern_return_t kr = mach_vm_remap(mach_task_self(), &twin, 1 << 20, 0, VM_FLAGS_ANYWHERE, mach_task_self(),
                                     (mach_vm_address_t)(uintptr_t)s, FALSE, &cur, &max, VM_INHERIT_SHARE);
    mprotect(s, 1 << 20, PROT_READ);
    CHECK(kr == KERN_SUCCESS && !nvg_seal_range_here(s, 1 << 20), "memory mapped twice is not sealed");
    { char w[160]; CHECK(nvg_seal_readonly_here(s, 1 << 20, w, sizeof w), "memory mapped twice, read only here: read only"); }
    if (kr == KERN_SUCCESS) mach_vm_deallocate(mach_task_self(), twin, 1 << 20);
    munmap(s, 1 << 20);
    int fd = open("/usr/lib/dyld", O_RDONLY);
    if (fd >= 0) {
        void *m = mmap(NULL, 1 << 16, PROT_READ, MAP_PRIVATE, fd, 0);
        CHECK(m == MAP_FAILED || !nvg_seal_range_here(m, 1 << 16), "a file mapping is not sealed");
        if (m != MAP_FAILED) munmap(m, 1 << 16);
        close(fd);
    }
#endif
    printf(fails ? "test_sealed FAIL\n" : "test_sealed PASS\n");
    return fails != 0;
}
