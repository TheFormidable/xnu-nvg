#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include "../guest_fd.h"
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>
int nvg_worker_posix_spawn_file_actions_init(void*);
int nvg_worker_posix_spawn_file_actions_destroy(void*);
int nvg_worker_posix_spawn_file_actions_adddup2(void*,int,int);
int nvg_worker_posix_spawn_file_actions_addopen(void*,int,const char*,int,unsigned);
int nvg_worker_posix_spawn(int*,const char*,const void*,const void*,char*const[],char*const[]);
int *nvg_errno_location(void);
int nvg_worker_execve(const char*,char*const[],char*const[]);
int nvg_worker_execv(const char*,char*const[]);
#ifdef __APPLE__
static void exec_fixture(const char *self,int use_env){
    int pipefd[2];assert(!pipe(pipefd));
    pid_t child=fork();assert(child>=0);
    if(!child){
        close(pipefd[0]);
        assert(!nvg_guest_install_stdio_fd(1,pipefd[1]));
        assert(!nvg_guest_install_stdio_fd(2,pipefd[1]));
        close(pipefd[1]);
        int fd=open("/dev/null",O_RDONLY);
        assert(fd>=0);
        assert(dup2(fd,60)==60);
        if(fd!=60)close(fd);
        char tmp[]="/tmp/nvg-exec-XXXXXX";
        int source=mkstemp(tmp);assert(source>=0&&!unlink(tmp));
        assert(write(source,"xyz",3)==3&&lseek(source,0,SEEK_SET)==0);
        int guest=nvg_guest_import(source,0);assert(guest>=3);
        close(source);
        int keep=nvg_guest_dup(guest,50,0);
        int drop=nvg_guest_dup(guest,51,1);
        assert(keep==50&&drop==51&&!nvg_guest_close(guest));
        char pid[32];snprintf(pid,sizeof(pid),"%d",(int)getpid());
        char *args[]={(char*)self,"--exec-target",pid,NULL};
        char *env[]={"NVG_EXEC_TEST=explicit",NULL};
        int *e=nvg_errno_location();
        errno=EBUSY;
        assert(nvg_worker_execve("/nonexistent-nvg-exec-742",args,env)==-1&&*e==2&&errno==EBUSY);
        assert(nvg_guest_lseek(keep,0,1)==0);
        /* Unsupported format is rejected before destructive SETEXEC. */
        char invalid[]="/tmp/nvg-exec-invalid-XXXXXX";
        int bad=mkstemp(invalid);assert(bad>=0);
        assert(write(bad,"invalid executable",18)==18);
        assert(!fchmod(bad,0700)&&!close(bad));
        assert(nvg_worker_execve(invalid,args,env)==-1&&*e==8);
        assert(!unlink(invalid)&&nvg_guest_lseek(keep,0,1)==0&&fcntl(60,F_GETFD)>=0);
        if(use_env){assert(!setenv("NVG_EXEC_TEST","inherited",1));nvg_worker_execv(self,args);}
        else nvg_worker_execve(self,args,env);
        fprintf(stderr,"NVG_EXEC_FIXTURE unexpected return mode=%d guest_errno=%d\n",use_env,*e);
        _exit(88);
    }
    close(pipefd[1]);int status=0;
    /* Drain output before wait to avoid a full pipe on assertion/crash logs. */
    char buf[4096]={0};size_t used=0;char chunk[512];ssize_t n;
    while((n=read(pipefd[0],chunk,sizeof(chunk)))!=0){
        if(n<0){if(errno==EINTR)continue;break;}
        size_t copy=(size_t)n;
        if(copy>sizeof(buf)-1-used)copy=sizeof(buf)-1-used;
        memcpy(buf+used,chunk,copy);used+=copy;
    }
    assert(!close(pipefd[0]));
    pid_t waited=waitpid(child,&status,0);
    if(waited!=child||!WIFEXITED(status)||WEXITSTATUS(status)!=0||
        strcmp(buf,use_env?"inherited\n":"explicit\n")){
        fprintf(stderr,"NVG_EXEC_FIXTURE_FAILURE mode=%d wait=%d raw_status=0x%x exit=%d signal=%d output=%s\n",
            use_env,(int)waited,(unsigned)status,WIFEXITED(status)?WEXITSTATUS(status):-1,
            WIFSIGNALED(status)?WTERMSIG(status):0,buf);
    }
    assert(waited==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
    assert(used>0&&!strcmp(buf,use_env?"inherited\n":"explicit\n"));
}
#endif
int main(int argc,char **main_argv){
#ifdef __APPLE__
    if(argc==3&&!strcmp(main_argv[1],"--exec-target")){
        assert(getpid()==(pid_t)strtol(main_argv[2],NULL,10));
        char data[4]={0};assert(read(50,data,3)==3&&!strcmp(data,"xyz"));
        assert(fcntl(51,F_GETFD)==-1&&errno==EBADF);
        assert(fcntl(60,F_GETFD)==-1&&errno==EBADF);
        /* Snapshot pins must not leak through the final exec image. The
         * fixture has no legitimate inherited fds other than 1,2,50. */
        for(int i=52;i<60;i++)assert(fcntl(i,F_GETFD)==-1&&errno==EBADF);
        const char *env=getenv("NVG_EXEC_TEST");assert(env);
        puts(env);return 0;
    }
    char *self=realpath(main_argv[0],NULL);assert(self);
    exec_fixture(self,0);exec_fixture(self,1);free(self);
    puts("WORKER_EXEC_NATIVE_FIXTURE PASS: same PID, arguments, environment, guest fd inheritance and preflight failure preservation");
#else
    (void)argc;(void)main_argv;
#endif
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
