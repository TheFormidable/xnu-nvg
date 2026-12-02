#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include "guest_fd.h"
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <errno.h>
int nvg_worker_posix_spawn_file_actions_init(void*);
int nvg_worker_posix_spawn_file_actions_destroy(void*);
int nvg_worker_posix_spawn_file_actions_adddup2(void*,int,int);
int nvg_worker_posix_spawn_file_actions_addopen(void*,int,const char*,int,unsigned);
int nvg_worker_posix_spawn(int*,const char*,const void*,const void*,char*const[],char*const[]);
int *nvg_errno_location(void);
int main(void){
    struct {uint64_t before;_Alignas(8) unsigned char bytes[80];uint64_t after;} actions={.before=11,.after=22};
    void *a=actions.bytes;
    assert(!nvg_worker_posix_spawn_file_actions_init(a));
    assert(nvg_worker_posix_spawn_file_actions_init(a)==16);
    assert(nvg_worker_posix_spawn_file_actions_adddup2(a,-1,1)==9);
    assert(nvg_worker_posix_spawn_file_actions_addopen(a,1,"/dev/nvidia0",1,0)==95);
    char *argv[]={"/bin/echo","nvg-spawn",NULL},*env[]={"PATH=/usr/bin:/bin",NULL};
    int pid=-123;
    assert(nvg_worker_posix_spawn(&pid,argv[0],a,a,argv,env)==95&&pid==-123);
    int fds[2];assert(!nvg_guest_pipe2(fds,0x80000));
    assert(!nvg_worker_posix_spawn_file_actions_adddup2(a,fds[1],1));
#ifdef __APPLE__
    *nvg_errno_location()=77;errno=EBUSY;
    assert(!nvg_worker_posix_spawn(&pid,argv[0],a,NULL,argv,env)&&pid>0&&errno==EBUSY&&*nvg_errno_location()==77);
    assert(!nvg_guest_close(fds[1]));
    int status;assert(waitpid(pid,&status,0)==pid&&WIFEXITED(status)&&!WEXITSTATUS(status));
    char output[64]={0};assert(nvg_guest_read(fds[0],output,sizeof(output))==10&&!strcmp(output,"nvg-spawn\n"));
    assert(nvg_guest_read(fds[0],output,sizeof(output))==0);
#else
    assert(nvg_worker_posix_spawn(&pid,argv[0],a,NULL,argv,env)==95&&pid==-123);
    assert(!nvg_guest_close(fds[1]));
#endif
    assert(!nvg_guest_close(fds[0]));
    assert(!nvg_worker_posix_spawn_file_actions_destroy(a));
    assert(nvg_worker_posix_spawn_file_actions_destroy(a)==22);
    assert(!nvg_worker_posix_spawn_file_actions_init(a));
#ifdef __APPLE__
    char file[]="/tmp/nvg-spawn-XXXXXX";int fd=mkstemp(file);assert(fd>=0&&!close(fd));
    assert(!nvg_worker_posix_spawn_file_actions_addopen(a,1,file,1|0x200,0600));
    assert(!nvg_worker_posix_spawn(&pid,argv[0],a,NULL,argv,env));
    assert(waitpid(pid,&status,0)==pid&&WIFEXITED(status)&&!WEXITSTATUS(status));
    fd=open(file,O_RDONLY);assert(fd>=0);
    memset(output,0,sizeof(output));assert(read(fd,output,sizeof(output))==10&&!strcmp(output,"nvg-spawn\n"));
    assert(!close(fd)&&!unlink(file));
    puts("WORKER_SPAWN_NATIVE_FIXTURE PASS: ordered dup2/open, CLOEXEC, native child and wait");
#else
    puts("WORKER_SPAWN_POLICY_FIXTURE PASS: action registry, bounds and unsupported host refusal");
#endif
    assert(!nvg_worker_posix_spawn_file_actions_destroy(a));
    assert(actions.before==11&&actions.after==22&&nvg_guest_empty());
    return 0;
}
