/* Host facts in Linux x86-64 layouts. No invented Linux kernel version,
 * affinity mask, or glibc version. No resource-limit mutation. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include "system_bridge.h"
#include <unistd.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>
#include <sys/resource.h>
#include <pwd.h>
#include <errno.h>
#include <limits.h>
#include <sched.h>
#include <stdio.h>
#ifdef __APPLE__
#include <sys/sysctl.h>
#else
#include <sys/auxv.h>
#endif
#include "io_trace.h"
#include "nvg_note.h"   /* its refusals, in the system's log; its lines on stderr, only when asked for */
NVG_IO_ENABLE(nvg_system_trace_enable)
int *nvg_errno_location(void);
static int fail(int e){*nvg_errno_location()=e;return -1;}
static int err(int e){
    switch(e){case 0:return 0;case EPERM:return 1;case ENOENT:return 2;case ESRCH:return 3;
        case EINTR:return 4;case EIO:return 5;case EBADF:return 9;case EAGAIN:return 11;
        case ENOMEM:return 12;case EACCES:return 13;case EFAULT:return 14;case EINVAL:return 22;
        case EMFILE:return 24;case ENFILE:return 23;case ERANGE:return 34;
        case ENAMETOOLONG:return 36;case ENOSYS:return 38;case EOVERFLOW:return 75;
        case ENOTSUP:return 95;default:return 5;}
}
static long sysconf_impl(int name);
/* NVG_IO_TRACE: each sysconf the guest asks, with its Linux name and the answer. The page size (30) is asked
 * thousands of times and is constant, so it is not logged; it would spend the trace budget. */
long nvg_sysconf(int name){
    long v=sysconf_impl(name);
    if(name!=30)nvg_io_log("sysconf",NULL,0,v,v<0?*nvg_errno_location():0,(unsigned long)(unsigned)name);
    return v;
}
static long sysconf_impl(int name){
    int native;
    switch(name){
        case 0:native=_SC_ARG_MAX;break;
        case 1:native=_SC_CHILD_MAX;break;
        case 2:native=_SC_CLK_TCK;break;
        case 3:native=_SC_NGROUPS_MAX;break;
        case 4:native=_SC_OPEN_MAX;break;
        case 29:native=_SC_VERSION;break;
        case 30:native=_SC_PAGESIZE;break;
        case 60:native=_SC_IOV_MAX;break;
        case 69:native=_SC_GETGR_R_SIZE_MAX;break;
        case 70:native=_SC_GETPW_R_SIZE_MAX;break;
        case 71:native=_SC_LOGIN_NAME_MAX;break;
        case 74:native=_SC_THREAD_KEYS_MAX;break;
        case 75:native=_SC_THREAD_STACK_MIN;break;
        case 76:native=_SC_THREAD_THREADS_MAX;break;
        case 83:native=_SC_NPROCESSORS_CONF;break;
        case 84:native=_SC_NPROCESSORS_ONLN;break;
#ifdef __APPLE__
        case 85:{
            uint64_t bytes=0;size_t n=sizeof(bytes);
            int saved=errno,rc=sysctlbyname("hw.memsize",&bytes,&n,NULL,0),e=errno;errno=saved;
            if(rc)return fail(err(e));
            if(n!=sizeof(bytes))return fail(5);
            long page=sysconf_impl(30);if(page<=0)return -1;
            if(bytes/(uint64_t)page>LONG_MAX)return fail(75);
            return (long)(bytes/(uint64_t)page);
        }
        /* No reliable Linux-equivalent available-page count on Darwin. */
        case 86:return fail(95);
#else
        case 85:native=_SC_PHYS_PAGES;break;
        case 86:native=_SC_AVPHYS_PAGES;break;
#endif
        default:return fail(22);
    }
    int saved=errno;errno=0;long value=sysconf(native);int e=errno;errno=saved;
    if(value==-1&&e)return fail(err(e));
    return value;
}
int nvg_get_nprocs(void){
    long n=nvg_sysconf(84);
    if(n<1)return -1;
    if(n>INT_MAX)return fail(75);
    return (int)n;
}
/* Stage 149: guest-only environment defaults. A name set here is seen by the guest's getenv only while the host
 * environment does not define it; the host environ (macOS, its frameworks, child processes) is never written.
 * Host-only API, used by the loader when an optional module that needs one is loaded (SANDBOX_RUNTIME=1 with libcuda:
 * see cuda-analisis/sandbox-runtime.md). Entries are never removed, so returned pointers stay valid. */
#define ENV_DEFAULTS 8
static struct {char name[64],value[1024];} env_defaults[ENV_DEFAULTS];   /* a value may be a path */
static _Atomic unsigned env_count;
static pthread_mutex_t env_lock=PTHREAD_MUTEX_INITIALIZER;
int nvg_guest_env_default(const char *name,const char *value){
    if(!name||!*name||strchr(name,'=')||strlen(name)>=64||!value||strlen(value)>=sizeof env_defaults[0].value)return 22;
    pthread_mutex_lock(&env_lock);
    unsigned n=env_count;int rc=0;
    for(unsigned k=0;k<n;k++)if(!strcmp(env_defaults[k].name,name))rc=17;
    if(!rc&&n==ENV_DEFAULTS)rc=28;
    if(!rc){strcpy(env_defaults[n].name,name);strcpy(env_defaults[n].value,value);env_count=n+1;}
    pthread_mutex_unlock(&env_lock);
    return rc;
}
char *nvg_getenv(const char *name){
    if(!name){fail(14);return NULL;}
    int saved=errno;char *p=getenv(name);errno=saved;
    if(p)return p;
    unsigned n=env_count;   /* entries below env_count are complete and immutable */
    for(unsigned k=0;k<n;k++)if(!strcmp(env_defaults[k].name,name))return env_defaults[k].value;
    return NULL;
}
/* glibc secure_getenv: NULL in a set-id process (AT_SECURE), getenv otherwise. */
char *nvg_secure_getenv(const char *name){
#ifdef __APPLE__
    if(issetugid())return NULL;
#else
    if(getauxval(AT_SECURE))return NULL;   /* the Linux host-test build */
#endif
    return nvg_getenv(name);
}
static void copy_field(char out[65],const char *in){
    size_t n=strnlen(in,64);memcpy(out,in,n);out[n]=0;
}
int nvg_uname(struct nvg_utsname *out){
    if(!out)return fail(14);
    struct utsname u;
    int saved=errno,rc=uname(&u),e=errno;errno=saved;
    if(rc)return fail(err(e));
    struct nvg_utsname g={0};
    copy_field(g.sysname,u.sysname);copy_field(g.nodename,u.nodename);
    copy_field(g.release,u.release);copy_field(g.version,u.version);copy_field(g.machine,u.machine);
#ifdef __linux__
    copy_field(g.domainname,u.domainname);
#endif
    memcpy(out,&g,sizeof(g));return 0;
}
int nvg_gethostname(char *out,size_t n){
    if(!out)return fail(14);
    char name[1024]={0};
    int saved=errno,rc=gethostname(name,sizeof(name)),e=errno;errno=saved;
    if(rc)return fail(err(e));
    size_t len=strnlen(name,sizeof(name));
    if(len==sizeof(name))return fail(36);
    if(n<=len){if(n)memcpy(out,name,n);return fail(36);}
    memcpy(out,name,len+1);return 0;
}
int nvg_getlogin_r(char *out,size_t n){
    if(!out||!n)return 34;
    int saved=errno,rc=getlogin_r(out,n),e=errno;errno=saved;
    return err(rc<0?e:rc);
}
int nvg_getrlimit(int resource,struct nvg_rlimit *out){
    if(!out)return fail(14);
    int native;
    switch(resource){
        case 0:native=RLIMIT_CPU;break;
        case 1:native=RLIMIT_FSIZE;break;
        case 2:native=RLIMIT_DATA;break;
        case 3:native=RLIMIT_STACK;break;
        case 4:native=RLIMIT_CORE;break;
        case 5:native=RLIMIT_RSS;break;
        case 6:native=RLIMIT_NPROC;break;
        case 7:native=RLIMIT_NOFILE;break;
        case 8:native=RLIMIT_MEMLOCK;break;
        case 9:native=RLIMIT_AS;break;
        default:return fail(95);
    }
    struct rlimit x;int saved=errno,rc=getrlimit(native,&x),e=errno;errno=saved;
    if(rc)return fail(err(e));
    struct nvg_rlimit g={x.rlim_cur==RLIM_INFINITY?UINT64_MAX:(uint64_t)x.rlim_cur,
        x.rlim_max==RLIM_INFINITY?UINT64_MAX:(uint64_t)x.rlim_max};
    memcpy(out,&g,sizeof(g));return 0;
}
int nvg_getrusage(int who,struct nvg_rusage *out){
    if(!out)return fail(14);
    int native;
    switch(who){case 0:native=RUSAGE_SELF;break;case -1:native=RUSAGE_CHILDREN;break;
#ifdef __linux__
        case 1:native=RUSAGE_THREAD;break;
#endif
        default:return fail(95);}
    struct rusage x;int saved=errno,rc=getrusage(native,&x),e=errno;errno=saved;
    if(rc)return fail(err(e));
    struct nvg_rusage g={x.ru_utime.tv_sec,x.ru_utime.tv_usec,x.ru_stime.tv_sec,x.ru_stime.tv_usec,
        x.ru_maxrss,x.ru_ixrss,x.ru_idrss,x.ru_isrss,x.ru_minflt,x.ru_majflt,x.ru_nswap,
        x.ru_inblock,x.ru_oublock,x.ru_msgsnd,x.ru_msgrcv,x.ru_nsignals,x.ru_nvcsw,x.ru_nivcsw};
#ifdef __APPLE__
    g.maxrss/=1024; /* Darwin bytes, Linux KiB. */
#endif
    memcpy(out,&g,sizeof(g));return 0;
}
static int passwd_op(int byname,const char *name,uint32_t uid,struct nvg_passwd *out,char *buf,size_t n,struct nvg_passwd **result){
    if(!out||!buf||!result||(byname&&!name))return 22;
    *result=NULL;
    struct passwd native,*found=NULL;
    int saved=errno,rc=byname?getpwnam_r(name,&native,buf,n,&found):getpwuid_r((uid_t)uid,&native,buf,n,&found);
    int e=errno;errno=saved;
    if(rc)return err(rc<0?e:rc);
    if(!found)return 0;
    struct nvg_passwd g={native.pw_name,native.pw_passwd,native.pw_uid,native.pw_gid,native.pw_gecos,native.pw_dir,native.pw_shell};
    memcpy(out,&g,sizeof(g));*result=out;return 0;
}
int nvg_getpwuid_r(uint32_t uid,struct nvg_passwd *out,char *buf,size_t n,struct nvg_passwd **result){
    return passwd_op(0,NULL,uid,out,buf,n,result);
}
int nvg_getpwnam_r(const char *name,struct nvg_passwd *out,char *buf,size_t n,struct nvg_passwd **result){
    return passwd_op(1,name,0,out,buf,n,result);
}
int nvg___sched_cpucount(size_t n,const void *set){
    if(n&&!set)return fail(14);
    if(n>INT_MAX/8)return fail(75);
    const unsigned char *bytes=set;int count=0;
    for(size_t i=0;i<n/sizeof(unsigned long)*sizeof(unsigned long);i++)
        count+=__builtin_popcount((unsigned)bytes[i]);
    return count;
}

/* Linux strict CPU affinity has no Darwin equivalent. Do not invent a
 * mask from hw.logicalcpu or imply an enforced affinity policy. */
int nvg_worker_sched_getaffinity(int pid,size_t bytes,void *mask){
    if(!mask)return fail(14);
    if(pid<0||!bytes||bytes>4096||bytes%sizeof(unsigned long))return fail(22);
#ifdef __APPLE__
    int saved=errno;
    fprintf(stderr,"NVG_SCHED_AFFINITY_UNSUPPORTED strict_cpu_mask_not_available\n");
    errno=saved;return fail(95);
#else
    unsigned long local[4096/sizeof(unsigned long)]={0};
    int saved=errno,rc=sched_getaffinity((pid_t)pid,bytes,(cpu_set_t*)local),e=errno;errno=saved;
    if(rc)return fail(err(e));
    memcpy(mask,local,bytes);return 0;
#endif
}
