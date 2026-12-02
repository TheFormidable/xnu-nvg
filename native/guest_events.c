/* Local socket and event adapters, isolated from vendor ELF bindings.
 * No GPU event synthesis; control descriptors are explicitly unsupported. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include "guest_events.h"
#include "guest_fd.h"
#include <sys/socket.h>
#include <sys/select.h>
#include <poll.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <time.h>
#include <limits.h>
int *nvg_errno_location(void);
#define LIMIT 1024
static int fail(int e){*nvg_errno_location()=e;return -1;}
static int err(int e){
    switch(e){
        case EPERM:return 1;case EINTR:return 4;case EIO:return 5;case EBADF:return 9;
        case EAGAIN:return 11;case ENOMEM:return 12;case EACCES:return 13;case EFAULT:return 14;
        case EINVAL:return 22;case EMFILE:return 24;case ENFILE:return 23;case EPIPE:return 32;
        case ENOTSOCK:return 88;case EMSGSIZE:return 90;case EPROTONOSUPPORT:return 93;
        case EAFNOSUPPORT:return 97;case ENOTSUP:return 95;case ENOBUFS:return 105;
        case ECONNRESET:return 104;case ENOTCONN:return 107;case ETIMEDOUT:return 110;
        default:return 5;
    }
}
static void drop(int fd){int old=errno;if(fd>=0)(void)close(fd);errno=old;}
static int type_native(int domain,int type,int protocol){
    if(domain!=1)return fail(97);
    if(protocol)return fail(93);
    if(type&~(15|0x800|0x80000))return fail(22);
    switch(type&15){case 1:return SOCK_STREAM;case 2:return SOCK_DGRAM;default:return fail(95);}
}
static int setup(int fd,int type){
    if(fcntl(fd,F_SETFD,FD_CLOEXEC)<0)return -1;
    if(type&0x800){int f=fcntl(fd,F_GETFL);if(f<0||fcntl(fd,F_SETFL,f|O_NONBLOCK)<0)return -1;}
#ifdef __APPLE__
    int one=1;if(setsockopt(fd,SOL_SOCKET,SO_NOSIGPIPE,&one,sizeof(one))<0)return -1;
#endif
    return 0;
}
int nvg_guest_socket(int domain,int type,int protocol){
    int t=type_native(domain,type,protocol);if(t<0)return -1;
    int old=errno,fd=socket(AF_UNIX,t,0),e=errno;errno=old;
    if(fd<0)return fail(err(e));
    int rc=setup(fd,type);e=errno;errno=old;
    if(rc){drop(fd);return fail(err(e));}
    int g=nvg_guest_import_socket(fd,!!(type&0x80000));drop(fd);return g;
}
int nvg_guest_socketpair(int domain,int type,int protocol,int out[2]){
    if(!out)return fail(14);
    int t=type_native(domain,type,protocol);if(t<0)return -1;
    int old=errno,p[2],rc=socketpair(AF_UNIX,t,0,p),e=errno;errno=old;
    if(rc)return fail(err(e));
    if(setup(p[0],type)||setup(p[1],type)){e=errno;errno=old;drop(p[0]);drop(p[1]);return fail(err(e));}
    errno=old;
    int a=nvg_guest_import_socket(p[0],!!(type&0x80000)),b=-1;
    if(a>=0)b=nvg_guest_import_socket(p[1],!!(type&0x80000));
    int ge=*nvg_errno_location();drop(p[0]);drop(p[1]);
    if(a<0||b<0){if(a>=0)nvg_guest_close(a);return fail(ge);}
    out[0]=a;out[1]=b;return 0;
}
static int msg_flags(int flags,int receiving){
    int allowed=0x40|(receiving?(2|0x100):0x4000);
    if(flags&~allowed)return fail(95);
    int v=0;if(flags&0x40)v|=MSG_DONTWAIT;
    if(receiving){if(flags&2)v|=MSG_PEEK;if(flags&0x100)v|=MSG_WAITALL;}
#ifndef __APPLE__
    else if(flags&0x4000)v|=MSG_NOSIGNAL;
#endif
    return v;
}
ssize_t nvg_guest_send(int fd,const void *p,size_t n,int flags){
    int f=msg_flags(flags,0);if(f<0)return -1;
    int host=nvg_guest_pin_native(fd);if(host<0)return -1;
    int old=errno;ssize_t rc=send(host,p,n,f);int e=errno;errno=old;drop(host);
    return rc<0?fail(err(e)):rc;
}
ssize_t nvg_guest_recv(int fd,void *p,size_t n,int flags){
    int f=msg_flags(flags,1);if(f<0)return -1;
    int host=nvg_guest_pin_native(fd);if(host<0)return -1;
    int old=errno;ssize_t rc=recv(host,p,n,f);int e=errno;errno=old;drop(host);
    return rc<0?fail(err(e)):rc;
}
int nvg_guest_shutdown(int fd,int how){
    if(how<0||how>2)return fail(22);
    int host=nvg_guest_pin_native(fd);if(host<0)return -1;
    int old=errno,rc=shutdown(host,how==0?SHUT_RD:how==1?SHUT_WR:SHUT_RDWR),e=errno;errno=old;drop(host);
    return rc<0?fail(err(e)):rc;
}
static short poll_in(unsigned flags){
    short v=0;if(flags&1)v|=POLLIN;if(flags&2)v|=POLLPRI;if(flags&4)v|=POLLOUT;return v;
}
static int16_t poll_out(short v){
    int16_t f=0;if(v&POLLIN)f|=1;if(v&POLLPRI)f|=2;if(v&POLLOUT)f|=4;
    if(v&POLLERR)f|=8;
    if(v&POLLHUP)f|=16;
    if(v&POLLNVAL)f|=32;
    return f;
}
int nvg_guest_poll(struct nvg_pollfd *g,size_t n,int timeout){
    if(n>LIMIT)return fail(22);
    if(n&&!g)return fail(14);
    struct pollfd p[LIMIT];int16_t result[LIMIT]={0};int ge=*nvg_errno_location(),invalid=0,error=0;
    for(size_t i=0;i<n;i++){p[i].fd=-1;p[i].events=0;p[i].revents=0;}
    for(size_t i=0;i<n;i++){
        if(g[i].fd<0)continue;
        if((uint16_t)g[i].events&~(1|2|4|8|16|32)){error=95;break;}
        int fd=nvg_guest_pin_native(g[i].fd);
        if(fd<0){
            int e=*nvg_errno_location();
            if(e==9){result[i]=32;invalid++;continue;}
            error=e;break;
        }
        p[i].fd=fd;p[i].events=poll_in((uint16_t)g[i].events);
    }
    int rc=-1;
    if(!error){
        int old=errno;rc=poll(p,(nfds_t)n,invalid?0:timeout);int e=errno;errno=old;
        if(rc<0)error=err(e);
    }
    for(size_t i=0;i<n;i++)drop(p[i].fd);
    if(error)return fail(error);
    rc=0;
    for(size_t i=0;i<n;i++){g[i].revents=result[i]|poll_out(p[i].revents);if(g[i].revents)rc++;}
    *nvg_errno_location()=ge;return rc;
}
static int bit(const struct nvg_fdset *p,int i){return p&&!!(p->bits[i/64]&(UINT64_C(1)<<(i%64)));}
static void set(struct nvg_fdset *p,int i){p->bits[i/64]|=UINT64_C(1)<<(i%64);}
int nvg_guest_select(int n,struct nvg_fdset *r,struct nvg_fdset *w,struct nvg_fdset *x,struct nvg_timeval *timeout){
    if(n<0||n>LIMIT)return fail(22);
    struct timeval tv,*tp=NULL;struct timespec start={0},end={0};
    if(timeout){
        if(timeout->sec<0||timeout->sec>INT_MAX||timeout->usec<0||timeout->usec>=1000000)return fail(22);
        tv.tv_sec=(time_t)timeout->sec;tv.tv_usec=(suseconds_t)timeout->usec;tp=&tv;
    }
    int pins[LIMIT],hi=-1,error=0;
    for(int i=0;i<n;i++)pins[i]=-1;
    fd_set nr,nw,nx;FD_ZERO(&nr);FD_ZERO(&nw);FD_ZERO(&nx);
    for(int i=0;i<n;i++){
        if(!bit(r,i)&&!bit(w,i)&&!bit(x,i))continue;
        int p=nvg_guest_pin_native(i);
        if(p<0){error=*nvg_errno_location();break;}
        pins[i]=p;
        if(p>=FD_SETSIZE){error=75;break;}
        if(bit(r,i))FD_SET(p,&nr);
        if(bit(w,i))FD_SET(p,&nw);
        if(bit(x,i))FD_SET(p,&nx);
        if(p>hi)hi=p;
    }
    int old=errno,rc=-1,clock_ok=0;
    if(!error){
        if(timeout)clock_ok=clock_gettime(CLOCK_MONOTONIC,&start)==0;
        rc=select(hi+1,r?&nr:NULL,w?&nw:NULL,x?&nx:NULL,tp);
        if(rc<0)error=err(errno);
        if(clock_ok&&clock_gettime(CLOCK_MONOTONIC,&end)==0&&(rc>=0||error==4)){
            int64_t elapsed=(end.tv_sec-start.tv_sec)*INT64_C(1000000)+(end.tv_nsec-start.tv_nsec)/1000;
            int64_t remain=timeout->sec*INT64_C(1000000)+timeout->usec;
            remain=elapsed>=remain?0:remain-(elapsed<0?0:elapsed);
            timeout->sec=remain/1000000;timeout->usec=remain%1000000;
        }
    }
    errno=old;
    struct nvg_fdset gr={0},gw={0},gx={0};int count=0;
    for(int i=0;i<n;i++)if(pins[i]>=0){
        int p=pins[i];
        if(!error){
            if(bit(r,i)&&FD_ISSET(p,&nr)){set(&gr,i);count++;}
            if(bit(w,i)&&FD_ISSET(p,&nw)){set(&gw,i);count++;}
            if(bit(x,i)&&FD_ISSET(p,&nx)){set(&gx,i);count++;}
        }
        drop(p);
    }
    if(error)return fail(error);
    if(r)*r=gr;
    if(w)*w=gw;
    if(x)*x=gx;
    return count;
}
