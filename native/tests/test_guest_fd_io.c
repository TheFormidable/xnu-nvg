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
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
int *nvg_errno_location(void);
static unsigned opened,closed;
static int op(void *ctx,uintptr_t *out){(void)ctx;*out=++opened;return 0;}
static int caps(void *ctx,uintptr_t c,uint64_t *out){(void)ctx;assert(c);*out=7;return 0;}
static void cl(void *ctx,uintptr_t c){(void)ctx;assert(c);closed++;}
int main(void){
    struct nvg_vfd_ops ops={op,caps,cl};assert(!nvg_vfd_init(&ops,NULL));
    int *err=nvg_errno_location();
    char path[]="/tmp/nvg-guest-XXXXXX";assert(mkdtemp(path));
    int dir=nvg_guest_open(path,0x10000|0x80000,0);assert(dir>=3);
    int f=nvg_guest_openat(dir,"file",2|0x40|0x80,0600);assert(f>=3);
    assert(nvg_guest_write(f,"abcdef",6)==6);
    assert(nvg_guest_openat(dir,"file",2|0x40|0x80,0600)<0&&*err==17);
    assert(nvg_guest_openat(dir,"missing",0,0)<0&&*err==2);
    assert(nvg_guest_openat(dir,"file",0x400000,0)<0&&*err==22);
    assert(nvg_guest_lseek(f,0,0)==0);
    int alias=nvg_guest_fcntl(f,1030,50);assert(alias>=50&&nvg_guest_getfd(alias)==1);
    char text[7]={0};assert(nvg_guest_read(alias,text,3)==3&&!strcmp(text,"abc"));
    assert(nvg_guest_lseek(f,0,1)==3);
    int ctl=nvg_guest_open("/dev/nvidiactl",2,0);assert(ctl>=3);
    assert(nvg_guest_pin_native(ctl)<0&&*err==95);
    assert(nvg_guest_openat(ctl,"file",0,0)<0&&*err==95);
    assert(nvg_guest_open("/dev/nvidia0",2,0)<0&&*err==19);
    assert(nvg_guest_fcntl(ctl,3,0)==(2|0x8000));
    assert(nvg_guest_dup2(ctl,alias)==alias&&nvg_guest_getfd(alias)==0);
    uint64_t v=0;assert(!nvg_guest_caps(alias,&v)&&v==7);
    assert(nvg_guest_dup2(f,ctl)==ctl&&closed==0);
    assert(nvg_guest_read(ctl,text,3)==3&&!memcmp(text,"def",3));
    assert(!nvg_guest_close(alias)&&closed==1);
    assert(nvg_guest_dup2(f,f)==f);
    assert(nvg_guest_dup2(-1,f)<0&&*err==9);
    assert(nvg_guest_lseek(f,0,1)==6);
    assert(!nvg_guest_ftruncate(f,2));
    assert(nvg_guest_lseek(f,0,2)==2);
    int p[2];assert(!nvg_guest_pipe2(p,0x800|0x80000));
    assert(nvg_guest_fcntl(p[0],3,0)&0x800);
    assert(nvg_guest_getfd(p[0])==1&&nvg_guest_getfd(p[1])==1);
    assert(nvg_guest_read(p[0],text,1)<0&&*err==11);
    assert(nvg_guest_write(p[1],"x",1)==1&&nvg_guest_read(p[0],text,1)==1&&text[0]=='x');
    assert(!nvg_guest_close(p[0])&&!nvg_guest_close(p[1]));
    assert(!nvg_guest_close(ctl)&&!nvg_guest_close(f));
    f=nvg_guest_openat(dir,"file",2|0x200,0);assert(f>=3&&nvg_guest_lseek(f,0,2)==0);
    *err=77;
    assert(nvg_worker_posix_fallocate(f,-1,4096)==22&&*err==77);
    assert(nvg_worker_fallocate64(f,1,0,4096)==-1&&*err==95);
    int alloc_rc=nvg_worker_posix_fallocate(f,0,65536);
    if(!alloc_rc){
        assert(nvg_guest_lseek(f,0,2)==65536);
        assert(!nvg_guest_ftruncate(f,0));
        assert(!nvg_worker_fallocate64(f,0,0,4096)&&nvg_guest_lseek(f,0,2)==4096);
        puts("WORKER_FALLOCATE_FIXTURE PASS: native reservation and EOF");
    }else{
        assert(alloc_rc==95||alloc_rc==28||alloc_rc==22||alloc_rc==5);
        printf("WORKER_FALLOCATE_FIXTURE UNSUPPORTED filesystem errno=%d\n",alloc_rc);
    }
    {   /* /usr/share/nvidia/NAME is read from the driver's data directory, read-only, one level, real files only */
        assert(nvg_guest_open("/usr/share/nvidia/file",0,0)<0&&*err==2);
        assert(nvg_guest_set_data_dir("relative")==22&&!nvg_guest_set_data_dir(path));
        int d=nvg_guest_open("/usr/share/nvidia/file",0,0);assert(d>=3&&!nvg_guest_close(d));
        assert(nvg_guest_open("/usr/share/nvidia/absent",0,0)<0&&*err==2);
        assert(nvg_guest_open("/usr/share/nvidia/../file",0,0)<0);
        assert(nvg_guest_open("/usr/share/nvidia/file",1,0)<0);   /* writing is not redirected */
        puts("GUEST_DATA_DIR_FIXTURE PASS: /usr/share/nvidia served from the driver directory, read-only, no traversal");
    }
    /* Two independently opened guest descriptors share the guest process
     * lock owner. Native independent OFDs observe actual kernel conflicts. */
    assert(nvg_worker_lockf(-1,2,8)==-1&&*err==9);
    assert(nvg_worker_lockf(f,99,8)==-1&&*err==22);
    assert(nvg_guest_lseek(f,0,0)==0);
    int lock_rc=nvg_worker_lockf(f,2,16);
    if(!lock_rc){
        int other=nvg_guest_openat(dir,"file",2,0);assert(other>=3);
        assert(!nvg_worker_lockf(other,3,16));
        assert(!nvg_worker_lockf(other,2,8));
        assert(nvg_guest_lseek(f,0,0)==0);
        char byte=0;assert(nvg_guest_read(f,&byte,1)>=0);
        int native_dir=nvg_guest_pin_native(dir);assert(native_dir>=0);
        int outside=openat(native_dir,"file",O_RDWR|O_CLOEXEC);assert(outside>=0&&!close(native_dir));
        struct flock probe={.l_type=F_WRLCK,.l_whence=SEEK_SET,.l_start=0,.l_len=16};
        assert(fcntl(outside,F_GETLK,&probe)==0&&probe.l_type!=F_UNLCK);
        {   /* fcntl record locks (SQLite): the same owner; a read lock, a probe from outside, an unlock */
            struct {int16_t type,whence;int32_t pad;int64_t start,len;int32_t pid,pad2;} l={.type=0,.start=100,.len=10};
            assert(!nvg_guest_lock(f,6,&l));
            assert(nvg_guest_read(f,&byte,1)>=0);   /* a pinned duplicate comes and goes: the lock stays */
            struct flock p2={.l_type=F_WRLCK,.l_whence=SEEK_SET,.l_start=100,.l_len=10};
            assert(fcntl(outside,F_GETLK,&p2)==0&&p2.l_type==F_RDLCK);
            l.type=1;assert(!nvg_guest_lock(other,5,&l)&&l.type==2);   /* our own owner sees no conflict, as POSIX */
            l.type=2;l.whence=0;l.start=100;l.len=10;assert(!nvg_guest_lock(f,6,&l));
            p2=(struct flock){.l_type=F_WRLCK,.l_whence=SEEK_SET,.l_start=100,.l_len=10};
            assert(fcntl(outside,F_GETLK,&p2)==0&&p2.l_type==F_UNLCK);
            l.type=5;assert(nvg_guest_lock(f,6,&l)==-1&&*err==22);
            assert(nvg_guest_lock(f,36,&l)==-1&&*err==95);
        }
        assert(!nvg_guest_close(other)); /* any guest close releases all regions */
        probe=(struct flock){.l_type=F_WRLCK,.l_whence=SEEK_SET,.l_start=0,.l_len=16};
        assert(fcntl(outside,F_GETLK,&probe)==0&&probe.l_type==F_UNLCK);
        assert(!close(outside));
        puts("WORKER_LOCKF_FIXTURE PASS: real range lock, pin survival, independent alias and close release");
    }else{
        assert(*err==95||*err==22||*err==5||*err==13);
        printf("WORKER_LOCKF_FIXTURE UNSUPPORTED filesystem errno=%d\n",*err);
    }
    assert(!nvg_guest_close(f)&&!nvg_guest_close(dir));
    char file[512];snprintf(file,sizeof(file),"%s/file",path);
    assert(!unlink(file)&&!rmdir(path));
    assert(nvg_guest_empty()&&!nvg_vfd_shutdown()&&opened==1&&closed==1);
    puts("GUEST_FD_IO_FIXTURE PASS: openat, flag translation, dup2 cross-kind, offsets, truncate, pipes and cleanup");
}
