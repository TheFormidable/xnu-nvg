#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include "../guest_fd.h"
#include "../vfd.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <stdint.h>
#include <sys/stat.h>
int *nvg_errno_location(void);
int nvg_mkdir(const char *,unsigned),nvg_unlink(const char *),nvg_remove(const char *);
int nvg_chmod(const char *,unsigned),nvg_symlink(const char *,const char *),nvg_access(const char *,int);
int nvg_guest_faccessat(int,const char *,int,int),nvg_guest_mkstemp(char *);
int nvg_guest_flock(int,int);
ssize_t nvg_readlink(const char *,char *,size_t);
char *nvg_realpath(const char *,char *),*nvg_dirname(char *),*nvg_getcwd(char *,size_t);
static int op(void *p,uintptr_t *out){(void)p;*out=1;return 0;}
static int caps(void *p,uintptr_t c,uint64_t *out){(void)p;(void)c;*out=7;return 0;}
static void cl(void *p,uintptr_t c){(void)p;(void)c;}
int main(void){
    struct nvg_vfd_ops ops={op,caps,cl};assert(!nvg_vfd_init(&ops,NULL));
    int *e=nvg_errno_location();char temp[]="/tmp/nvg-path-XXXXXX";assert(mkdtemp(temp));
    char sub[512],file[512],link[512];
    snprintf(sub,sizeof(sub),"%s/sub",temp);snprintf(file,sizeof(file),"%s/f-XXXXXX",temp);
    snprintf(link,sizeof(link),"%s/link",temp);
    assert(!nvg_mkdir(sub,0700)&&nvg_mkdir(sub,0700)==-1&&*e==17);
    int fd=nvg_guest_mkstemp(file);assert(fd>=3);
    assert(!nvg_chmod(file,0600)&&!nvg_access(file,4));
    assert(nvg_access(file,8)==-1&&*e==22);
    assert(!nvg_symlink(file,link));
    char target[512]={0};ssize_t len=nvg_readlink(link,target,sizeof(target));
    assert(len==(ssize_t)strlen(file)&&!memcmp(target,file,(size_t)len));
#ifdef __APPLE__
    {   /* /proc/self/exe: this test's canonical path, truncated without NUL like Linux */
        char exe[1024]={0},self[48];ssize_t k=nvg_readlink("/proc/self/exe",exe,sizeof exe);
        assert(k>0&&exe[0]=='/'&&strstr(exe,"test_path_bridge"));
        snprintf(self,sizeof self,"/proc/%d/exe",(int)getpid());
        char again[1024]={0};assert(nvg_readlink(self,again,sizeof again)==k&&!memcmp(exe,again,(size_t)k));
        char tiny[4]={'x','x','x','x'};assert(nvg_readlink("/proc/self/exe",tiny,3)==3&&tiny[3]=='x');
    }
#endif
    char *a=nvg_realpath(link,NULL),*b=nvg_realpath(file,NULL);
    assert(a&&b&&!strcmp(a,b));free(a);free(b);
    int dir=nvg_guest_open(temp,0x10000,0);assert(dir>=3);
    assert(!nvg_guest_faccessat(dir,"link",4,0));
    assert(nvg_guest_faccessat(dir,"missing",0,0)==-1&&*e==2);
    assert(nvg_guest_faccessat(dir,"link",4,0x4000)==-1&&*e==22);
    assert(!nvg_guest_flock(fd,2|4));
    int other=nvg_guest_open(file,2,0);assert(other>=3);
    assert(nvg_guest_flock(other,2|4)==-1&&*e==11);
    assert(!nvg_guest_flock(fd,8)&&!nvg_guest_flock(other,2|4)&&!nvg_guest_flock(other,8));
    int ctl=nvg_guest_open_control("/dev/nvidiactl",2);assert(ctl>=3);
    assert(nvg_guest_flock(ctl,2)==-1&&*e==95);
    assert(nvg_guest_faccessat(ctl,"file",0,0)==-1&&*e==95);
    char d[]="/one/two///";assert(!strcmp(nvg_dirname(d),"/one"));
    char only[]="file";assert(!strcmp(nvg_dirname(only),"."));
    char *cwd=nvg_getcwd(NULL,0);assert(cwd);free(cwd);
    assert(!nvg_guest_close(ctl)&&!nvg_guest_close(other)&&!nvg_guest_close(fd)&&!nvg_guest_close(dir));
    assert(!nvg_unlink(link)&&!nvg_remove(file)&&!nvg_remove(sub)&&!nvg_remove(temp));
    assert(nvg_guest_empty()&&!nvg_vfd_shutdown());
    puts("PATH_ABI_FIXTURE PASS: paths, permissions, symlinks, guest faccessat, temporary files, flock and device refusal");
}
