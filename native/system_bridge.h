#ifndef NVG_SYSTEM_BRIDGE_H
#define NVG_SYSTEM_BRIDGE_H
#include <stdint.h>
#include <stddef.h>
struct nvg_utsname {char sysname[65],nodename[65],release[65],version[65],machine[65],domainname[65];};
struct nvg_rlimit {uint64_t cur,max;};
struct nvg_rusage {
    int64_t utime_sec,utime_usec,stime_sec,stime_usec;
    int64_t maxrss,ixrss,idrss,isrss,minflt,majflt,nswap,inblock,oublock,msgsnd,msgrcv,nsignals,nvcsw,nivcsw;
};
struct nvg_passwd {
    char *name,*passwd;uint32_t uid,gid;char *gecos,*dir,*shell;
};
_Static_assert(sizeof(struct nvg_utsname)==390,"Linux utsname");
_Static_assert(sizeof(struct nvg_rlimit)==16,"Linux rlimit");
_Static_assert(sizeof(struct nvg_rusage)==144,"Linux rusage");
_Static_assert(sizeof(struct nvg_passwd)==48 && offsetof(struct nvg_passwd,gecos)==24,"Linux passwd");
long nvg_sysconf(int);
int nvg_get_nprocs(void);
char *nvg_getenv(const char *);
char *nvg_secure_getenv(const char *);
int nvg_guest_env_default(const char *name,const char *value);
int nvg_uname(struct nvg_utsname *);
int nvg_gethostname(char *,size_t);
int nvg_getlogin_r(char *,size_t);
int nvg_getrlimit(int,struct nvg_rlimit *);
int nvg_getrusage(int,struct nvg_rusage *);
int nvg_getpwuid_r(uint32_t,struct nvg_passwd *,char *,size_t,struct nvg_passwd **);
int nvg_getpwnam_r(const char *,struct nvg_passwd *,char *,size_t,struct nvg_passwd **);
int nvg___sched_cpucount(size_t,const void *);
int nvg_worker_sched_getaffinity(int,size_t,void *);
#endif
