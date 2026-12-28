#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include "../system_bridge.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <sys/utsname.h>
#include <sys/resource.h>
#include <sched.h>
int *nvg_errno_location(void);
int main(void){
    int *e=nvg_errno_location();*e=77;errno=EBUSY;
    assert(nvg_sysconf(30)==sysconf(_SC_PAGESIZE));
    assert(nvg_sysconf(84)==sysconf(_SC_NPROCESSORS_ONLN));
    assert(nvg_get_nprocs()>0&&nvg_sysconf(85)>0);
    assert(nvg_sysconf(-123)==-1&&*e==22);
    assert(!setenv("NVG_SYSTEM_FIXTURE","native",1));
    *e=77;errno=EBUSY;
    assert(!strcmp(nvg_getenv("NVG_SYSTEM_FIXTURE"),"native")&&*e==77&&errno==EBUSY);
    /* guest-only defaults: never shadow the host value, never write the host environ */
    assert(!nvg_getenv("NVG_GUEST_ONLY_FIXTURE")&&!getenv("NVG_GUEST_ONLY_FIXTURE"));
    assert(!nvg_guest_env_default("NVG_GUEST_ONLY_FIXTURE","1")&&nvg_guest_env_default("NVG_GUEST_ONLY_FIXTURE","2")==17);
    assert(!strcmp(nvg_getenv("NVG_GUEST_ONLY_FIXTURE"),"1")&&!getenv("NVG_GUEST_ONLY_FIXTURE"));
    assert(!nvg_guest_env_default("NVG_SYSTEM_FIXTURE","guest")&&!strcmp(nvg_getenv("NVG_SYSTEM_FIXTURE"),"native"));
    assert(nvg_guest_env_default("A=B","1")==22&&nvg_guest_env_default(NULL,"1")==22);
    {   /* a path as a value: longer than a name may be */
        static char path[200]; memset(path,'p',sizeof path-1);
        assert(!nvg_guest_env_default("NVG_GUEST_PATH_FIXTURE",path)&&!strcmp(nvg_getenv("NVG_GUEST_PATH_FIXTURE"),path));
    }
    assert(!unsetenv("NVG_SYSTEM_FIXTURE"));
    struct {uint64_t before;struct nvg_utsname u;uint64_t after;} g={.before=123,.after=456};
    struct utsname native;assert(!uname(&native)&&!nvg_uname(&g.u));
    assert(!strncmp(g.u.sysname,native.sysname,64)&&g.before==123&&g.after==456);
    char host[1024];assert(!nvg_gethostname(host,sizeof(host)));
    if(strlen(host)>1){char small[2]={0,99};assert(nvg_gethostname(small,1)==-1&&*e==36&&small[1]==99);}
    struct nvg_rlimit limit;struct rlimit real;
    assert(!getrlimit(RLIMIT_NOFILE,&real)&&!nvg_getrlimit(7,&limit));
    assert(limit.cur==(real.rlim_cur==RLIM_INFINITY?UINT64_MAX:(uint64_t)real.rlim_cur));
    assert(nvg_getrlimit(99,&limit)==-1&&*e==95);
    struct {uint64_t before;struct nvg_rusage u;uint64_t after;} usage={.before=111,.after=222};
    assert(!nvg_getrusage(0,&usage.u)&&usage.u.maxrss>=0&&usage.before==111&&usage.after==222);
    struct nvg_passwd pw,*found=NULL;char buf[32768],buf2[32768];
    *e=77;assert(!nvg_getpwuid_r(getuid(),&pw,buf,sizeof(buf),&found)&&found==&pw&&pw.uid==getuid()&&pw.name&&*e==77);
    struct nvg_passwd pw2,*found2=NULL;
    assert(!nvg_getpwnam_r(pw.name,&pw2,buf2,sizeof(buf2),&found2)&&found2==&pw2&&pw2.uid==pw.uid);
    uint64_t mask[2]={0xff,UINT64_C(1)<<63};
    assert(nvg___sched_cpucount(sizeof(mask),mask)==9);
    assert(nvg___sched_cpucount(0,NULL)==0);
    assert(nvg___sched_cpucount(1,NULL)==-1&&*e==14);
    unsigned long affinity[128];memset(affinity,0xa5,sizeof(affinity));
    assert(nvg_worker_sched_getaffinity(0,0,affinity)==-1&&*e==22);
    assert(nvg_worker_sched_getaffinity(0,sizeof(affinity),NULL)==-1&&*e==14);
#ifdef __APPLE__
    unsigned long original[128];memcpy(original,affinity,sizeof(original));
    assert(nvg_worker_sched_getaffinity(0,sizeof(affinity),affinity)==-1&&*e==95);
    assert(!memcmp(original,affinity,sizeof(original)));
#else
    unsigned long expected[128]={0};
    assert(!sched_getaffinity(0,sizeof(expected),(cpu_set_t*)expected));
    assert(!nvg_worker_sched_getaffinity(0,sizeof(affinity),affinity));
    assert(!memcmp(expected,affinity,sizeof(expected)));
#endif
    puts("WORKER_SCHED_AFFINITY_FIXTURE PASS: native Linux mask or explicit Darwin refusal");
    puts("SYSTEM_ABI_FIXTURE PASS: sysconf, host identity, environment, resource layouts, account lookup and CPU mask count");
}
