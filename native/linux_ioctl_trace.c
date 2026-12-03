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
    else if(req==0xc01c4634UL){kind="dup";bytes=28;status_off=24;}
    else if(req==0xc08046d4UL){kind="attach_fd";bytes=128;}
    int trace=nvidia_fd(fd);
    unsigned long long id=trace?atomic_fetch_add(&seq,1):0;
    int have=trace&&bytes&&arg&&copy_local(in,arg,bytes);
    unsigned char export_in[24]={0};
    int have_export=have&&req==0xc020462aUL&&u32(in,8)==0x3d05&&u32(in,24)==24&&
        copy_local(export_in,(void*)(uintptr_t)u64(in,16),sizeof(export_in));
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
        char extra[512]="";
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
        if(have&&!strcmp(kind,"attach_fd")){
            unsigned count=0,first_slot=0;uint32_t first=0;
            for(unsigned k=0;k<32;k++)if(u32(in,k*4)){
                if(!count){first=u32(in,k*4);first_slot=k;}count++;
            }
            snprintf(extra,sizeof(extra),",\"gpu\":%u,\"nonzero\":%u,\"first_slot\":%u",first,count,first_slot);
        }
        size_t used=strlen(extra);
        if(have&&(!strcmp(kind,"alloc")||!strcmp(kind,"free")||!strcmp(kind,"dup")||!strcmp(kind,"heap")||!strcmp(kind,"control"))){
            int n=snprintf(extra+used,sizeof(extra)-used,
                ",\"client\":%u,\"object_or_parent\":%u",u32(in,0),u32(in,4));
            if(n>0&&(size_t)n<sizeof(extra)-used)used+=(size_t)n;
        }
        if(have&&!strcmp(kind,"alloc")){
            snprintf(extra+used,sizeof(extra)-used,",\"object_in\":%u,\"object_out\":%u,\"params_present\":%s",
                u32(in,8),after?u32(out,8):0,u64(in,16)?"true":"false");
        }else if(have&&!strcmp(kind,"dup")){
            snprintf(extra+used,sizeof(extra)-used,",\"object_in\":%u,\"object_out\":%u,\"source_client\":%u,\"source_object\":%u,\"dup_flags\":%u",
                u32(in,8),after?u32(out,8):0,u32(in,12),u32(in,16),u32(in,20));
        }else if(have&&!strcmp(kind,"heap")&&selector==2){
            snprintf(extra+used,sizeof(extra)-used,",\"memory_in\":%u,\"memory_out\":%u,\"vaspace\":%u,\"owner\":%u",
                u32(in,44),after?u32(out,44):0,u32(in,12),u32(in,40));
        }else if(have&&!strcmp(kind,"free")){
            snprintf(extra+used,sizeof(extra)-used,",\"object\":%u",u32(in,8));
        }else if(have_export){
            snprintf(extra+used,sizeof(extra)-used,",\"export_type\":%u,\"export_device\":%u,\"export_parent\":%u,\"export_object\":%u,\"export_fd\":%d,\"export_flags\":%u",
                u32(export_in,0),u32(export_in,4),u32(export_in,8),u32(export_in,12),(int32_t)u32(export_in,16),u32(export_in,20));
        }
        char line[1024];int n=snprintf(line,sizeof(line),
            "NVG_REF {\"pid\":%d,\"tid\":%ld,\"seq\":%llu,\"fd\":%d,\"request\":%lu,\"kind\":\"%s\",\"selector\":%lld,\"size\":%u,\"flags\":%u,\"rc\":%d,\"errno\":%d,\"status\":%lld,\"header_read\":%s%s}\n",
            getpid(),syscall(SYS_gettid),id,fd,req,kind,selector,size,flags,rc,rc<0?saved:0,status,have?"true":"false",extra);
        if(n>0&&(size_t)n<sizeof(line)){ssize_t written=write(STDERR_FILENO,line,(size_t)n);(void)written;}
    }
    errno=saved;return rc;
}
