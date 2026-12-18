/* Intel SysV stdio adapters: FILE is opaque, never a glibc struct.
 * Only standard format conversions; GNU extensions and %n are refused.
 * No device-descriptor namespace or vendor execution in this gate. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <limits.h>
#include <stdarg.h>
#include <string.h>
#include <errno.h>
#include <wchar.h>
#include <pthread.h>
#include <sys/types.h>
_Static_assert(sizeof(va_list)==24 && sizeof(off_t)==8 && sizeof(long)==8,"x86-64 SysV ABI required");
#include "io_trace.h"
NVG_IO_ENABLE(nvg_stdio_trace_enable)
int *nvg_errno_location(void);
static int map_errno(int e){
    switch(e){
        case EPERM:return 1;case ENOENT:return 2;case EINTR:return 4;
        case EIO:return 5;case ENXIO:return 6;case EBADF:return 9;
        case EAGAIN:return 11;case ENOMEM:return 12;case EACCES:return 13;
        case EFAULT:return 14;case EBUSY:return 16;case EEXIST:return 17;
        case ENODEV:return 19;case ENOTDIR:return 20;case EISDIR:return 21;
        case EINVAL:return 22;case ENFILE:return 23;case EMFILE:return 24;
        case EFBIG:return 27;case ENOSPC:return 28;case ESPIPE:return 29;
        case EROFS:return 30;case EPIPE:return 32;case ERANGE:return 34;
        case ENAMETOOLONG:return 36;case EOVERFLOW:return 75;case EILSEQ:return 84;
        default:return 5;
    }
}
static int begin(void){int old=errno;errno=0;return old;}
static void end(int old){int e=errno;errno=old;if(e)*nvg_errno_location()=map_errno(e);}
static int invalid(void){*nvg_errno_location()=22;return -1;}
static FILE *streams[3];
static pthread_once_t streams_once=PTHREAD_ONCE_INIT;
static void init_streams(void){streams[0]=stdin;streams[1]=stdout;streams[2]=stderr;}
void *nvg_stdio_slot(unsigned index){
    if(index>=3||pthread_once(&streams_once,init_streams))return NULL;
    return &streams[index];
}
/* Only mode strings with portable semantics. Linux e/c/m extensions
 * require a separately audited descriptor bridge. */
static int mode_ok(const char *s){
    if(!s)return 0;
    const char *m[]={"r","w","a","rb","wb","ab","r+","w+","a+","rb+","wb+","ab+","r+b","w+b","a+b"};
    for(size_t i=0;i<sizeof(m)/sizeof(m[0]);i++)if(!strcmp(s,m[i]))return 1;
    return 0;
}
/* /proc/meminfo for the guest. NVIDIA's GL/Vulkan core (eglcore, glcore 620.70.06) reads "MemTotal: %lu kB" and
 * MemAvailable from it (eglcore 0x97f4a0: open64 + read, so guest_fd.c serves the same text; fopen is kept too) to size the system-memory heap its pager moves device-local memory to; with no file it took
 * 1 GiB of RAM (heap1 = 1610612733 bytes on a 16+ GiB machine), so under VRAM pressure there was nowhere to page to
 * and it died on the failed allocation (No Man's Sky, final24: VRAM 2 -> 7.7 GiB while loading, SIGSEGV in eglcore).
 * The host's real figures in the Linux format, a snapshot taken at open; nothing else of procfs is claimed. */
#ifdef __APPLE__
#include <sys/sysctl.h>
#include <mach/mach.h>
int nvg_meminfo_text(char *out,size_t cap){
    uint64_t mem=0;size_t n=sizeof mem;
    if(sysctlbyname("hw.memsize",&mem,&n,NULL,0)||!mem)return -1;
    vm_statistics64_data_t vm;mach_msg_type_number_t cnt=HOST_VM_INFO64_COUNT;
    mach_port_t host=mach_host_self();
    kern_return_t kr=host_statistics64(host,HOST_VM_INFO64,(host_info64_t)&vm,&cnt);
    mach_port_deallocate(mach_task_self(),host);
    if(kr!=KERN_SUCCESS)return -1;
    const uint64_t page=(uint64_t)vm_kernel_page_size;
    uint64_t fr=(uint64_t)vm.free_count*page,av=((uint64_t)vm.free_count+vm.inactive_count+vm.purgeable_count)*page;
    if(av>mem)av=mem;
    if(fr>av)fr=av;
    struct xsw_usage sw;memset(&sw,0,sizeof sw);n=sizeof sw;
    (void)sysctlbyname("vm.swapusage",&sw,&n,NULL,0);
    int w=snprintf(out,cap,"MemTotal:       %llu kB\nMemFree:        %llu kB\nMemAvailable:   %llu kB\nSwapTotal:      %llu kB\nSwapFree:       %llu kB\n",
        (unsigned long long)(mem>>10),(unsigned long long)(fr>>10),(unsigned long long)(av>>10),
        (unsigned long long)(sw.xsu_total>>10),(unsigned long long)(sw.xsu_avail>>10));
    return w<0||(size_t)w>=cap?-1:w;
}
static FILE *open_meminfo(void){
    char text[512];int w=nvg_meminfo_text(text,sizeof text);
    if(w<0)return NULL;
    FILE *f=tmpfile();
    if(!f)return NULL;
    if(fwrite(text,1,(size_t)w,f)!=(size_t)w||fflush(f)||fseek(f,0,SEEK_SET)){fclose(f);return NULL;}
    return f;
}
#endif
FILE *nvg_fopen(const char *p,const char *m){
    if(!p||!mode_ok(m)){invalid();return NULL;}
#ifdef __APPLE__
    if(!strcmp(p,"/proc/meminfo")){
        if(m[0]!='r'||strchr(m,'+')){*nvg_errno_location()=13;return NULL;}
        int o=begin();FILE *v=open_meminfo();end(o);
        if(!v)*nvg_errno_location()=5;
        return v;
    }
#endif
    int old=begin();FILE *v=fopen(p,m);end(old);return v;
}
FILE *nvg_fopen64(const char *p,const char *m){return nvg_fopen(p,m);}
FILE *nvg_fdopen(int fd,const char *m){
    if(!mode_ok(m)){invalid();return NULL;}
    int old=begin();FILE *v=fdopen(fd,m);end(old);return v;
}
#define WRAP(T,N,ARGS,CALL) T nvg_##N ARGS {int old=begin();T v=CALL;end(old);return v;}
WRAP(int,fclose,(FILE *f),fclose(f))
WRAP(size_t,fread,(void *p,size_t s,size_t n,FILE *f),fread(p,s,n,f))
WRAP(size_t,fwrite,(const void *p,size_t s,size_t n,FILE *f),fwrite(p,s,n,f))
WRAP(int,ferror,(FILE *f),ferror(f))
WRAP(int,feof,(FILE *f),feof(f))
WRAP(int,fflush,(FILE *f),fflush(f))
WRAP(char *,fgets,(char *p,int n,FILE *f),fgets(p,n,f))
WRAP(int,fileno,(FILE *f),fileno(f))
WRAP(long,ftell,(FILE *f),ftell(f))
WRAP(int64_t,ftello,(FILE *f),ftello(f))
int64_t nvg_ftello64(FILE *f){return nvg_ftello(f);}
WRAP(int,fseek,(FILE *f,long o,int w),fseek(f,o,w))
WRAP(int,fseeko,(FILE *f,int64_t o,int w),fseeko(f,(off_t)o,w))
int nvg_fseeko64(FILE *f,int64_t o,int w){return nvg_fseeko(f,o,w);}
void nvg_rewind(FILE *f){int old=begin();rewind(f);end(old);}
WRAP(int,putc,(int c,FILE *f),putc(c,f))
WRAP(int,getc,(FILE *f),getc(f))
int nvg__IO_putc(int c,FILE *f){return nvg_putc(c,f);}
int nvg__IO_getc(FILE *f){return nvg_getc(f);}
WRAP(int,fputc,(int c,FILE *f),fputc(c,f))
WRAP(int,fputs,(const char *s,FILE *f),fputs(s,f))
WRAP(int,puts,(const char *s),puts(s))
WRAP(int,putchar,(int c),putchar(c))
WRAP(int,ungetc,(int c,FILE *f),ungetc(c,f))
WRAP(uint32_t,putwc,(uint32_t c,FILE *f),(uint32_t)putwc((wchar_t)c,f))
WRAP(uint32_t,getwc,(FILE *f),(uint32_t)getwc(f))
WRAP(uint32_t,ungetwc,(uint32_t c,FILE *f),(uint32_t)ungetwc((wint_t)c,f))
/* Conservative portable subset. Reject positional parameters, GNU %m,
 * %n, locale grouping, and ambiguous legacy scanf %a. */
static int digit(char c){return c>='0'&&c<='9';}
static int oneof(char c,const char *set){return c&&strchr(set,c)!=NULL;}
static int fmt_ok(const char *p,int scanning,int iso){
    if(!p)return 0;
    while(*p){
        if(*p++!='%')continue;
        if(*p=='%'){p++;continue;}
        if(scanning){
            if(*p=='*')p++;
            while(digit(*p))p++;
        }else{
            while(oneof(*p,"-+ #0"))p++;
            if(*p=='*')p++;else while(digit(*p))p++;
            if(*p=='.'){p++;if(*p=='*')p++;else while(digit(*p))p++;}
        }
        int length=0;
        if(*p=='h'){p++;length=1;if(*p=='h'){p++;length=2;}}
        else if(*p=='l'){p++;length=3;if(*p=='l'){p++;length=4;}}
        else if(oneof(*p,"jztL")){length=*p=='L'?6:5;p++;}
        char c=*p;if(!c)return 0;p++;
        if(oneof(c,"diouxX")){if(length==6)return 0;continue;}
        if(oneof(c,"fFeEgGaA")){
            if(length!=0&&length!=3&&length!=6)return 0;
            if(scanning&&!iso&&oneof(c,"aA"))return 0;
            continue;
        }
        if(oneof(c,"cs")){if(length!=0&&length!=3)return 0;continue;}
        if(c=='p'){if(length)return 0;continue;}
        if(scanning&&c=='['){
            if(length!=0&&length!=3)return 0;
            if(*p=='^')p++;
            if(*p==']')p++;
            while(*p&&*p!=']')p++;
            if(!*p)return 0;
            p++;continue;
        }
        return 0;
    }
    return 1;
}
int nvg_vfprintf(FILE *f,const char *fmt,va_list ap){
    if(!fmt_ok(fmt,0,0))return invalid();
    int old=begin(),v=vfprintf(f,fmt,ap);end(old);return v;
}
int nvg_fprintf(FILE *f,const char *fmt,...){
    va_list ap;va_start(ap,fmt);int v=nvg_vfprintf(f,fmt,ap);va_end(ap);return v;
}
int nvg_printf(const char *fmt,...){
    va_list ap;va_start(ap,fmt);int v=nvg_vfprintf(stdout,fmt,ap);va_end(ap);return v;
}
static int render_snprintf(char *p,size_t n,const char *fmt,va_list ap){
    if(!fmt_ok(fmt,0,0))return invalid();
    int old=begin(),v=vsnprintf(p,n,fmt,ap);end(old);return v;
}
int nvg_vsnprintf(char *p,size_t n,const char *fmt,va_list ap){
    int v=render_snprintf(p,n,fmt,ap);
    /* Only explicit vsnprintf calls; exclude thousands of snprintf calls.
     * Do not read output on error or beyond the actual buffer capacity. */
    if(v<0)nvg_io_log("vsnprintf_error",fmt,256,v,*nvg_errno_location(),0);
    else if(p&&n){size_t count=(size_t)v<n?(size_t)v:n-1;
        nvg_io_log("vsnprintf",p,count<512?count:512,v,*nvg_errno_location(),n);}
    return v;
}
int nvg_snprintf(char *p,size_t n,const char *fmt,...){
    va_list ap;va_start(ap,fmt);int v=render_snprintf(p,n,fmt,ap);va_end(ap);return v;
}
int nvg_vsprintf(char *p,const char *fmt,va_list ap){
    if(!fmt_ok(fmt,0,0))return invalid();
    /* Avoid Darwin's deprecated vsprintf symbol. The guest ABI is still
     * unbounded: the caller must provide storage for the entire result. */
    int old=begin(),v=vsnprintf(p,(size_t)INT_MAX,fmt,ap);end(old);return v;
}
int nvg_sprintf(char *p,const char *fmt,...){
    va_list ap;va_start(ap,fmt);int v=nvg_vsprintf(p,fmt,ap);va_end(ap);return v;
}
static int scan(const char *p,const char *fmt,va_list ap,int iso){
    if(!fmt_ok(fmt,1,iso))return invalid();
    int old=begin(),v=vsscanf(p,fmt,ap);end(old);return v;
}
int nvg_sscanf(const char *p,const char *fmt,...){
    va_list ap;va_start(ap,fmt);int v=scan(p,fmt,ap,0);va_end(ap);return v;
}
int nvg___isoc99_sscanf(const char *p,const char *fmt,...){
    va_list ap;va_start(ap,fmt);int v=scan(p,fmt,ap,1);va_end(ap);return v;
}
/* Stage 146: plain glibc fscanf; GNU %a allocation is refused by fmt_ok(iso=0). */
int nvg_fscanf(FILE *f,const char *fmt,...){
    if(!fmt_ok(fmt,1,0))return invalid();
    va_list ap;va_start(ap,fmt);int old=begin(),v=vfscanf(f,fmt,ap);end(old);va_end(ap);return v;
}
int nvg___isoc99_fscanf(FILE *f,const char *fmt,...){
    if(!fmt_ok(fmt,1,1))return invalid();
    va_list ap;va_start(ap,fmt);int old=begin(),v=vfscanf(f,fmt,ap);end(old);va_end(ap);return v;
}

/* ---------- Stage 149 (NGX core, DLSS snippet) ---------- */
/* plain glibc vsscanf: same checks as sscanf (GNU %a allocation refused) */
int nvg_vsscanf(const char *p,const char *fmt,va_list ap){return scan(p,fmt,ap,0);}
/* glibc vswprintf, rendered by the host's in the C locale. The format must be ASCII so the narrow
 * conversion checker sees exactly what the host will parse; a longer result is -1 like glibc. */
#ifdef __APPLE__
#include <xlocale.h>
#endif
#include <locale.h>
static pthread_once_t wide_once=PTHREAD_ONCE_INIT;
static locale_t wide_c;
static void wide_init(void){wide_c=newlocale(LC_ALL_MASK,"C",NULL);}
int nvg_vswprintf(wchar_t *out,size_t n,const wchar_t *fmt,va_list ap){
    if(!fmt)return invalid();
    char narrow[1024];size_t i=0;
    for(;fmt[i];i++){
        if(i+1>=sizeof narrow||(uint32_t)fmt[i]>127){*nvg_errno_location()=95;return -1;}
        narrow[i]=(char)fmt[i];
    }
    narrow[i]=0;
    if(!fmt_ok(narrow,0,0))return invalid();
    int saved=errno;pthread_once(&wide_once,wide_init);errno=saved;
    if(!wide_c){*nvg_errno_location()=12;return -1;}
#ifdef __APPLE__
    int old=begin(),v=vswprintf_l(out,n,wide_c,fmt,ap);end(old);return v;
#else
    /* the Linux host-test build: glibc has no vswprintf_l; the C locale for this thread for the one call */
    locale_t prev=uselocale(wide_c);int old=begin(),v=vswprintf(out,n,fmt,ap);end(old);uselocale(prev);return v;
#endif
}
