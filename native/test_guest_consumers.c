#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "guest_consumers.h"
#include "guest_fd.h"
#include "vfd.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
int *nvg_errno_location(void);
int nvg_munmap(void *,size_t);
int nvg_fflush(FILE *);
int nvg_fprintf(FILE *,const char *,...);
size_t nvg_fread(void *,size_t,size_t,FILE *),nvg_fwrite(const void *,size_t,size_t,FILE *);
static unsigned opened,closed;
static int op(void *p,uintptr_t *out){(void)p;*out=++opened;return 0;}
static int caps(void *p,uintptr_t c,uint64_t *out){(void)p;assert(c);*out=7;return 0;}
static void cl(void *p,uintptr_t c){(void)p;assert(c);closed++;}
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
    assert(nvg_guest_empty()&&!nvg_vfd_shutdown());
    puts("GUEST_CONSUMER_FIXTURE PASS: FILE/DIR ownership, glibc 'e' fopen mode (close-on-exec), guest fileno, fstat, shared mmap, openat and device refusal");
}
