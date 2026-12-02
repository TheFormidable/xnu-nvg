#ifndef NVG_SIGNAL_BRIDGE_H
#define NVG_SIGNAL_BRIDGE_H
#include "guest_events.h"
#include <stdint.h>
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
#endif
