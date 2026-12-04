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
struct nvg_iovec {void *base;size_t length;};
struct nvg_msghdr {
    void *name;uint32_t namelen;uint32_t pad1;
    struct nvg_iovec *iov;size_t iovlen;
    void *control;size_t controllen;int32_t flags;uint32_t pad2;
};
struct nvg_cmsghdr {size_t length;int32_t level,type;};
_Static_assert(sizeof(struct nvg_msghdr)==56 && offsetof(struct nvg_msghdr,control)==32,"Linux msghdr");
_Static_assert(sizeof(struct nvg_iovec)==16 && sizeof(struct nvg_cmsghdr)==16,"Linux message layouts");
int nvg_guest_bind(int,const void *,uint32_t);
int nvg_guest_connect(int,const void *,uint32_t);
int nvg_guest_listen(int,int);
int nvg_guest_accept(int,void *,uint32_t *);
int nvg_guest_accept4(int,void *,uint32_t *,int);
int nvg_guest_getsockopt(int,int,int,void *,uint32_t *);
int nvg_guest_setsockopt(int,int,int,const void *,uint32_t);
ssize_t nvg_guest_sendmsg(int,const struct nvg_msghdr *,int);
ssize_t nvg_guest_recvmsg(int,struct nvg_msghdr *,int);
#endif
