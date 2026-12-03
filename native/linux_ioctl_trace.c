/* Linux-only observation shim. No RM requests created or modified.
 * Exact public ABI fields, no nested pointer dereference or pointer logging. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>

static int (*real_ioctl)(int,unsigned long,...);
static pthread_once_t once=PTHREAD_ONCE_INIT;
static _Atomic unsigned long long seq;
static void resolve(void){real_ioctl=dlsym(RTLD_NEXT,"ioctl");}
static int copy_local(void *out,const void *in,size_t n){
    struct iovec dst={out,n},src={(void*)in,n};
    return process_vm_readv(getpid(),&dst,1,&src,1,0)==(ssize_t)n;
}
static uint32_t u32(const unsigned char *b,size_t off){
    uint32_t x;memcpy(&x,b+off,4);return x;
}
static uint64_t u64(const unsigned char *b,size_t off){
    uint64_t x;memcpy(&x,b+off,8);return x;
}
static int nvidia_fd(int fd){
    char link[64],path[256];
    snprintf(link,sizeof(link),"/proc/self/fd/%d",fd);
    ssize_t n=readlink(link,path,sizeof(path)-1);
    if(n<0)return 0;
    path[n]=0;return !strncmp(path,"/dev/nvidia",11);
}
int ioctl(int fd,unsigned long req,...){
    /* Linux x86_64 ioctl libc ABI uses the third register as an argument.
     * Observe only NVIDIA fds; all calls retain the original request/arg. */
    va_list ap;va_start(ap,req);void *arg=va_arg(ap,void*);va_end(ap);
    int original=errno;
    pthread_once(&once,resolve);
    unsigned char in[184]={0},out[184]={0};
    size_t bytes=0;int status_off=-1;
    const char *kind="ioctl";
    if(req==0xc030462bUL){kind="alloc";bytes=48;status_off=40;}
    else if(req==0xc020462bUL){kind="alloc";bytes=32;status_off=28;}
    else if(req==0xc020462aUL){kind="control";bytes=32;status_off=28;}
    else if(req==0xc0104629UL){kind="free";bytes=16;status_off=12;}
    else if(req==0xc0b8464aUL){kind="heap";bytes=184;status_off=20;}
    int trace=nvidia_fd(fd);
    unsigned long long id=trace?atomic_fetch_add(&seq,1):0;
    int have=trace&&bytes&&arg&&copy_local(in,arg,bytes);
    errno=original;
    int rc=real_ioctl?real_ioctl(fd,req,arg):(int)syscall(SYS_ioctl,fd,req,arg);
    int saved=errno;
    if(trace){
        int after=have&&copy_local(out,arg,bytes);
        long long selector=-1,status=-1;
        unsigned size=0,flags=0;
        if(have){
            if(!strcmp(kind,"alloc")){
                selector=u32(in,12);size=u32(in,bytes==48?32:24);
                if(bytes==48)flags=u32(in,36);
            }else if(!strcmp(kind,"control")){
                selector=u32(in,8);flags=u32(in,12);size=u32(in,24);
            }else if(!strcmp(kind,"heap"))selector=u32(in,8);
        }
        if(after&&rc==0&&status_off>=0)status=u32(out,(size_t)status_off);
        char extra[256]="";
        if(have&&!strcmp(kind,"heap")){
            if(selector==5)snprintf(extra,sizeof(extra),",\"attr\":%u",u32(in,40));
            else if(selector==2)snprintf(extra,sizeof(extra),
                ",\"type\":%u,\"alloc_flags\":%u,\"attr\":%u,\"alloc_size\":%llu,\"alignment\":%llu,\"attr2\":%u",
                u32(in,48),u32(in,52),u32(in,56),(unsigned long long)u64(in,88),
                (unsigned long long)u64(in,96),u32(in,144));
            else if(selector==18)snprintf(extra,sizeof(extra),
                ",\"type\":%u,\"attr\":%u,\"align_flags\":%u,\"align_size\":%llu",
                u32(in,40),u32(in,44),u32(in,48),(unsigned long long)u64(in,56));
        }
        char line[640];int n=snprintf(line,sizeof(line),
            "NVG_REF {\"pid\":%d,\"tid\":%ld,\"seq\":%llu,\"fd\":%d,\"request\":%lu,\"kind\":\"%s\",\"selector\":%lld,\"size\":%u,\"flags\":%u,\"rc\":%d,\"errno\":%d,\"status\":%lld,\"header_read\":%s%s}\n",
            getpid(),syscall(SYS_gettid),id,fd,req,kind,selector,size,flags,rc,rc<0?saved:0,status,have?"true":"false",extra);
        if(n>0&&(size_t)n<sizeof(line))(void)write(STDERR_FILENO,line,(size_t)n);
    }
    errno=saved;return rc;
}
