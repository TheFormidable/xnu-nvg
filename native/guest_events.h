#ifndef NVG_GUEST_EVENTS_H
#define NVG_GUEST_EVENTS_H
#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>
struct nvg_pollfd {int32_t fd;int16_t events,revents;};
struct nvg_fdset {uint64_t bits[16];};
struct nvg_timeval {int64_t sec,usec;};
_Static_assert(sizeof(struct nvg_pollfd)==8,"Linux pollfd");
_Static_assert(sizeof(struct nvg_fdset)==128,"Linux fd_set");
_Static_assert(sizeof(struct nvg_timeval)==16,"Linux timeval");
int nvg_guest_poll(struct nvg_pollfd *,size_t,int);
int nvg_guest_select(int,struct nvg_fdset *,struct nvg_fdset *,struct nvg_fdset *,struct nvg_timeval *);
int nvg_guest_socket(int,int,int);
int nvg_guest_socketpair(int,int,int,int [2]);
ssize_t nvg_guest_send(int,const void *,size_t,int);
ssize_t nvg_guest_recv(int,void *,size_t,int);
int nvg_guest_shutdown(int,int);
#endif
