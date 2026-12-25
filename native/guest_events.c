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
#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <stddef.h>
#include <sys/ioctl.h>
#include <sys/file.h>
#ifdef __APPLE__
#include <sys/ucred.h>
#include <CommonCrypto/CommonDigest.h>
#endif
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
/* Stage 149: Linux SOCK_SEQPACKET. XNU's local domain registers only SOCK_STREAM and SOCK_DGRAM (socket(AF_UNIX,
 * SOCK_SEQPACKET) is EPROTONOSUPPORT on the Mac), so on Darwin a SEQPACKET socket is a STREAM socket whose descriptor
 * carries NVG_SOCK_SEQPACKET (guest_fd.c socket extras) and every message is one frame (seq_send/seq_recv below).
 * Elsewhere the kernel's own SOCK_SEQPACKET is used. */
static int type_native(int domain,int type,int protocol,unsigned *sxflags){
    *sxflags=0;
    if(domain!=1)return fail(97);
    if(protocol)return fail(93);
    if(type&~(15|0x800|0x80000))return fail(22);
    switch(type&15){
        case 1:return SOCK_STREAM;case 2:return SOCK_DGRAM;
#ifdef __APPLE__
        case 5:*sxflags=NVG_SOCK_SEQPACKET;return SOCK_STREAM;
#else
        case 5:return SOCK_SEQPACKET;
#endif
        default:return fail(95);
    }
}
#define SEQ_MAGIC 0x5053564eu   /* "NVSP" */
#define SEQ_MAX 212960u         /* Linux: a SEQPACKET message above sk_sndbuf (212992 by default) - 32 is EMSGSIZE */
#define SEQ_BUF (256*1024)      /* host buffers hold a whole frame, so a complete frame is always deliverable */
struct seq_hdr {uint32_t magic,len,nfds,seqmask;};
static int setup(int fd,int type,unsigned sxflags){
    if(fcntl(fd,F_SETFD,FD_CLOEXEC)<0)return -1;
    if(type&0x800){int f=fcntl(fd,F_GETFL);if(f<0||fcntl(fd,F_SETFL,f|O_NONBLOCK)<0)return -1;}
#ifdef __APPLE__
    int one=1;if(setsockopt(fd,SOL_SOCKET,SO_NOSIGPIPE,&one,sizeof(one))<0)return -1;
#endif
    if(sxflags&NVG_SOCK_SEQPACKET){
        int b=SEQ_BUF;
        if(setsockopt(fd,SOL_SOCKET,SO_SNDBUF,&b,sizeof b)<0||setsockopt(fd,SOL_SOCKET,SO_RCVBUF,&b,sizeof b)<0)return -1;
    }
    return 0;
}
int nvg_guest_socket(int domain,int type,int protocol){
    unsigned sx;int t=type_native(domain,type,protocol,&sx);if(t<0)return -1;
    int old=errno,fd=socket(AF_UNIX,t,0),e=errno;errno=old;
    if(fd<0)return fail(err(e));
    int rc=setup(fd,type,sx);e=errno;errno=old;
    if(rc){drop(fd);return fail(err(e));}
    int g=nvg_guest_import_socket_flags(fd,!!(type&0x80000),sx);drop(fd);return g;
}
int nvg_guest_socketpair(int domain,int type,int protocol,int out[2]){
    if(!out)return fail(14);
    unsigned sx;int t=type_native(domain,type,protocol,&sx);if(t<0)return -1;
    int old=errno,p[2],rc=socketpair(AF_UNIX,t,0,p),e=errno;errno=old;
    if(rc)return fail(err(e));
    if(setup(p[0],type,sx)||setup(p[1],type,sx)){e=errno;errno=old;drop(p[0]);drop(p[1]);return fail(err(e));}
    errno=old;
    int a=nvg_guest_import_socket_flags(p[0],!!(type&0x80000),sx),b=-1;
    if(a>=0)b=nvg_guest_import_socket_flags(p[1],!!(type&0x80000),sx);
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
static ssize_t seq_send_buf(int fd,int sx,const void *p,size_t n,int f);
static ssize_t seq_recv_buf(int fd,int sx,void *p,size_t n,int f);
ssize_t nvg_guest_send(int fd,const void *p,size_t n,int flags){
    int f=msg_flags(flags,0);if(f<0)return -1;
    unsigned sf=0;int sx=nvg_guest_sock_acquire(fd,&sf);if(sx<0)return -1;
    if(sx&&(sf&NVG_SOCK_SEQPACKET)){ssize_t r=seq_send_buf(fd,sx,p,n,f);int e=*nvg_errno_location();nvg_guest_sock_release(sx);*nvg_errno_location()=e;return r;}
    if(sx)nvg_guest_sock_release(sx);
    int host=nvg_guest_pin_native(fd);if(host<0)return -1;
    int old=errno;ssize_t rc=send(host,p,n,f);int e=errno;errno=old;drop(host);
    return rc<0?fail(err(e)):rc;
}
ssize_t nvg_guest_recv(int fd,void *p,size_t n,int flags){
    int f=msg_flags(flags,1);if(f<0)return -1;
    unsigned sf=0;int sx=nvg_guest_sock_acquire(fd,&sf);if(sx<0)return -1;
    if(sx&&(sf&NVG_SOCK_SEQPACKET)){ssize_t r=seq_recv_buf(fd,sx,p,n,f);int e=*nvg_errno_location();nvg_guest_sock_release(sx);*nvg_errno_location()=e;return r;}
    if(sx)nvg_guest_sock_release(sx);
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
/* NVG_EVENT_TRACE=1 (diagnostics of submit -> fence latency, 2508c38b:docs/historico/fence-latency.md): one line per guest poll that
 * includes RM event files, with the guest's return address (the parser maps it to a module from the loader's
 * "mapped NAME base= span=" lines), the RM and host descriptor counts, the timeout asked, how many RM files were
 * ready and the time spent, the guest event fds polled (a * marks a ready one) and the start time on CLOCK_MONOTONIC
 * (us), to line polls up with the submits. Observation only: the wait itself is unchanged. nvg_guest_ppoll passes its own caller. */
_Thread_local const void *nvg_guest_poll_caller;
static int event_trace_on(void){static int on=-1;if(on<0){const char *e=getenv("NVG_EVENT_TRACE");on=e&&e[0]=='1'&&!e[1];}return on;}
static int64_t trace_clock_us(void){
    struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t))return -1;
    return (int64_t)t.tv_sec*1000000+t.tv_nsec/1000;
}
static void event_trace(const void *caller,size_t rm,size_t hosts,int timeout,const int *fds,const int16_t *rev,int64_t t0,int error){
    int saved=errno,ready=0;int64_t t1=trace_clock_us();
    char list[64];size_t used=0;list[0]=0;
    for(size_t k=0;k<rm;k++){
        if(rev[k])ready++;
        if(k<6&&used<sizeof list-12)used+=(size_t)snprintf(list+used,sizeof list-used,"%s%d%s",k?",":"",fds[k],rev[k]?"*":"");
    }
    fprintf(stderr,"NVG_EVENT_POLL caller=%p thread=%p rm=%zu host=%zu timeout_ms=%d ready=%d waited_us=%lld error=%d fds=%s t_us=%lld\n",
            caller,(void*)pthread_self(),rm,hosts,timeout,ready,(long long)(t0<0||t1<0?-1:t1-t0),error,list,(long long)t0);
    errno=saved;
}
int nvg_guest_poll(struct nvg_pollfd *g,size_t n,int timeout){
    const void *caller=nvg_guest_poll_caller?nvg_guest_poll_caller:__builtin_return_address(0);
    nvg_guest_poll_caller=NULL;
    if(n>LIMIT)return fail(22);
    if(n&&!g)return fail(14);
    struct pollfd p[LIMIT];int16_t result[LIMIT]={0};int full[LIMIT]={0};int ge=*nvg_errno_location(),invalid=0,error=0;
    int fds[128];int16_t ev[128],rev[128];size_t map[128],m=0,hosts=0;
    for(size_t i=0;i<n;i++){p[i].fd=-1;p[i].events=0;p[i].revents=0;}
    for(size_t i=0;i<n;i++){
        if(g[i].fd<0)continue;
        if((uint16_t)g[i].events&~(1|2|4|8|16|32)){error=95;break;}
        if(nvg_guest_device_role(g[i].fd)==2){
            if(m==128){error=22;break;}
            map[m]=i;fds[m]=g[i].fd;ev[m]=g[i].events;m++;continue;
        }
        int fd=nvg_guest_pin_ready(g[i].fd,&full[i]);
        if(fd<0){
            int e=*nvg_errno_location();
            if(e==9){result[i]=32;invalid++;continue;}
            error=e;break;
        }
        p[i].fd=fd;p[i].events=poll_in((uint16_t)g[i].events);hosts++;
    }
    int rc=-1;int64_t trace_t0=m&&!error&&event_trace_on()?trace_clock_us():-2;
    for(size_t k=0;k<m;k++)rev[k]=0;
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
        /* A call that sits here for a long time (a driver thread waiting on an RM event and a pipe) used to wake 500 times a
         * second, twice (the host poll, then the IOConnect that samples the event count): K1 24H241 16:54, ~1250 wakes/s
         * per GPU process. The slice grows while nothing happens (2, 4, 8, then 16 ms), and a call that returns starts
         * again at 2 ms, so an event after a pause waits 16 ms at the most. */
        unsigned idle=0;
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
            idle++;
            int cap=idle<16?2:idle<32?4:idle<48?8:16;
            slice=deadline<0||deadline-now>cap?cap:(int)(deadline-now);
        }
    }
    for(size_t i=0;i<n;i++)drop(p[i].fd);
    if(trace_t0!=-2)event_trace(caller,m,hosts,timeout,fds,rev,trace_t0,error);
    if(error)return fail(error);
    rc=0;
    /* an eventfd at UINT64_MAX-1 is not writable on Linux even though its readiness socket is */
    for(size_t i=0;i<n;i++){g[i].revents=result[i]|(int16_t)(poll_out(p[i].revents)&~(full[i]?4:0));if(g[i].revents)rc++;}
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
    int pins[LIMIT],full[LIMIT]={0},hi=-1,error=0;
    for(int i=0;i<n;i++)pins[i]=-1;
    fd_set nr,nw,nx;FD_ZERO(&nr);FD_ZERO(&nw);FD_ZERO(&nx);
    for(int i=0;i<n;i++){
        if(!bit(r,i)&&!bit(w,i)&&!bit(x,i))continue;
        int p=nvg_guest_pin_ready(i,&full[i]);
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
            if(bit(w,i)&&FD_ISSET(p,&nw)&&!full[i]){set(&gw,i);count++;}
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

/* Linux sockaddr_un starts with uint16_t family; Darwin has length/family bytes.
 * Stage 149: Linux abstract names (sun_path[0]==0, the name is the next addrlen-3 bytes, NUL bytes included) have no
 * Darwin equivalent. They are bound under a private per-user directory (the user's confstr temp dir + "nvg-abstract",
 * mode 0700, owned by this uid, checked on every use) as a socket file named by the SHA-256 of the name, so equal names
 * meet and no other user can reach or squat them. The file goes when the last descriptor of the binding process closes
 * (guest_fd.c socket extras) and a stale one (nobody listening) is replaced on bind. */
#ifdef __APPLE__
static int abstract_address(const unsigned char *name,size_t len,struct sockaddr_un *out,socklen_t *outlen){
    char tmp[PATH_MAX],dir[PATH_MAX];size_t n=confstr(_CS_DARWIN_USER_TEMP_DIR,tmp,sizeof tmp);
    if(!n||n>sizeof tmp)return fail(5);
    if(snprintf(dir,sizeof dir,"%s%snvg-abstract",tmp,tmp[n-2]=='/'?"":"/")>=(int)sizeof dir)return fail(36);
    int old=errno;
    if(mkdir(dir,0700)&&errno!=EEXIST){int e=errno;errno=old;return fail(err(e));}
    struct stat st;int rc=lstat(dir,&st);errno=old;
    if(rc||!S_ISDIR(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&077))return fail(13);
    unsigned char d[CC_SHA256_DIGEST_LENGTH];CC_SHA256(name,(CC_LONG)len,d);
    char hex[33];for(int i=0;i<16;i++)snprintf(hex+2*i,3,"%02x",d[i]);
    memset(out,0,sizeof(*out));out->sun_family=AF_UNIX;
    int k=snprintf(out->sun_path,sizeof(out->sun_path),"%s/%s",dir,hex);
    if(k<0||(size_t)k>=sizeof(out->sun_path))return fail(36);
    *outlen=(socklen_t)(offsetof(struct sockaddr_un,sun_path)+(size_t)k+1);out->sun_len=(uint8_t)*outlen;
    return 0;
}
#endif
static int unix_address(const void *p,uint32_t n,struct sockaddr_un *out,socklen_t *len,int *abstract){
    *abstract=0;
    if(!p)return fail(14);
    if(n<3||n>110)return fail(22);
    uint16_t family;memcpy(&family,p,2);
    if(family!=1)return fail(97);
    const char *path=(const char*)p+2;
    if(!path[0]){
        *abstract=1;
#ifdef __APPLE__
        return abstract_address((const unsigned char*)path+1,n-3,out,len);
#else
        memset(out,0,sizeof(*out));out->sun_family=AF_UNIX;memcpy(out->sun_path,path,n-2);
        *len=(socklen_t)(offsetof(struct sockaddr_un,sun_path)+n-2);return 0;
#endif
    }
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
    struct sockaddr_un address;socklen_t len;int abstract;
    if(unix_address(p,n,&address,&len,&abstract))return -1;
    int host=nvg_guest_pin_native(fd);if(host<0)return -1;
    int old=errno,lk=-1,rc,e;
#ifdef __APPLE__
    if(abstract&&!connecting){
        /* Who owns a name: an flock on "<name>.lock", held while the binding socket lives (released by the kernel when
         * its process dies). Held elsewhere: EADDRINUSE. Free: any socket file left by a dead owner is replaced. */
        char lockpath[PATH_MAX];snprintf(lockpath,sizeof lockpath,"%s.lock",address.sun_path);
        /* The owner removes "<name>.lock" when the name goes away (guest_fd.c sx_release_name). A binder that locked
         * an inode which is no longer at that path raced with such a removal and tries again on the current file. */
        for(int tries=0;;tries++){
            lk=open(lockpath,O_RDWR|O_CREAT|O_CLOEXEC|O_NOFOLLOW,0600);
            if(lk<0){e=errno;errno=old;drop(host);return fail(err(e));}
            if(flock(lk,LOCK_EX|LOCK_NB)){e=errno==EWOULDBLOCK?EADDRINUSE:errno;drop(lk);errno=old;drop(host);return fail(err(e));}
            struct stat held,named;
            if(!fstat(lk,&held)&&!lstat(lockpath,&named)&&held.st_dev==named.st_dev&&held.st_ino==named.st_ino)break;
            drop(lk);lk=-1;
            if(tries==7){errno=old;drop(host);return fail(EADDRINUSE);}
        }
        (void)unlink(address.sun_path);
    }
#endif
    rc=connecting?connect(host,(struct sockaddr*)&address,len):bind(host,(struct sockaddr*)&address,len);
    e=errno;
#ifdef __APPLE__
    if(abstract&&connecting&&rc<0&&e==ENOENT)e=ECONNREFUSED;   /* Linux: no socket bound to that abstract name */
    errno=old;drop(host);
    if(lk>=0){
        if(rc<0){drop(lk);return fail(err(e));}
        if(nvg_guest_sock_bound(fd,address.sun_path,lk)){int ge=*nvg_errno_location();(void)unlink(address.sun_path);drop(lk);errno=old;return fail(ge);}
    }
#else
    errno=old;drop(host);(void)abstract;(void)lk;
#endif
    return rc<0?fail(err(e)):rc;
}
int nvg_guest_bind(int fd,const void *p,uint32_t n){return address_op(fd,p,n,0);}
int nvg_guest_connect(int fd,const void *p,uint32_t n){return address_op(fd,p,n,1);}
int nvg_guest_listen(int fd,int backlog){
    int host=nvg_guest_pin_native(fd);if(host<0)return -1;
    int old=errno,rc=listen(host,backlog),e=errno;errno=old;drop(host);
    return rc<0?fail(err(e)):rc;
}
/* The socket extras flags of fd (0 when it has none); -1 with errno for a bad descriptor. */
static int sock_flags(int fd,unsigned *flags){
    int sx=nvg_guest_sock_acquire(fd,flags);if(sx<0)return -1;
    if(sx)nvg_guest_sock_release(sx);
    return 0;
}
/* accept4(2): SOCK_CLOEXEC and SOCK_NONBLOCK. A connection accepted on a SEQPACKET listener is SEQPACKET. */
int nvg_guest_accept4(int fd,void *p,uint32_t *n,int flags){
    if(flags&~(0x80000|0x800))return fail(22);
    if(p&&!n)return fail(14);
    unsigned lf=0;if(sock_flags(fd,&lf))return -1;
    int host=nvg_guest_pin_native(fd);if(host<0)return -1;
    struct sockaddr_un address={0};socklen_t len=sizeof(address);
    int old=errno,accepted=accept(host,(struct sockaddr*)&address,&len),e=errno;errno=old;drop(host);
    if(accepted<0)return fail(err(e));
    if(setup(accepted,flags&0x800,lf&NVG_SOCK_SEQPACKET)){e=errno;errno=old;drop(accepted);return fail(err(e));}
    errno=old;
    uint8_t guest[110]={1,0};
    size_t count=0;
    if(len>offsetof(struct sockaddr_un,sun_path)){
        count=len-offsetof(struct sockaddr_un,sun_path);
        if(count>sizeof(address.sun_path))count=sizeof(address.sun_path);
        memcpy(guest+2,address.sun_path,count);
    }
    int g=nvg_guest_import_socket_flags(accepted,!!(flags&0x80000),lf&NVG_SOCK_SEQPACKET);drop(accepted);
    if(g<0)return -1;
    if(p){uint32_t needed=(uint32_t)(count+2),copy=*n<needed?*n:needed;memcpy(p,guest,copy);*n=needed;}
    return g;
}
int nvg_guest_accept(int fd,void *p,uint32_t *n){return nvg_guest_accept4(fd,p,n,0);}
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
    if(option==17){   /* SO_PEERCRED: struct ucred {pid, uid, gid} of the connected peer, from the kernel */
        int host=nvg_guest_pin_native(fd);if(host<0)return -1;
        int32_t cred[3];int old=errno,rc,e=0;
#ifdef __APPLE__
        struct xucred xu;socklen_t l=sizeof(xu);pid_t pid=0;
        rc=getsockopt(host,SOL_LOCAL,LOCAL_PEERCRED,&xu,&l);
        if(!rc&&(xu.cr_version!=XUCRED_VERSION||xu.cr_ngroups<1)){rc=-1;errno=EINVAL;}
        if(!rc){l=sizeof(pid);rc=getsockopt(host,SOL_LOCAL,LOCAL_PEERPID,&pid,&l);}
        if(!rc){cred[0]=pid;cred[1]=(int32_t)xu.cr_uid;cred[2]=(int32_t)xu.cr_groups[0];}
#else
        struct ucred uc;socklen_t l=sizeof(uc);rc=getsockopt(host,SOL_SOCKET,SO_PEERCRED,&uc,&l);
        if(!rc){cred[0]=uc.pid;cred[1]=(int32_t)uc.uid;cred[2]=(int32_t)uc.gid;}
#endif
        if(rc)e=errno;
        errno=old;drop(host);
        if(rc)return fail(err(e));
        uint32_t copy=*n<12?*n:12;memcpy(p,cred,copy);*n=copy;return 0;
    }
    if(*n<4)return fail(22);
    if(option==3){   /* SO_TYPE: the Linux type the guest created */
        unsigned sf=0;if(sock_flags(fd,&sf))return -1;
        int32_t type=5;
        if(!(sf&NVG_SOCK_SEQPACKET)){
            int host=nvg_guest_pin_native(fd);if(host<0)return -1;
            int t=0;socklen_t l=sizeof(t);int old=errno,rc=getsockopt(host,SOL_SOCKET,SO_TYPE,&t,&l),e=errno;errno=old;drop(host);
            if(rc)return fail(err(e));
            type=t==SOCK_STREAM?1:t==SOCK_DGRAM?2:t==SOCK_SEQPACKET?5:0;
            if(!type)return fail(95);
        }
        memcpy(p,&type,4);*n=4;return 0;
    }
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
#define IOV_LIMIT 1024   /* Linux UIO_MAXIOV */
#define RIGHTS_LIMIT 253   /* Linux SCM_MAX_FD */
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
/* ---------- Stage 149: SEQPACKET frames over a Darwin STREAM socket ----------
 * One sendmsg = one frame: struct seq_hdr {magic, payload length, number of rights, which rights are SEQPACKET
 * sockets} then the payload; the rights travel as real SCM_RIGHTS on the frame's first byte. Senders on one open-file
 * description are serialised, so frames never interleave; a frame is written whole (a partial write is completed, a
 * failure after one is unrecoverable and shuts the socket down). Receivers are serialised too and always consume a whole
 * frame: bytes beyond the caller's buffer are discarded with MSG_TRUNC, as Linux does. A non-blocking receive takes a
 * frame only once all of it has arrived (FIONREAD), otherwise EAGAIN. A read of 0 bytes at a frame boundary is the
 * peer's orderly shutdown. MSG_PEEK is refused (EOPNOTSUPP) rather than approximated. */
static ssize_t seq_send(int fd,int sx,const struct iovec *iov,int iovcnt,const int *pins,size_t npins,unsigned seqmask,int f){
    size_t total=0;for(int i=0;i<iovcnt;i++)total+=iov[i].iov_len;
    if(total>SEQ_MAX)return fail(90);
    struct seq_hdr h={SEQ_MAGIC,(uint32_t)total,(uint32_t)npins,seqmask};
    struct iovec v[IOV_LIMIT+1];v[0].iov_base=&h;v[0].iov_len=sizeof(h);
    for(int i=0;i<iovcnt;i++)v[i+1]=iov[i];
    struct msghdr m={0};m.msg_iov=v;m.msg_iovlen=iovcnt+1;
    union control_buffer control;memset(&control,0,sizeof(control));
    if(npins){
        m.msg_control=control.bytes;m.msg_controllen=(socklen_t)CMSG_SPACE(npins*sizeof(int));
        struct cmsghdr *c=CMSG_FIRSTHDR(&m);c->cmsg_len=CMSG_LEN(npins*sizeof(int));
        c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;memcpy(CMSG_DATA(c),pins,npins*sizeof(int));
    }
    int host=nvg_guest_pin_native(fd);if(host<0)return -1;
    nvg_guest_sock_lock(sx,0,1);
    int old=errno,e=0,first=1;size_t left=sizeof(h)+total;
    while(left){
        ssize_t rc=sendmsg(host,&m,first?f:(f&~MSG_DONTWAIT));
        if(rc<0){
            e=errno;
            if(first)break;   /* nothing of the frame left: report as Linux would (EAGAIN, EPIPE, ...) */
            if(e==EINTR)continue;
            if(e==EAGAIN){struct pollfd pf={host,POLLOUT,0};(void)poll(&pf,1,-1);continue;}
            (void)shutdown(host,SHUT_RDWR);e=ECONNRESET;break;   /* frame cut: the stream cannot carry more */
        }
        first=0;m.msg_control=NULL;m.msg_controllen=0;left-=(size_t)rc;
        while(rc>0&&m.msg_iovlen){
            if((size_t)rc>=m.msg_iov[0].iov_len){rc-=(ssize_t)m.msg_iov[0].iov_len;m.msg_iov++;m.msg_iovlen--;}
            else{m.msg_iov[0].iov_base=(char*)m.msg_iov[0].iov_base+rc;m.msg_iov[0].iov_len-=(size_t)rc;rc=0;}
        }
    }
    nvg_guest_sock_lock(sx,0,0);errno=old;drop(host);
    return left?fail(err(e)):(ssize_t)total;
}
/* Reads one frame into m (its iov and control buffer). Returns the payload bytes stored; *trunc when the payload did
 * not fit; *nfds and *seqmask from the header. */
static ssize_t seq_recv(int fd,int sx,struct msghdr *m,int f,int *trunc,unsigned *nfds,unsigned *seqmask){
    *trunc=0;*nfds=0;*seqmask=0;
    if(f&MSG_PEEK)return fail(95);
    int host=nvg_guest_pin_native(fd);if(host<0)return -1;
    nvg_guest_sock_lock(sx,1,1);
    int old=errno,e=0;ssize_t out=-1;struct seq_hdr h;
    socklen_t ctlcap=m->msg_controllen;m->msg_controllen=0;m->msg_flags=0;
    int fl=fcntl(host,F_GETFL),nb=(f&MSG_DONTWAIT)||(fl>=0&&(fl&O_NONBLOCK));
    if(nb){
        int avail=0;
        if(ioctl(host,FIONREAD,&avail)<0){e=errno;goto done;}
        if(avail<(int)sizeof(h)){
            char b;ssize_t r=recv(host,&b,1,MSG_PEEK|MSG_DONTWAIT);
            if(r==0){out=0;goto done;}
            e=r<0?errno:EAGAIN;goto done;
        }
        if(recv(host,&h,sizeof(h),MSG_PEEK|MSG_DONTWAIT)!=(ssize_t)sizeof(h)){e=EAGAIN;goto done;}
        if(h.magic!=SEQ_MAGIC||h.len>SEQ_MAX){e=ECONNRESET;goto done;}
        if((size_t)avail<sizeof(h)+h.len){e=EAGAIN;goto done;}
    }
    {   /* the header, with the frame's rights */
        struct iovec hv={&h,sizeof(h)};struct msghdr hm={0};hm.msg_iov=&hv;hm.msg_iovlen=1;
        hm.msg_control=m->msg_control;hm.msg_controllen=ctlcap;
        size_t got=0;
        for(;;){
            ssize_t r=recvmsg(host,&hm,MSG_WAITALL);
            if(r<0){
                if(got&&(errno==EINTR||errno==EAGAIN)){struct pollfd pf={host,POLLIN,0};if(errno==EAGAIN)(void)poll(&pf,1,-1);continue;}
                e=errno;goto done;
            }
            if(!got){m->msg_controllen=hm.msg_controllen;m->msg_flags=hm.msg_flags;hm.msg_control=NULL;hm.msg_controllen=0;}
            if(r==0){if(!got){out=0;goto done;}e=ECONNRESET;goto broken;}
            got+=(size_t)r;if(got==sizeof(h))break;
            hv.iov_base=(char*)&h+got;hv.iov_len=sizeof(h)-got;
        }
    }
    if(h.magic!=SEQ_MAGIC||h.len>SEQ_MAX||h.nfds>RIGHTS_LIMIT){e=ECONNRESET;goto broken;}
    *nfds=h.nfds;*seqmask=h.seqmask;
    {   /* the payload: what fits in the caller's buffers, then the rest discarded */
        size_t cap=0;for(int i=0;i<(int)m->msg_iovlen;i++)cap+=m->msg_iov[i].iov_len;
        size_t want=h.len<cap?h.len:cap,acc=0;
        struct iovec pv[IOV_LIMIT];int pn=0;
        for(int i=0;i<(int)m->msg_iovlen&&acc<want;i++){
            pv[pn]=m->msg_iov[i];if(acc+pv[pn].iov_len>want)pv[pn].iov_len=want-acc;
            acc+=pv[pn].iov_len;if(pv[pn].iov_len)pn++;
        }
        struct msghdr pm={0};pm.msg_iov=pv;pm.msg_iovlen=pn;
        size_t done_b=0;
        while(done_b<want){
            ssize_t r=recvmsg(host,&pm,MSG_WAITALL);
            if(r<0){if(errno==EINTR)continue;if(errno==EAGAIN){struct pollfd pf={host,POLLIN,0};(void)poll(&pf,1,-1);continue;}e=errno;goto broken;}
            if(r==0){e=ECONNRESET;goto broken;}
            done_b+=(size_t)r;
            while(r>0&&pm.msg_iovlen){
                if((size_t)r>=pm.msg_iov[0].iov_len){r-=(ssize_t)pm.msg_iov[0].iov_len;pm.msg_iov++;pm.msg_iovlen--;}
                else{pm.msg_iov[0].iov_base=(char*)pm.msg_iov[0].iov_base+r;pm.msg_iov[0].iov_len-=(size_t)r;r=0;}
            }
        }
        size_t rest=h.len-want;char scratch[4096];
        while(rest){
            ssize_t r=recv(host,scratch,rest<sizeof(scratch)?rest:sizeof(scratch),MSG_WAITALL);
            if(r<0){if(errno==EINTR)continue;if(errno==EAGAIN){struct pollfd pf={host,POLLIN,0};(void)poll(&pf,1,-1);continue;}e=errno;goto broken;}
            if(r==0){e=ECONNRESET;goto broken;}
            rest-=(size_t)r;
        }
        *trunc=h.len>cap;out=(ssize_t)want;goto done;
    }
broken:
    (void)shutdown(host,SHUT_RDWR);   /* a cut frame: no later message could be framed */
done:
    nvg_guest_sock_lock(sx,1,0);errno=old;drop(host);
    if(out<0){
        /* close any rights that came with a frame we are not delivering */
        struct msghdr tmp=*m;
        for(struct cmsghdr *c=tmp.msg_controllen?CMSG_FIRSTHDR(&tmp):NULL;c;c=CMSG_NXTHDR(&tmp,c))
            if(c->cmsg_level==SOL_SOCKET&&c->cmsg_type==SCM_RIGHTS)
                for(size_t i=0;i<(c->cmsg_len-CMSG_LEN(0))/sizeof(int);i++){int x;memcpy(&x,CMSG_DATA(c)+i*sizeof(int),sizeof(int));drop(x);}
        m->msg_controllen=0;
        return fail(err(e));
    }
    return out;
}
static ssize_t seq_send_buf(int fd,int sx,const void *p,size_t n,int f){
    struct iovec v={(void*)p,n};return seq_send(fd,sx,&v,1,NULL,0,0,f);
}
/* recv(2)/read(2) on a SEQPACKET socket: rights sent with the frame are closed, as Linux does without a control buffer. */
static ssize_t seq_recv_buf(int fd,int sx,void *p,size_t n,int f){
    struct iovec v={p,n};struct msghdr m={0};m.msg_iov=&v;m.msg_iovlen=1;
    union control_buffer control;memset(&control,0,sizeof(control));m.msg_control=control.bytes;m.msg_controllen=sizeof(control.bytes);
    int trunc;unsigned nfds,mask;ssize_t r=seq_recv(fd,sx,&m,f,&trunc,&nfds,&mask);
    if(r>=0&&m.msg_controllen){
        for(struct cmsghdr *c=CMSG_FIRSTHDR(&m);c;c=CMSG_NXTHDR(&m,c))
            if(c->cmsg_level==SOL_SOCKET&&c->cmsg_type==SCM_RIGHTS)
                for(size_t i=0;i<(c->cmsg_len-CMSG_LEN(0))/sizeof(int);i++){int x;memcpy(&x,CMSG_DATA(c)+i*sizeof(int),sizeof(int));drop(x);}
    }
    return r;
}
static ssize_t seq_rw(int fd,void *p,size_t n,int writing){return writing?nvg_guest_send(fd,p,n,0):nvg_guest_recv(fd,p,n,0);}
__attribute__((constructor)) static void seq_install(void){nvg_guest_seq_io_hook(seq_rw);}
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
    unsigned sf=0;int sx=nvg_guest_sock_acquire(fd,&sf);
    if(sx<0){drop_many(pins,count);return -1;}
    if(sx&&(sf&NVG_SOCK_SEQPACKET)){
        unsigned mask=0;
        for(size_t i=0;i<count;i++){
            int32_t guest;memcpy(&guest,(const char*)g->control+16+i*4,4);
            unsigned pf=0;if(!sock_flags(guest,&pf)&&(pf&NVG_SOCK_SEQPACKET))mask|=1u<<i;
        }
        ssize_t r=seq_send(fd,sx,iov,(int)g->iovlen,pins,count,mask,f);int e=*nvg_errno_location();
        nvg_guest_sock_release(sx);drop_many(pins,count);*nvg_errno_location()=e;return r;
    }
    if(sx)nvg_guest_sock_release(sx);
    int host=nvg_guest_pin_native(fd);
    if(host<0){drop_many(pins,count);return -1;}
    int old=errno;ssize_t rc=sendmsg(host,&msg,f);int e=errno;errno=old;
    drop(host);drop_many(pins,count);
    return rc<0?fail(err(e)):rc;
}
static int received_fd(int fd,int cloexec,int seq){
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
        return nvg_guest_import_socket_flags(fd,cloexec,seq?NVG_SOCK_SEQPACKET:0);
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
    int ge=*nvg_errno_location();
    unsigned sf=0,nfds=0,seqmask=0;int sx=nvg_guest_sock_acquire(fd,&sf),seq=0,trunc=0;ssize_t rc;
    if(sx<0)return -1;
    if(sx&&(sf&NVG_SOCK_SEQPACKET)){
        seq=1;rc=seq_recv(fd,sx,&msg,f,&trunc,&nfds,&seqmask);int e=*nvg_errno_location();nvg_guest_sock_release(sx);
        if(rc<0)return fail(e);
    }else{
        if(sx)nvg_guest_sock_release(sx);
        int host=nvg_guest_pin_native(fd);if(host<0)return -1;
        int old=errno;
        rc=recvmsg(host,&msg,f);int e=errno;errno=old;drop(host);
        if(rc<0)return fail(err(e));
    }
    int outflags=trunc?0x20:0,discard=0;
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
    if(seq&&count!=nfds)discard=1;   /* the rights the frame announced, exactly */
    size_t actual=16+count*4,aligned=(actual+7)&~(size_t)7,used=0;
    if(count&&g->controllen<actual)discard=1;
    if(count&&!discard){
        size_t imported=0;
        for(;imported<count;imported++){
            guest[imported]=received_fd(native[imported],cloexec,seq&&((seqmask>>imported)&1));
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
