#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "../guest_fd.h"
#include "../vfd.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <pthread.h>
#include <errno.h>
int *nvg_errno_location(void);
static unsigned opened,closed;
static int op(void *p,uintptr_t *out){(void)p;*out=++opened;return 0;}
static int caps(void *p,uintptr_t t,uint64_t *out){(void)p;assert(t);*out=7;return 0;}
static void cl(void *p,uintptr_t t){(void)p;assert(t);closed++;}
static void *worker(void *p){
    int fd=*(int*)p;
    for(int i=0;i<500;i++){
        int d=nvg_guest_dup(fd,3,1);uint64_t v;
        assert(d>=3&&nvg_guest_getfd(d)==1);
        assert(!nvg_guest_caps(d,&v)&&v==7);
        assert(!nvg_guest_close(d));
    }return NULL;
}
int main(void){
    struct nvg_vfd_ops ops={op,caps,cl};assert(!nvg_vfd_init(&ops,NULL));
    assert(nvg_guest_empty());
    int *err=nvg_errno_location();
    int pipes[2];assert(!pipe(pipes));
    int a=nvg_guest_import(pipes[0],0),b=nvg_guest_import(pipes[1],1);
    assert(a>=3&&b>=3&&a!=b);
    assert(!close(pipes[0])&&!close(pipes[1]));
    int c=nvg_guest_open_control("/dev/nvidiactl",0x80802);
    assert(c>=3&&c!=a&&c!=b&&nvg_guest_getfd(c)==1);
    assert(nvg_guest_open_control("/dev/nvidia0",2)<0&&*err==19);
    errno=EINTR;
    assert(nvg_guest_isatty(a)==0&&*err==25&&errno==EINTR);
    assert(nvg_guest_isatty(b)==0&&*err==25);
    assert(nvg_guest_isatty(c)==0&&*err==25);
    assert(nvg_guest_isatty(-1)==0&&*err==9);
    assert(nvg_guest_isatty(1024)==0&&*err==9);
    assert(nvg_guest_write(b,"x",1)==1);
    char v=0;assert(nvg_guest_read(a,&v,1)==1&&v=='x');
    assert(nvg_guest_read(c,&v,1)<0&&*err==95);
    assert(nvg_guest_write(c,&v,1)<0&&*err==95);
    {struct nvg_wait_open w={-1,7};   /* WAIT_OPEN_COMPLETE: the open that made c finished with 0 / NV_OK */
     assert(!nvg_guest_wait_open(c,&w)&&w.rc==0&&w.adapter_status==0);
     assert(nvg_guest_wait_open(a,&w)<0&&*err==25);assert(nvg_guest_wait_open(c,NULL)<0&&*err==14);
     assert(nvg_guest_wait_open(1024,&w)<0&&*err==9);}
    /* F_GETFL/F_SETFL on /dev/nvidiactl (opened O_RDWR|O_NONBLOCK|O_CLOEXEC): O_NONBLOCK reported, cleared, kept on dup */
    assert(nvg_guest_fcntl(c,3,0)==(2|0x800|0x8000));
    assert(nvg_guest_fcntl(c,4,0x8002)==0&&nvg_guest_fcntl(c,3,0)==(2|0x8000));
    assert(nvg_guest_fcntl(c,4,0x2002)<0&&*err==95&&nvg_guest_fcntl(c,3,0)==(2|0x8000));
    assert(nvg_guest_fcntl(c,4,0x802)==0);

    uint64_t capability=0;assert(nvg_guest_caps(a,&capability)<0&&*err==25);
    assert(!nvg_guest_caps(c,&capability)&&capability==7);
    int d=nvg_guest_dup(c,100,0);assert(d>=100&&nvg_guest_getfd(d)==0);
    assert(!nvg_guest_setfd(d,1)&&nvg_guest_getfd(d)==1);
    assert(nvg_guest_getfd(c)==1);
    assert(!nvg_guest_close(c)&&closed==0);
    assert(nvg_guest_caps(c,&capability)<0&&*err==9);
    assert(nvg_guest_isatty(c)==0&&*err==9);
    assert(nvg_guest_isatty(d)==0&&*err==25);
    pthread_t th[4];
    for(int i=0;i<4;i++)assert(!pthread_create(&th[i],NULL,worker,&d));
    for(int i=0;i<4;i++)assert(!pthread_join(th[i],NULL));
    assert(!nvg_guest_close(d)&&opened==1&&closed==1);
    assert(!nvg_guest_close(a)&&!nvg_guest_close(b));
    int dev=open("/dev/null",O_RDONLY);assert(dev>=0);
    assert(nvg_guest_import(dev,0)<0&&*err==95);assert(!close(dev));
    assert(nvg_guest_import(-1,0)<0&&*err==9);
    {   /* /proc/meminfo, read the way the driver does: open, one read of 1023 bytes, MemTotal first */
        int m=nvg_guest_open("/proc/meminfo",0,0);assert(m>=0);
        char b[1024];ssize_t r=nvg_guest_read(m,b,1023);assert(r>0);b[r]=0;
        unsigned long total=0,avail=0;
        assert(sscanf(b,"MemTotal: %lu kB",&total)==1&&total>=65536);
        char *a=strstr(b,"MemAvailable");assert(a&&sscanf(a,"MemAvailable: %lu kB",&avail)==1&&avail>0&&avail<=total);
        assert(!nvg_guest_close(m));
    }
    {   /* /proc/self/maps: the real regions, sorted, non-overlapping, covering the stack and the heap */
        int local=0;char *heap=malloc(64);assert(heap);
        assert(nvg_guest_open("/proc/self/maps",1,0)<0&&*err==13);
        assert(nvg_guest_open("/proc/self/maps",0x40,0)<0&&*err==22);
        int m=nvg_guest_open("/proc/self/maps",0x80000,0);assert(m>=0);
        static char buf[1<<20];size_t got=0;ssize_t r;
        while((r=nvg_guest_read(m,buf+got,sizeof buf-1-got))>0)got+=(size_t)r;
        assert(r==0&&got>0&&got<sizeof buf-1);buf[got]=0;
        unsigned long long prev=0,lo,hi;char perm[8];int lines=0,stack=0,mem=0;
        for(char *line=buf;*line;){
            char *nl=strchr(line,'\n');assert(nl);*nl=0;
            assert(sscanf(line,"%llx-%llx %7s",&lo,&hi,perm)==3&&strlen(perm)==4&&lo<hi&&lo>=prev);
            if((uintptr_t)&local>=lo&&(uintptr_t)&local<hi&&perm[0]=='r'&&perm[1]=='w')stack=1;
            if((uintptr_t)heap>=lo&&(uintptr_t)heap<hi&&perm[0]=='r'&&perm[1]=='w')mem=1;
            prev=hi;lines++;line=nl+1;
        }
        assert(lines>4&&stack&&mem&&!nvg_guest_close(m));free(heap);
        puts("GUEST_PROC_MAPS_FIXTURE PASS: real mach_vm_region snapshot, sorted, read-only, stack and heap covered");
    }
    assert(nvg_guest_empty()&&!nvg_vfd_shutdown());
    puts("GUEST_ISATTY_FIXTURE PASS: pipe, virtual control, alias, invalid and closed fd, Linux errno");
    puts("GUEST_FD_FIXTURE PASS: isolated integer namespace, mixed descriptors, flags, 2000 concurrent aliases and final close");
}
