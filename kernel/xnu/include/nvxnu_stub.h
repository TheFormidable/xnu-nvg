/* XNU layer for NVIDIA's RM (K0e): how an honest stub reports itself. */
#ifndef NVXNU_STUB_H
#define NVXNU_STUB_H

/* Logs "NVRM-xnu: STUB <fn>" the first time each stub runs, the same marker the reference driver kext uses (K0d). */
void nvxnu_stub_hit(const char *fn);

#define NVXNU_STUB_HIT(fn)                                                  \
    do {                                                                    \
        static volatile int nvxnu_hit_;                                     \
        if (!__atomic_exchange_n(&nvxnu_hit_, 1, __ATOMIC_RELAXED))         \
            nvxnu_stub_hit(fn);                                             \
    } while (0)

#ifndef NULL
#define NULL ((void *)0)
#endif

#endif
