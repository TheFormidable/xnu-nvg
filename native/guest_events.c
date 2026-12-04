#include "evtrace.h"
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
#include <sys/un.h>
#include <sys/uio.h>
#include <sys/stat.h>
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
        case ENOENT:return 2;case EADDRINUSE:return 98;case EADDRNOTAVAIL:return 99;
        case ECONNREFUSED:return 111;case EINPROGRESS:return 115;case EALREADY:return 114;
        case EISCONN:return 106;case ENAMETOOLONG:return 36;case ENOPROTOOPT:return 92;
        case EDESTADDRREQ:return 89;case ECONNABORTED:return 103;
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
/* Host descriptors are pinned once. RM descriptors have no host fd, so
 * mixed sets use bounded host waits interleaved with real RM snapshots.
 * No synthetic GPU readiness. Preserve the single-source fast paths. */
static int64_t poll_clock_ms(void){
    struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t))return -1;
    return (int64_t)t.tv_sec*1000+t.tv_nsec/1000000;
}
static _Thread_local int32_t trace_rm_fds;
static int guest_poll_impl(struct nvg_pollfd *g,size_t n,int timeout){
    if(n>LIMIT)return fail(22);
    if(n&&!g)return fail(14);
    struct pollfd p[LIMIT];int16_t result[LIMIT]={0};int ge=*nvg_errno_location(),invalid=0,error=0;
    int fds[128];int16_t ev[128],rev[128];size_t map[128],m=0,hosts=0;
    for(size_t i=0;i<n;i++){p[i].fd=-1;p[i].events=0;p[i].revents=0;}
    for(size_t i=0;i<n;i++){
        if(g[i].fd<0)continue;
        if((uint16_t)g[i].events&~(1|2|4|8|16|32)){error=95;break;}
        if(nvg_guest_device_role(g[i].fd)==2){
            if(m==128){error=22;break;}
            map[m]=i;fds[m]=g[i].fd;ev[m]=g[i].events;m++;continue;
        }
        int fd=nvg_guest_pin_native(g[i].fd);
        if(fd<0){
            int e=*nvg_errno_location();
            if(e==9){result[i]=32;invalid++;continue;}
            error=e;break;
        }
        p[i].fd=fd;p[i].events=poll_in((uint16_t)g[i].events);hosts++;
    }
    int rc=-1;trace_rm_fds=(int32_t)m;
    if(!error&&!m){
        int old=errno;rc=poll(p,(nfds_t)n,invalid?0:timeout);int e=errno;errno=old;
        if(rc<0)error=err(e);
    }else if(!error&&!hosts){
        rc=nvg_guest_event_poll(fds,ev,rev,m,invalid?0:timeout);
        if(rc<0)error=*nvg_errno_location();
        else for(size_t k=0;k<m;k++)result[map[k]]=rev[k];
    }else if(!error){
        int64_t start=poll_clock_ms(),deadline=timeout<0?-1:start+timeout;
        if(start<0)error=5;
        for(int slice=0;!error;){
            int old=errno;rc=poll(p,(nfds_t)n,slice);int e=errno;errno=old;
            if(rc<0){error=err(e);break;}
            int count=nvg_guest_event_poll(fds,ev,rev,m,0);
            if(count<0){error=*nvg_errno_location();break;}
            for(size_t k=0;k<m;k++)result[map[k]]=rev[k];
            if(rc||count||invalid||!timeout)break;
            int64_t now=poll_clock_ms();
            if(now<0){error=5;break;}
            if(deadline>=0&&now>=deadline)break;
            slice=deadline<0||deadline-now>2?2:(int)(deadline-now);
        }
    }
    for(size_t i=0;i<n;i++)drop(p[i].fd);
    if(error)return fail(error);
    rc=0;
    for(size_t i=0;i<n;i++){g[i].revents=result[i]|poll_out(p[i].revents);if(g[i].revents)rc++;}
    *nvg_errno_location()=ge;return rc;
}
int nvg_guest_poll(struct nvg_pollfd *g,size_t n,int timeout){
    if(!nvg_evtrace_on())return guest_poll_impl(g,n,timeout);
    uint64_t t0=nvg_evtrace_now();trace_rm_fds=-1;
    int rc=guest_poll_impl(g,n,timeout);
    nvg_evtrace_record(NVG_EVTRACE_POLL,(int32_t)n,trace_rm_fds,timeout,rc<0?-*nvg_errno_location():rc,t0);
    return rc;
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

/* Linux sockaddr_un starts with uint16_t family; Darwin has length/family
 * bytes. Abstract Linux addresses have no native Darwin equivalent. */
static int unix_address(const void *p,uint32_t n,struct sockaddr_un *out,socklen_t *len){
    if(!p)return fail(14);
    if(n<3||n>110)return fail(22);
    uint16_t family;memcpy(&family,p,2);
    if(family!=1)return fail(97);
    const char *path=(const char*)p+2;
    if(!path[0])return fail(95);
    const char *end=memchr(path,0,n-2);
    if(!end)return fail(22);
    size_t count=(size_t)(end-path)+1;
    if(count>sizeof(out->sun_path))return fail(36);
    memset(out,0,sizeof(*out));out->sun_family=AF_UNIX;
    memcpy(out->sun_path,path,count);
    *len=(socklen_t)(offsetof(struct sockaddr_un,sun_path)+count);
#ifdef __APPLE__
    out->sun_len=(uint8_t)*len;
#endif
    return 0;
}
static int address_op(int fd,const void *p,uint32_t n,int connecting){
    struct sockaddr_un address;socklen_t len;
    if(unix_address(p,n,&address,&len))return -1;
    int host=nvg_guest_pin_native(fd);if(host<0)return -1;
    int old=errno,rc=connecting?connect(host,(struct sockaddr*)&address,len):bind(host,(struct sockaddr*)&address,len);
    int e=errno;errno=old;drop(host);return rc<0?fail(err(e)):rc;
}
int nvg_guest_bind(int fd,const void *p,uint32_t n){return address_op(fd,p,n,0);}
int nvg_guest_connect(int fd,const void *p,uint32_t n){return address_op(fd,p,n,1);}
int nvg_guest_listen(int fd,int backlog){
    int host=nvg_guest_pin_native(fd);if(host<0)return -1;
    int old=errno,rc=listen(host,backlog),e=errno;errno=old;drop(host);
    return rc<0?fail(err(e)):rc;
}
int nvg_guest_accept(int fd,void *p,uint32_t *n){
    if(p&&!n)return fail(14);
    int host=nvg_guest_pin_native(fd);if(host<0)return -1;
    struct sockaddr_un address={0};socklen_t len=sizeof(address);
    int old=errno,accepted=accept(host,(struct sockaddr*)&address,&len),e=errno;errno=old;drop(host);
    if(accepted<0)return fail(err(e));
    if(setup(accepted,0)){e=errno;errno=old;drop(accepted);return fail(err(e));}
    errno=old;
    uint8_t guest[110]={1,0};
    size_t count=0;
    if(len>offsetof(struct sockaddr_un,sun_path)){
        count=len-offsetof(struct sockaddr_un,sun_path);
        if(count>sizeof(address.sun_path))count=sizeof(address.sun_path);
        memcpy(guest+2,address.sun_path,count);
    }
    int g=nvg_guest_import_socket(accepted,0);drop(accepted);
    if(g<0)return -1;
    if(p){uint32_t needed=(uint32_t)(count+2),copy=*n<needed?*n:needed;memcpy(p,guest,copy);*n=needed;}
    return g;
}
/* Explicit integer SOL_SOCKET options; not generic option passthrough. */
int nvg_guest_setsockopt(int fd,int level,int option,const void *p,uint32_t n){
    if(level!=1)return fail(92);
    if(!p)return fail(14);
    if(n!=4)return fail(22);
    int native;
    switch(option){
        case 2:native=SO_REUSEADDR;break;
        case 7:native=SO_SNDBUF;break;
        case 8:native=SO_RCVBUF;break;
        case 9:native=SO_KEEPALIVE;break;
        default:return fail(92);
    }
    int32_t value;memcpy(&value,p,4);
    int host=nvg_guest_pin_native(fd);if(host<0)return -1;
    int old=errno,rc=setsockopt(host,SOL_SOCKET,native,&value,sizeof(value)),e=errno;errno=old;drop(host);
    return rc<0?fail(err(e)):rc;
}
/* Stage 146: the same explicit integer SOL_SOCKET options, read back; plus SO_ERROR. */
int nvg_guest_getsockopt(int fd,int level,int option,void *p,uint32_t *n){
    if(level!=1)return fail(92);
    if(!p||!n)return fail(14);
    if(*n<4)return fail(22);
    int native;
    switch(option){
        case 2:native=SO_REUSEADDR;break;
        case 4:native=SO_ERROR;break;
        case 7:native=SO_SNDBUF;break;
        case 8:native=SO_RCVBUF;break;
        case 9:native=SO_KEEPALIVE;break;
        default:return fail(92);
    }
    int value=0;socklen_t len=sizeof(value);
    int host=nvg_guest_pin_native(fd);if(host<0)return -1;
    int old=errno,rc=getsockopt(host,SOL_SOCKET,native,&value,&len),e=errno;errno=old;drop(host);
    if(rc<0)return fail(err(e));
    if(option==4)value=value?err(value):0;   /* pending error as a Linux errno */
    int32_t out=value;memcpy(p,&out,4);*n=4;return 0;
}
#define IOV_LIMIT 64
#define RIGHTS_LIMIT 16
#define CONTROL_SIZE CMSG_SPACE(RIGHTS_LIMIT*sizeof(int))
union control_buffer {struct cmsghdr align;unsigned char bytes[CONTROL_SIZE];};
static int iov_native(const struct nvg_msghdr *g,struct iovec *v){
    if(!g)return fail(14);
    if(g->name||g->namelen)return fail(95);
    if(g->iovlen>IOV_LIMIT)return fail(90);
    if(g->iovlen&&!g->iov)return fail(14);
    size_t sum=0;
    for(size_t i=0;i<g->iovlen;i++){
        if(g->iov[i].length>(size_t)SSIZE_MAX-sum)return fail(90);
        v[i].iov_base=g->iov[i].base;v[i].iov_len=g->iov[i].length;sum+=v[i].iov_len;
    }
    if(g->controllen&&!g->control)return fail(14);
    return 0;
}
static void drop_many(int *fds,size_t n){for(size_t i=0;i<n;i++)drop(fds[i]);}
ssize_t nvg_guest_sendmsg(int fd,const struct nvg_msghdr *g,int flags){
    int f=msg_flags(flags,0);if(f<0)return -1;
    struct iovec iov[IOV_LIMIT];
    if(iov_native(g,iov))return -1;
    struct msghdr msg={0};msg.msg_iov=iov;msg.msg_iovlen=(int)g->iovlen;
    union control_buffer control={0};int pins[RIGHTS_LIMIT];size_t count=0;
    if(g->controllen){
        if(g->controllen<20||g->controllen>16+RIGHTS_LIMIT*4)return fail(22);
        struct nvg_cmsghdr header;memcpy(&header,g->control,sizeof(header));
        if(header.level!=1||header.type!=1)return fail(95);
        if(header.length<20||header.length>g->controllen||(header.length-16)%4)return fail(22);
        size_t aligned=(header.length+7)&~(size_t)7;
        if(g->controllen!=header.length&&g->controllen!=aligned)return fail(95);
        count=(header.length-16)/4;
        for(size_t i=0;i<count;i++){
            int32_t guest;memcpy(&guest,(const char*)g->control+16+i*4,4);
            pins[i]=nvg_guest_pin_native(guest);
            if(pins[i]<0){drop_many(pins,i);return -1;}
        }
        msg.msg_control=control.bytes;msg.msg_controllen=(socklen_t)CMSG_SPACE(count*sizeof(int));
        struct cmsghdr *c=CMSG_FIRSTHDR(&msg);c->cmsg_len=CMSG_LEN(count*sizeof(int));
        c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;
        memcpy(CMSG_DATA(c),pins,count*sizeof(int));
    }
    int host=nvg_guest_pin_native(fd);
    if(host<0){drop_many(pins,count);return -1;}
    int old=errno;ssize_t rc=sendmsg(host,&msg,f);int e=errno;errno=old;
    drop(host);drop_many(pins,count);
    return rc<0?fail(err(e)):rc;
}
static int received_fd(int fd,int cloexec){
    struct stat st;int old=errno,rc=fstat(fd,&st),e=errno;errno=old;
    if(rc)return fail(err(e));
    if(S_ISSOCK(st.st_mode)){
        struct sockaddr_storage address;socklen_t len=sizeof(address);
        rc=getsockname(fd,(struct sockaddr*)&address,&len);e=errno;errno=old;
        if(rc)return fail(err(e));
        if(address.ss_family!=AF_UNIX)return fail(97);
#ifdef __APPLE__
        int one=1;rc=setsockopt(fd,SOL_SOCKET,SO_NOSIGPIPE,&one,sizeof(one));e=errno;errno=old;
        if(rc)return fail(err(e));
#endif
        return nvg_guest_import_socket(fd,cloexec);
    }
    return nvg_guest_import(fd,cloexec);
}
ssize_t nvg_guest_recvmsg(int fd,struct nvg_msghdr *g,int flags){
    int cloexec=!!(flags&0x40000000),f=msg_flags(flags&~0x40000000,1);
    if(f<0)return -1;
    struct iovec iov[IOV_LIMIT];if(iov_native(g,iov))return -1;
    struct msghdr msg={0};msg.msg_iov=iov;msg.msg_iovlen=(int)g->iovlen;
    union control_buffer control={0};msg.msg_control=control.bytes;msg.msg_controllen=sizeof(control.bytes);
#ifdef MSG_CMSG_CLOEXEC
    f|=MSG_CMSG_CLOEXEC;
#endif
    int host=nvg_guest_pin_native(fd);if(host<0)return -1;
    int ge=*nvg_errno_location(),old=errno;
    ssize_t rc=recvmsg(host,&msg,f);int e=errno;errno=old;drop(host);
    if(rc<0)return fail(err(e));
    int outflags=0,discard=0;
    if(msg.msg_flags&MSG_CTRUNC)discard=1;
    if(msg.msg_flags&MSG_TRUNC)outflags|=0x20;
    if(msg.msg_flags&MSG_EOR)outflags|=0x80;
    int native[RIGHTS_LIMIT],guest[RIGHTS_LIMIT];size_t count=0;
    for(struct cmsghdr *c=CMSG_FIRSTHDR(&msg);c;c=CMSG_NXTHDR(&msg,c)){
        if(c->cmsg_len<CMSG_LEN(0)){discard=1;break;}
        if(c->cmsg_level!=SOL_SOCKET||c->cmsg_type!=SCM_RIGHTS){discard=1;continue;}
        size_t bytes=c->cmsg_len-CMSG_LEN(0);
        if(bytes%sizeof(int))discard=1;
        for(size_t i=0;i<bytes/sizeof(int);i++){
            int received;memcpy(&received,CMSG_DATA(c)+i*sizeof(int),sizeof(int));
            if(count<RIGHTS_LIMIT)native[count++]=received;
            else{drop(received);discard=1;}
        }
    }
    size_t actual=16+count*4,aligned=(actual+7)&~(size_t)7,used=0;
    if(count&&g->controllen<actual)discard=1;
    if(count&&!discard){
        size_t imported=0;
        for(;imported<count;imported++){
            guest[imported]=received_fd(native[imported],cloexec);
            if(guest[imported]<0){discard=1;break;}
        }
        if(discard){for(size_t i=0;i<imported;i++)nvg_guest_close(guest[i]);}
        else{
            struct nvg_cmsghdr header={actual,1,1};
            used=g->controllen>=aligned?aligned:actual;
            memset(g->control,0,used);memcpy(g->control,&header,16);
            memcpy((char*)g->control+16,guest,count*4);
        }
    }
    drop_many(native,count);
    g->controllen=used;g->flags=outflags|(discard?8:0);
    *nvg_errno_location()=ge;return rc;
}
