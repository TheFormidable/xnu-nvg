#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _DEFAULT_SOURCE 1
#endif
#include "../fs_bridge.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <errno.h>
int *nvg_errno_location(void);
void nvg_free(void *);
static int filter(const struct nvg_dirent *d){return d->name[0]!='.';}
int main(void){
    char path[]="/tmp/nvg-fs-XXXXXX";assert(mkdtemp(path));
    char file[512],link[512];snprintf(file,sizeof(file),"%s/z",path);snprintf(link,sizeof(link),"%s/a",path);
    int fd=open(file,O_CREAT|O_EXCL|O_RDWR,0600);assert(fd>=0);
    assert(write(fd,"hello",5)==5);assert(!symlink("z",link));
    struct {uint64_t pre;struct nvg_stat st;uint64_t post;} g={.pre=0x123,.post=0x456};
    struct stat native;assert(!fstat(fd,&native));
    int *e=nvg_errno_location();*e=77;errno=EBUSY;
    assert(!nvg___xstat(1,file,&g.st));
    assert(g.st.ino==(uint64_t)native.st_ino&&g.st.size==5&&g.st.mode==native.st_mode);
    assert(g.st.nlink==(uint64_t)native.st_nlink&&g.st.uid==native.st_uid&&g.st.gid==native.st_gid);
    assert(g.st.mtime_nsec>=0&&g.st.mtime_nsec<1000000000);
    assert(g.st.reserved[0]==0&&g.st.reserved[2]==0&&*e==77&&errno==EBUSY);
    assert(g.pre==0x123&&g.post==0x456);
    struct nvg_stat copy=g.st;
    assert(nvg___xstat(99,file,&g.st)==-1&&*e==22&&!memcmp(&copy,&g.st,sizeof(copy)));
    assert(!nvg___fxstat64(0,fd,&g.st)&&g.st.size==5);
    assert(nvg___fxstat(1,-1,&g.st)==-1&&*e==9);
    assert(!nvg___lxstat64(1,link,&g.st)&&(g.st.mode&0170000)==0120000);
    assert(!nvg___xstat64(0,link,&g.st)&&(g.st.mode&0170000)==0100000);
    struct nvg_dir *d=nvg_opendir(path);assert(d&&nvg_dirfd(d)>=0);
    int seen=0;*e=77;
    struct nvg_dirent *ent;
    while((ent=nvg_readdir(d))){
        assert(ent->reclen%8==0&&ent->reclen<=280);
        if(!strcmp(ent->name,"z")){assert(ent->type==0||ent->type==8);seen++;}
        if(!strcmp(ent->name,"a")){assert(ent->type==0||ent->type==10);seen++;}
    }
    assert(seen==2&&*e==77);assert(!nvg_closedir(d));
    struct nvg_dirent **list=NULL;
    assert(nvg_scandir64(path,&list,filter,nvg_alphasort64)==2);
    assert(!strcmp(list[0]->name,"a")&&!strcmp(list[1]->name,"z"));
    nvg_free(list[0]);nvg_free(list[1]);nvg_free(list);
    struct {uint64_t pre;struct nvg_statfs s;uint64_t post;} volume={.pre=123,.post=456};
    *e=77;errno=EBUSY;
    assert(!nvg_statfs(path,&volume.s)&&volume.s.bsize>0&&volume.s.blocks>0&&volume.s.namelen>0);
    assert(volume.s.bfree<=volume.s.blocks);
    assert(volume.pre==123&&volume.post==456&&*e==77&&errno==EBUSY);
    assert(!nvg_statfs64(path,&volume.s));
    struct nvg_statfs savedfs=volume.s;
    assert(nvg_statfs("/nonexistent-nvg-statfs-fixture",&volume.s)==-1&&*e==2&&!memcmp(&savedfs,&volume.s,sizeof(savedfs)));
    puts("STATFS_ABI_FIXTURE PASS: capacity, flags, Linux layout and error atomicity");
    char node[512];snprintf(node,sizeof(node),"%s/node",path);
    uint64_t device=0;
    *e=77;errno=EBUSY;
    assert(!nvg_worker_xmknod(0,node,0010600,&device)&&*e==77&&errno==EBUSY);
    assert(!lstat(node,&native)&&S_ISFIFO(native.st_mode));
    assert(nvg_worker_xmknod(0,node,0010600,&device)==-1&&*e==17);
    assert(!unlink(node));
    assert(!nvg_worker_xmknod(0,node,0100600,&device));
    assert(!lstat(node,&native)&&S_ISREG(native.st_mode));
    assert(!unlink(node));
    assert(nvg_worker_xmknod(0,node,0020600,&device)==-1&&*e==1);
    assert(nvg_worker_xmknod(1,node,0010600,&device)==-1&&*e==22);
    assert(nvg_worker_xmknod(0,node,0010600,NULL)==-1&&*e==14);
    assert(lstat(node,&native)==-1&&errno==ENOENT);
    puts("WORKER_XMKNOD_FIXTURE PASS: real FIFO and regular files, version and device refusal");
    assert(!close(fd));assert(!unlink(link));assert(!unlink(file));assert(!rmdir(path));
    assert(nvg___xstat(1,file,&g.st)==-1&&*e==2);
    assert(nvg_opendir(path)==NULL&&*e==2);
    puts("FILESYSTEM_ABI_FIXTURE PASS: stat layouts, symlinks, directory entries, callbacks, errno and canaries");
    /* Synthetic metadata fixture only. Real publication requires host
     * verified NVRM readback in the execution worker. */
    struct nvg_rm_card card={0};assert(!nvg_worker_device_stat(1,&g.st));
    assert(nvg_worker_device_namespace_enable(&card)==22);
    card.valid=1;card.pci.vendor_id=0x10de;card.pci.device_id=0x1234;
    assert(!nvg_worker_device_namespace_enable(&card));
    assert(nvg_worker_device_namespace_enable(&card)==16);
    *e=77;errno=EBUSY;
    assert(!nvg___xstat(1,"/dev/nvidiactl",&g.st)&&g.st.rdev==((195u<<8)|255u));
    assert((g.st.mode&0170000)==0020000&&g.pre==0x123&&g.post==0x456&&*e==77&&errno==EBUSY);
    assert(!nvg___lxstat(1,"/dev/nvidia0",&g.st)&&g.st.rdev==(195u<<8));
    copy=g.st;assert(nvg___xstat(99,"/dev/nvidiactl",&g.st)==-1&&*e==22&&!memcmp(&copy,&g.st,sizeof(copy)));
    assert(!nvg_worker_device_stat(3,&g.st));
    assert(nvg_worker_xmknod(0,"/dev/nvidiactl",0020666,&device)==-1&&*e==1);
    puts("WORKER_DEVICE_STAT_FIXTURE PASS: exact virtual nodes, Linux dev_t, no host mknod");
}
