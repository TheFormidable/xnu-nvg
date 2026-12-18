#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _DEFAULT_SOURCE 1
#endif
#include <sys/mman.h>
#include <sys/types.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
int *nvg_errno_location(void);
ssize_t nvg_read(int,void*,size_t);
ssize_t nvg_write(int,const void*,size_t);
int nvg_close(int),nvg_dup(int),nvg_pipe(int*),nvg_fcntl(int,int,...);
int64_t nvg_lseek64(int,int64_t,int);
int nvg_ftruncate64(int,int64_t);
void *nvg_mmap(void*,size_t,int,int,int,int64_t);
void *nvg_mmap64(void*,size_t,int,int,int,int64_t);
int nvg_munmap(void*,size_t),nvg_mprotect(void*,size_t,int),nvg_madvise(void*,size_t,int),nvg_posix_madvise(void*,size_t,int);
int nvg_mlock(void*,size_t),nvg_munlock(void*,size_t);
int main(void){
    int *e=nvg_errno_location();*e=77;errno=EBUSY;
    char path[]="/tmp/nvg-vm-XXXXXX";int fd=mkstemp(path);assert(fd>=0);
    assert(!unlink(path));
    assert(!nvg_ftruncate64(fd,8192));
    assert(nvg_write(fd,"abcd",4)==4);
    assert(nvg_lseek64(fd,0,0)==0);
    int copy=nvg_dup(fd);assert(copy>=0);
    char text[5]={0};assert(nvg_read(copy,text,4)==4&&!strcmp(text,"abcd"));
    assert(nvg_lseek64(fd,0,1)==4);
    assert(!nvg_fcntl(copy,2,1)&&nvg_fcntl(copy,1)==1);
    assert((nvg_fcntl(copy,3)&3)==2);
    assert(nvg_fcntl(copy,999)==-1&&*e==95);
    assert(!nvg_close(copy));assert(nvg_read(-1,text,1)==-1&&*e==9);
    int fds[2];assert(!nvg_pipe(fds));
    assert(!nvg_fcntl(fds[0],4,0x800));
    assert(nvg_fcntl(fds[0],3)&0x800);
    assert(nvg_read(fds[0],text,1)==-1&&*e==11);
    assert(nvg_write(fds[1],"x",1)==1&&nvg_read(fds[0],text,1)==1&&text[0]=='x');
    assert(!nvg_close(fds[0])&&!nvg_close(fds[1]));
    int dev=open("/dev/null",O_RDONLY);assert(dev>=0);
    assert(nvg_read(dev,text,1)==-1&&*e==95);assert(!close(dev));
    unsigned char *p=nvg_mmap(NULL,8192,3,0x22,-1,0);
    assert(p!=MAP_FAILED&&p[0]==0&&p[8191]==0);
    p[0]=42;p[4096]=17;
    assert(!nvg_mprotect(p+4096,4096,1)&&p[4096]==17);
    assert(!nvg_mprotect(p+4096,4096,3));
    assert(nvg_mprotect(p,4096,5)==-1&&*e==95);
    assert(nvg_mmap(NULL,4096,3,0x32,-1,0)==MAP_FAILED);
    assert(nvg_mmap(NULL,4096,5,0x22,-1,0)==MAP_FAILED);
    assert(!nvg_madvise(p,8192,0));
    *e=77;assert(!nvg_posix_madvise(p,8192,1)&&*e==77);
    assert(nvg_posix_madvise(p,8192,99)==22&&*e==77);
    if(!nvg_mlock(p,4096))assert(!nvg_munlock(p,4096));
    assert(!nvg_munmap(p+4096,4096)&&p[0]==42);   /* the tail of a mapping, as Linux (libcuda trims its reservations) */
    assert(nvg_mprotect(p+4096,4096,1)==-1);       /* gone from the record */
    assert(!nvg_munmap(p,4096));
    assert(nvg_mprotect(p,4096,1)==-1);
    {   /* head and middle: the middle splits the record in two */
        char *q=nvg_mmap(NULL,0x5000,3,0x22,-1,0);assert(q!=MAP_FAILED);q[0x1000]=1;q[0x3000]=3;q[0x4000]=4;
        assert(!nvg_munmap(q,0x1000)&&q[0x1000]==1);
        assert(!nvg_munmap(q+0x2000,0x1000)&&q[0x1000]==1&&q[0x3000]==3);
        assert(nvg_mprotect(q+0x2000,0x1000,1)==-1&&!nvg_mprotect(q+0x3000,0x2000,3)&&!nvg_mprotect(q+0x1000,0x1000,3));
        assert(nvg_munmap(q+0x1000,0x3000)==-1);   /* across a hole: not one mapping */
        assert(!nvg_munmap(q+0x1000,0x1000)&&!nvg_munmap(q+0x3000,0x2000));
    }
    p=nvg_mmap64(NULL,4096,3,1,fd,0);assert(p!=MAP_FAILED&&!memcmp(p,"abcd",4));
    p[0]='z';assert(!nvg_munmap(p,4096));
    assert(nvg_lseek64(fd,0,0)==0&&nvg_read(fd,text,1)==1&&text[0]=='z');
    assert(!nvg_close(fd));
#ifdef MAP_JIT
    /* the Darwin branch for NVIDIA GL's code pages (fd_vm_bridge.c): Linux has no MAP_JIT, so test_abi_runtime.sh builds
     * this fixture a second time with -DMAP_JIT=0; every mapping above then went through the JIT-aware code too */
    unsigned char *x=nvg_mmap(NULL,0x2000,7,0x22,-1,0);assert(x!=MAP_FAILED);
#if defined(__x86_64__)
    x[0]=0xc3;((void(*)(void))x)();   /* ret */
#endif
    assert(!nvg_munmap(x,0x2000));
    assert(nvg_mmap(NULL,0x2000,7,0x62,-1,0)==MAP_FAILED&&*e==12);   /* MAP_32BIT: no low 2 GB, ENOMEM as Linux */
    assert(nvg_mmap(NULL,0xdbf00,3,0x62,-1,0)==MAP_FAILED&&*e==12);
    {   /* MAP_FIXED anonymous inside the guest's own region replaces its pages; outside it stays refused */
        unsigned char *r=nvg_mmap(NULL,0x4000,3,0x22,-1,0);assert(r!=MAP_FAILED);r[0x1000]=7;
        setenv("NVG_VM_FIXED","0",1);
        assert(nvg_mmap(r+0x1000,0x1000,0,0x32,-1,0)==MAP_FAILED&&r[0x1000]==7);   /* switched off */
        unsetenv("NVG_VM_FIXED");
        assert(nvg_mmap(r+0x1000,0x1000,0,0x32,0,0)==r+0x1000);
        assert(nvg_mmap(r+0x1000,0x1000,3,0x32,-1,0)==r+0x1000&&r[0x1000]==0);
        r[0x2000]=9;assert(nvg_mmap(r+0x2000,0x1000,3,0x31,-1,0)==r+0x2000&&r[0x2000]==0);   /* MAP_SHARED too (libcuda, cuc14) */
        assert(nvg_mmap((void*)(uintptr_t)0x7f0000000000ull,0x1000,0,0x32,-1,0)==MAP_FAILED);
        /* a hole made for another layer's mapping, and given back */
        int nvg_vm_hole(void *,size_t),nvg_vm_refill(void *,size_t);
        assert(!nvg_vm_hole(r+0x3000,0x1000)&&!nvg_vm_refill(r+0x3000,0x1000)&&!nvg_mprotect(r+0x3000,0x1000,3));r[0x3000]=1;
        assert(nvg_vm_hole((void*)(uintptr_t)0x7f0000000000ull,0x1000)==-1);
#ifdef __APPLE__
        /* pages in a tracked region that are not the guest's own (no tag) are never replaced */
        assert(!munmap(r+0x1000,0x1000)&&mmap(r+0x1000,0x1000,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANON|MAP_FIXED,-1,0)==(void*)(r+0x1000));
        r[0x1000]=5;assert(nvg_mmap(r+0x1000,0x1000,3,0x32,-1,0)==MAP_FAILED&&r[0x1000]==5);
        assert(nvg_mmap(r,0x4000,0,0x32,-1,0)==MAP_FAILED&&r[0x1000]==5);
#endif
        unsetenv("NVG_VM_FIXED");assert(!nvg_munmap(r,0x4000));
    }
    setenv("NVG_VM_EXEC","0",1);assert(nvg_mmap(NULL,0x2000,7,0x22,-1,0)==MAP_FAILED);unsetenv("NVG_VM_EXEC");
    p=nvg_mmap(NULL,4096,3,0x22,-1,0);assert(p!=MAP_FAILED);assert(!nvg_munmap(p,4096));   /* plain anonymous still mapped */
    puts("FD_VM_JIT PASS: read-write-execute anonymous pages as MAP_JIT, MAP_32BIT and NVG_VM_EXEC=0 refused");
#endif
    puts("FD_VM_ABI_FIXTURE PASS: descriptor flags, shared offsets, pipes, mappings, protection and device refusal");
}
