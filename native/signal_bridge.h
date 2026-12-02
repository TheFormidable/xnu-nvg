#ifndef NVG_SIGNAL_BRIDGE_H
#define NVG_SIGNAL_BRIDGE_H
#include "guest_events.h"
#include <stdint.h>
#include <stddef.h>
struct nvg_sigset {uint64_t bits[16];};
struct nvg_poll_timespec {int64_t sec,nsec;};
_Static_assert(sizeof(struct nvg_sigset)==128,"Linux x86-64 sigset_t");
_Static_assert(sizeof(struct nvg_poll_timespec)==16,"Linux timespec");
int nvg_sigemptyset(struct nvg_sigset *);
int nvg_sigfillset(struct nvg_sigset *);
int nvg_sigaddset(struct nvg_sigset *,int);
int nvg_sigdelset(struct nvg_sigset *,int);
int nvg_sigismember(const struct nvg_sigset *,int);
int nvg_pthread_sigmask(int,const struct nvg_sigset *,struct nvg_sigset *);
int nvg_sigprocmask(int,const struct nvg_sigset *,struct nvg_sigset *);
int nvg_guest_ppoll(struct nvg_pollfd *,size_t,const struct nvg_poll_timespec *,const struct nvg_sigset *);
/* glibc x86-64 user sigaction (not the kernel rt_sigaction layout). */
struct nvg_sigaction {uintptr_t handler;struct nvg_sigset mask;int32_t flags;uint32_t pad;uintptr_t restorer;};
_Static_assert(sizeof(struct nvg_sigaction)==152&&offsetof(struct nvg_sigaction,flags)==136,"glibc sigaction");
int nvg_worker_sigaction(int,const struct nvg_sigaction *,struct nvg_sigaction *);
uintptr_t nvg_worker_signal(int,uintptr_t);
int nvg_worker_kill(int,int);
#endif
