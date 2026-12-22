#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "../guest_consumers.h"
#include "../guest_fd.h"
#include "../vfd.h"
#include "../uvm_fd.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
int *nvg_errno_location(void);
int nvg_munmap(void *,size_t);
int nvg_vm_guest_owns(const void *,size_t);
int nvg_fflush(FILE *);
int nvg_fprintf(FILE *,const char *,...);
size_t nvg_fread(void *,size_t,size_t,FILE *),nvg_fwrite(const void *,size_t,size_t,FILE *);
static unsigned opened,closed;
static int op(void *p,uintptr_t *out){(void)p;*out=++opened;return 0;}
static int caps(void *p,uintptr_t c,uint64_t *out){(void)p;assert(c);*out=7;return 0;}
static void cl(void *p,uintptr_t c){(void)p;assert(c);closed++;}
/* /dev/nvidia-uvm: a transport whose MMAP puts pages at the address, as the kext's uvm_mmap does */
static int u_open(void *c,uintptr_t *out){(void)c;*out=1;return 0;}
static int u_bind(void *c,uintptr_t k,int fd){(void)c;(void)k;(void)fd;return 0;}
static int u_call(void *c,uintptr_t k,uint32_t cmd,uint64_t a,long *r){(void)c;(void)k;(void)cmd;(void)a;*r=0;return 0;}
static void u_close(void *c,uintptr_t k){(void)c;(void)k;}
static int u_mmaps,u_munmaps;static uint64_t u_addr,u_len,u_off;
/* u_managed: the range is managed memory. Without the reserved flag the kext refuses it (EOPNOTSUPP); with it, it keeps
 * the mapping and maps nothing: pages come by faults (u_fault), over the reservation, and MUNMAP leaves the reservation. */
static volatile int u_managed,u_faults,u_reserved_mmaps;
static int u_mmap(void *c,uintptr_t k,uint64_t addr,uint64_t len,uint32_t prot,uint64_t off,long *r){
    (void)c;(void)k;u_mmaps++;u_addr=addr;u_len=len;u_off=off;
    if(u_managed){if(prot&0x100){u_reserved_mmaps++;*r=0;}else *r=-95;return 0;}
    void *v=mmap((void *)(uintptr_t)addr,len,PROT_READ|PROT_WRITE,MAP_ANON|MAP_PRIVATE|MAP_FIXED,-1,0);
    *r=v==(void *)(uintptr_t)addr?0:-12;return 0;
}
static int u_munmap(void *c,uintptr_t k,uint64_t addr,uint64_t len,long *r){
    (void)c;(void)k;u_munmaps++;u_addr=addr;u_len=len;
    if(u_managed){*r=mprotect((void *)(uintptr_t)addr,len,PROT_NONE)?-22:0;return 0;}
    *r=munmap((void *)(uintptr_t)addr,len)?-22:0;return 0;
}
static int u_fault(void *c,uintptr_t k,uint64_t addr,int write,long *r){
    (void)c;(void)k;u_faults++;
    *r=mprotect((void *)(uintptr_t)(addr&~4095ull),4096,write?PROT_READ|PROT_WRITE:PROT_READ)?-14:0;return 0;
}
static const struct nvg_uvm_ops uvm_ops={u_open,u_bind,u_call,u_close,u_mmap,u_munmap,u_fault};
int main(void){
    struct nvg_vfd_ops ops={op,caps,cl};assert(!nvg_vfd_init(&ops,NULL));
    int *e=nvg_errno_location();
    char dir[]="/tmp/nvg-consumers-XXXXXX";assert(mkdtemp(dir));
    char file[512];snprintf(file,sizeof(file),"%s/file",dir);
    FILE *f=nvg_guest_fopen(file,"w+");assert(f);
    int fd=nvg_guest_fileno(f);assert(fd>=3);
    assert(nvg_guest_close(fd)<0&&*e==16);
    int alias=nvg_guest_dup(fd,3,0);assert(alias>=3);
    assert(nvg_guest_dup2(alias,fd)<0&&*e==16);
    assert(nvg_guest_fdopen(fd,"r")==NULL&&*e==16);
    assert(nvg_fprintf(f,"%s","hello")==5&&!nvg_fflush(f));
    struct nvg_stat st;assert(!nvg_guest_fxstat(1,fd,&st)&&st.size==5);
    assert(!nvg_guest_ftruncate(alias,4096));
    char *p=nvg_guest_mmap(NULL,4096,3,1,alias,0);
    assert(p!=MAP_FAILED&&!memcmp(p,"hello",5));
    p[0]='H';
    assert(!nvg_guest_fclose(f));
    assert(nvg_guest_getfd(fd)<0&&*e==9);
    assert(!nvg_guest_close(alias));
    assert(p[0]=='H'&&!nvg_munmap(p,4096));
    struct nvg_dir *d=nvg_guest_opendir(dir);assert(d);
    int dd=nvg_guest_dirfd(d);assert(dd>=3);
    assert(nvg_guest_close(dd)<0&&*e==16);
    int readfd=nvg_guest_openat(dd,"file",0,0);assert(readfd>=3);
    char buf[6]={0};assert(nvg_guest_read(readfd,buf,5)==5&&!strcmp(buf,"Hello"));
    assert(!nvg_guest_closedir(d)&&!nvg_guest_close(readfd));
    int ctl=nvg_guest_open("/dev/nvidiactl",2,0);assert(ctl>=3);
    assert(nvg_guest_fdopen(ctl,"r+")==NULL&&*e==95);
    assert(nvg_guest_fxstat(1,ctl,&st)<0&&*e==95);
    assert(nvg_guest_mmap(NULL,4096,3,1,ctl,0)==MAP_FAILED&&*e==95);
    assert(nvg_guest_fopen("/dev/nvidiactl","r+")==NULL&&opened==1);
    assert(!nvg_guest_close(ctl)&&closed==1);
    /* glibc 'e' (O_CLOEXEC), as NVIDIA's GLCache opens its .toc: "ab+e" then "rb+e" */
    f=nvg_guest_fopen(file,"ab+e");assert(f);
    fd=nvg_guest_fileno(f);assert(fd>=3&&nvg_guest_getfd(fd)==1);
    assert(nvg_fwrite("!",1,1,f)==1&&!nvg_guest_fclose(f));
    f=nvg_guest_fopen(file,"rb+e");assert(f);
    fd=nvg_guest_fileno(f);assert(fd>=3&&nvg_guest_getfd(fd)==1);
    memset(buf,0,sizeof buf);assert(nvg_fread(buf,1,5,f)==5&&!memcmp(buf,"Hello",5));
    assert(!nvg_guest_fclose(f));
    f=nvg_guest_fopen(file,"rb+");assert(f&&nvg_guest_getfd(nvg_guest_fileno(f))==0&&!nvg_guest_fclose(f));
    assert(nvg_guest_fopen(file,"ree")==NULL&&*e==22);
    assert(nvg_guest_fopen(file,"rx")==NULL&&*e==22);
    assert(nvg_guest_fopen(file,"rbc")==NULL&&*e==22);
    assert(!unlink(file)&&!rmdir(dir));
    /* libcuda's semaphore pool: MAP_SHARED|MAP_FIXED of the uvm fd at offset == address, inside its reservation */
    {
        assert(!nvg_uvm_set_ops(&uvm_ops,NULL));
        int u=nvg_guest_open("/dev/nvidia-uvm",2,0);assert(u>=3);
        char *r=nvg_guest_mmap(NULL,0x4000,0,0x22,-1,0);assert(r!=MAP_FAILED);
        char *pool=r+0x1000;int64_t at=(int64_t)(uintptr_t)pool;
        assert(nvg_guest_mmap(pool,0x2000,3,0x11,u,at+0x1000)==MAP_FAILED&&*e==22&&!u_mmaps);   /* offset != address */
        assert(nvg_guest_mmap(pool,0x2000,3,0x01,u,at)==MAP_FAILED&&*e==22&&!u_mmaps);          /* not MAP_FIXED */
        assert(nvg_guest_mmap((void *)0x10000,0x2000,3,0x11,u,0x10000)==MAP_FAILED&&*e==22&&!u_mmaps);   /* not the guest's */
        assert(nvg_guest_mmap(pool,0x2000,3,0x11,u,at)==pool&&u_mmaps==1&&u_addr==(uint64_t)at&&u_len==0x2000&&u_off==(uint64_t)at);
        pool[0]=1;pool[0x1fff]=2;
        assert(!nvg_guest_munmap(r,0x4000)&&u_munmaps==1&&u_addr==(uint64_t)at&&u_len==0x2000);   /* the pool by MUNMAP, the rest by the bridge */
        assert(!nvg_vm_guest_owns(r,0x1000)&&!nvg_vm_guest_owns(r+0x3000,0x1000));
        /* libcuda's way out: PROT_NONE MAP_FIXED over the pool ends the kext's mapping first (the vma's close) */
        r=nvg_guest_mmap(NULL,0x4000,0,0x22,-1,0);assert(r!=MAP_FAILED);pool=r+0x1000;at=(int64_t)(uintptr_t)pool;
        assert(nvg_guest_mmap(pool,0x2000,3,0x11,u,at)==pool&&u_mmaps==2);pool[0]=7;
        assert(nvg_guest_mmap(pool,0x2000,0,0x32,-1,0)==pool&&u_munmaps==2&&u_addr==(uint64_t)at&&u_len==0x2000);
        assert(nvg_guest_mmap(pool,0x2000,3,0x11,u,at)==pool&&u_mmaps==3&&pool[0]==0);   /* and it can be mapped again */
        assert(!nvg_guest_munmap(r,0x4000)&&u_munmaps==3);
        /* managed memory (cuMemAllocManaged): the same mmap; the kext keeps it over the reservation and the guest's
         * accesses fault their pages in */
        r=nvg_guest_mmap(NULL,0x4000,0,0x22,-1,0);assert(r!=MAP_FAILED);pool=r+0x1000;at=(int64_t)(uintptr_t)pool;
        u_managed=1;
        assert(nvg_guest_mmap(pool,0x2000,3,0x11,u,at)==pool&&u_mmaps==5&&u_reserved_mmaps==1&&!u_faults);
        assert(nvg_vm_guest_owns(pool,0x2000));
        {volatile char *m=pool;char v=m[5];assert(v==0&&u_faults==1);m[6]=3;assert(u_faults==2&&m[6]==3);m[0x1000]=4;assert(u_faults==3&&m[0x1000]==4);}
        assert(nvg_guest_mmap(pool,0x2000,0,0x32,-1,0)==pool&&u_munmaps==4&&u_addr==(uint64_t)at&&u_len==0x2000);   /* libcuda's way out */
        assert(nvg_guest_mmap(pool,0x2000,3,0x11,u,at)==pool&&u_reserved_mmaps==2);
        {volatile char *m=pool;char v=m[6];assert(v==0&&u_faults==4);}   /* fresh pages */
        assert(!nvg_guest_munmap(r,0x4000)&&u_munmaps==5);
        u_managed=0;
        assert(!nvg_guest_close(u));
    }
    assert(nvg_guest_empty()&&!nvg_vfd_shutdown());
    puts("GUEST_CONSUMER_FIXTURE PASS: FILE/DIR ownership, glibc 'e' fopen mode (close-on-exec), guest fileno, fstat, shared mmap, openat and device refusal; /dev/nvidia-uvm mmap of a semaphore pool through the kext and its munmap");
}
