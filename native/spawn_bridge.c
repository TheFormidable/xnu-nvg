/* Worker-only, native executable subset of Linux posix_spawn.
 * glibc file-actions are opaque guest storage, never cast to host types.
 * No Linux executable emulation, no native fd numbers from the guest,
 * no spawn attributes until their ABI is implemented. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include "guest_fd.h"
#include <spawn.h>
#include <pthread.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "nvg_note.h"   /* its refusals, in the system's log; its lines on stderr, only when asked for */
#ifdef __APPLE__
#include <crt_externs.h>
#endif
int *nvg_errno_location(void);
#define ACTION_SETS 32
#define ACTIONS 64
#define PATH_LIMIT 4096
enum {DUP=1,OPEN=2};
struct action {int type,src,dst,flags;unsigned mode;char *path;};
struct action_set {const void *key;unsigned count;struct action a[ACTIONS];};
static struct action_set sets[ACTION_SETS];
static pthread_mutex_t action_lock=PTHREAD_MUTEX_INITIALIZER;
static struct action_set *lookup(const void *key){
    if(key)for(unsigned i=0;i<ACTION_SETS;i++)if(sets[i].key==key)return &sets[i];
    return NULL;
}
static int fd_ok(int fd){return fd>=0&&fd<NVG_SPAWN_FD_LIMIT;}
static int native_error(int e){
    switch(e){case 0:return 0;case EPERM:return 1;case ENOENT:return 2;case EINTR:return 4;
    case EIO:return 5;case E2BIG:return 7;case ENOEXEC:return 8;case EBADF:return 9;
    case EAGAIN:return 11;case ENOMEM:return 12;case EACCES:return 13;case EFAULT:return 14;
    case EBUSY:return 16;case EEXIST:return 17;case ENOTDIR:return 20;case EISDIR:return 21;
    case EINVAL:return 22;case ENFILE:return 23;case EMFILE:return 24;case EFBIG:return 27;
    case ENOSPC:return 28;case EROFS:return 30;case ENAMETOOLONG:return 36;case ENOSYS:return 38;
    case ELOOP:return 40;case EOVERFLOW:return 75;case ENOTSUP:return 95;default:return 5;}
}
int nvg_worker_posix_spawn_file_actions_init(void *key){
    if(!key)return 22;
    pthread_mutex_lock(&action_lock);int rc=12;
    if(lookup(key))rc=16;
    else for(unsigned i=0;i<ACTION_SETS;i++)if(!sets[i].key){sets[i].key=key;rc=0;break;}
    pthread_mutex_unlock(&action_lock);return rc;
}
int nvg_worker_posix_spawn_file_actions_destroy(void *key){
    pthread_mutex_lock(&action_lock);
    struct action_set *s=lookup(key);
    if(s){for(unsigned i=0;i<s->count;i++)free(s->a[i].path);memset(s,0,sizeof(*s));}
    pthread_mutex_unlock(&action_lock);return s?0:22;
}
int nvg_worker_posix_spawn_file_actions_adddup2(void *key,int src,int dst){
    if(!fd_ok(src)||!fd_ok(dst))return 9;
    pthread_mutex_lock(&action_lock);struct action_set *s=lookup(key);
    int rc=!s?22:s->count==ACTIONS?12:0;
    if(!rc)s->a[s->count++]=(struct action){.type=DUP,.src=src,.dst=dst};
    pthread_mutex_unlock(&action_lock);return rc;
}
static int open_flags(int flags,int *out){
    const int supported=3|0x40|0x80|0x200|0x400|0x800|0x8000|0x20000;
    if((flags&~supported)||(flags&3)==3||((flags&0x200)&&(flags&3)==0))return 22;
    int f=(flags&3)==0?O_RDONLY:(flags&3)==1?O_WRONLY:O_RDWR;
    if(flags&0x40)f|=O_CREAT;
    if(flags&0x80)f|=O_EXCL;
    if(flags&0x200)f|=O_TRUNC;
    if(flags&0x400)f|=O_APPEND;
    if(flags&0x800)f|=O_NONBLOCK;
    if(flags&0x20000)f|=O_NOFOLLOW;
    *out=f;return 0;
}
int nvg_worker_posix_spawn_file_actions_addopen(void *key,int dst,const char *path,int flags,unsigned mode){
    if(!fd_ok(dst))return 9;
    if(!path)return 14;
    size_t n=strnlen(path,PATH_LIMIT);
    if(!n)return 2;
    if(n==PATH_LIMIT)return 36;
    if(!strcmp(path,"/dev")||!strncmp(path,"/dev/",5))return 95;
    int native,rc=open_flags(flags,&native);
    if(rc)return rc;
    pthread_mutex_lock(&action_lock);struct action_set *s=lookup(key);
    rc=!s?22:s->count==ACTIONS?12:0;
    if(!rc){
        int saved=errno;char *copy=strdup(path);errno=saved;
        if(!copy)rc=12;
        else s->a[s->count++]=(struct action){.type=OPEN,.dst=dst,.flags=native,.mode=mode&07777u,.path=copy};
    }
    pthread_mutex_unlock(&action_lock);return rc;
}
#ifdef __APPLE__
/* Darwin closes all ambient descriptors unless explicitly inherited.
 * Preflight regular files, not device nodes. This is not a pathname sandbox:
 * filesystem changes by other processes can race the spawn. */
static int check_open(const struct action *a){
    struct stat st;
    int rc=(a->flags&O_NOFOLLOW)?lstat(a->path,&st):stat(a->path,&st);
    if(rc)return errno==ENOENT&&(a->flags&O_CREAT)?0:native_error(errno);
    return S_ISREG(st.st_mode)?0:S_ISLNK(st.st_mode)?40:95;
}
/* Reject known unsupported executable formats before SETEXEC can mutate
 * the process descriptor table. This is a format preflight, not proof that
 * XNU will accept the image. Scripts and execute-only files remain outside
 * the reviewed replacement subset. */
static int check_exec_image(const char *path){
    int fd=open(path,O_RDONLY|O_CLOEXEC|O_NONBLOCK);
    if(fd<0)return native_error(errno);
    struct stat st;
    unsigned char magic[4]={0};
    int rc=0;
    if(fstat(fd,&st)<0)rc=native_error(errno);
    else if(!S_ISREG(st.st_mode))rc=13;
    else{
        ssize_t n=pread(fd,magic,sizeof(magic),0);
        if(n<0)rc=native_error(errno);
        else if(n!=4)rc=8;
        else{
            static const unsigned char accepted[][4]={
                {0xcf,0xfa,0xed,0xfe}, /* MH_MAGIC_64 little endian */
                {0xca,0xfe,0xba,0xbe}, /* FAT_MAGIC big endian */
                {0xbe,0xba,0xfe,0xca},
                {0xca,0xfe,0xba,0xbf}, /* FAT_MAGIC_64 */
                {0xbf,0xba,0xfe,0xca}
            };
            rc=8;
            for(size_t i=0;i<sizeof(accepted)/sizeof(accepted[0]);i++)
                if(!memcmp(magic,accepted[i],4)){rc=0;break;}
        }
    }
    (void)close(fd);return rc;
}
static int spawn_native(pid_t *pid,const char *path,const struct action_set *s,char *const argv[],char *const envp[],int replace){
    struct nvg_spawn_fd fds[NVG_SPAWN_FD_LIMIT];
    unsigned char state[NVG_SPAWN_FD_LIMIT]={0}; /* 1=inherited, 2=guest CLOEXEC */
    int highest=2;
    if(s)for(unsigned i=0;i<s->count;i++){
        const struct action *a=&s->a[i];
        if(a->dst>highest)highest=a->dst;
        if(a->type==DUP&&a->src>highest)highest=a->src;
        if(a->type==OPEN){int e=check_open(a);if(e)return e;}
    }
    int rc=nvg_guest_spawn_snapshot(fds,highest);
    if(rc)return rc;
    posix_spawn_file_actions_t native;
    posix_spawnattr_t attr;
    int actions_ready=0,attr_ready=0;
    int e=posix_spawn_file_actions_init(&native);
    if(e){rc=native_error(e);goto done;}
    actions_ready=1;
    e=posix_spawnattr_init(&attr);
    if(e){rc=native_error(e);goto done;}
    attr_ready=1;
    e=posix_spawnattr_setflags(&attr,(short)(POSIX_SPAWN_CLOEXEC_DEFAULT|(replace?POSIX_SPAWN_SETEXEC:0)));
    if(e){rc=native_error(e);goto done;}
    for(int i=0;i<NVG_SPAWN_FD_LIMIT;i++)if(fds[i].native>=0){
        /* SETEXEC has no subsequent guest file actions: never create a
         * CLOEXEC guest destination merely to close it again. */
        if(replace&&fds[i].cloexec)continue;
        e=posix_spawn_file_actions_adddup2(&native,fds[i].native,i);
        if(e){rc=native_error(e);goto done;}
        state[i]=fds[i].cloexec?2:1;
    }
    if(s)for(unsigned i=0;i<s->count;i++){
        const struct action *a=&s->a[i];
        if(a->type==DUP){
            if(!state[a->src]){rc=fds[a->src].virtual_fd?95:9;goto done;}
            e=a->src==a->dst?0:posix_spawn_file_actions_adddup2(&native,a->src,a->dst);
        }else{
            e=posix_spawn_file_actions_addopen(&native,a->dst,a->path,a->flags,(mode_t)a->mode);
        }
        if(e){rc=native_error(e);goto done;}
        state[a->dst]=1;
    }
    for(int i=0;i<NVG_SPAWN_FD_LIMIT;i++)if(state[i]==2){
        e=posix_spawn_file_actions_addclose(&native,i);
        if(e){rc=native_error(e);goto done;}
    }
    if(replace){
        /* XNU's exec-copy path can discard CLOEXEC source descriptors
         * before file actions. Clear only our private snapshot pins that
         * are needed by DUP2, not any original host/guest descriptors.
         * CLOEXEC_DEFAULT still excludes the pins from the final image.
         * The worker must serialize all native process creation here. */
        for(int i=0;i<NVG_SPAWN_FD_LIMIT;i++)if(fds[i].native>=0&&!fds[i].cloexec){
            int pin=fds[i].native;
            if(fcntl(pin,F_SETFD,0)<0){rc=native_error(errno);goto done;}
            int flags=fcntl(pin,F_GETFD);
            if(flags<0||(flags&FD_CLOEXEC)){rc=flags<0?native_error(errno):5;goto done;}
            fprintf(stderr,"NVG_EXEC_INHERIT source=%d guest=%d flags=0x%x\n",pin,i,flags);
        }
        fflush(stderr);
    }
    e=posix_spawn(pid,path,&native,&attr,argv,envp);
    /* SETEXEC success never returns. Do not silently fall back to a child. */
    if(replace&&!e)_Exit(87);
    if(replace&&e){
        /* A returned late SETEXEC failure may already have changed host
         * descriptors. No rollback guarantee: stop the disposable worker,
         * rather than resume using potentially invalid guest mappings. */
        fprintf(stderr,"NVG_EXEC_SETEXEC_LATE_FAILURE native_errno=%d linux_errno=%d\n",e,native_error(e));
        fflush(stderr);_Exit(89);
    }
    rc=native_error(e);
done:
    if(attr_ready)(void)posix_spawnattr_destroy(&attr);
    if(actions_ready)(void)posix_spawn_file_actions_destroy(&native);
    for(int i=0;i<NVG_SPAWN_FD_LIMIT;i++)if(fds[i].native>=0)(void)close(fds[i].native);
    return rc;
}
#endif
int nvg_worker_posix_spawn(int *pid,const char *path,const void *actions,const void *attr,char *const argv[],char *const envp[]){
    if(!pid||!path||!argv||!argv[0]||!envp)return 14;
    if(attr)return 95;
    if(path[0]!='/')return 95;
    pthread_mutex_lock(&action_lock);
    const struct action_set *s=lookup(actions);
    int rc=actions&&!s?22:0,saved=errno;
#ifdef __APPLE__
    pid_t child=0;
    if(!rc)rc=spawn_native(&child,path,s,argv,envp,0);
    if(!rc)*pid=(int)child;
#else
    if(!rc)rc=native_error(ENOTSUP); /* no reviewed close-all policy on Linux test host */
#endif
    errno=saved;pthread_mutex_unlock(&action_lock);return rc;
}

/* Worker-only native executable replacement. Snapshot guest fds before
 * SETEXEC, not raw host integers. No ELF executable loader in this path.
 * As with spawn, callers must serialize guest descriptor/environment changes
 * around replacement. Native error mapping on a returned failure. */
int nvg_worker_execve(const char *path,char *const argv[],char *const envp[]){
    int rc=0,saved=errno;
    if(!path||!argv||!argv[0]||!envp)rc=14;
    else if(!*path)rc=2;
    else{
#ifdef __APPLE__
        struct stat st;
        if(stat(path,&st)<0)rc=native_error(errno);
        else if(!S_ISREG(st.st_mode))rc=13;
        else if(access(path,X_OK)<0)rc=native_error(errno);
        else if((rc=check_exec_image(path))!=0){/* preflight refused */}
        else{
            pthread_mutex_lock(&action_lock);
            rc=spawn_native(NULL,path,NULL,argv,envp,1);
            pthread_mutex_unlock(&action_lock);
        }
#else
        rc=95; /* no reviewed Linux replacement descriptor policy */
#endif
    }
    errno=saved;*nvg_errno_location()=rc;return -1;
}
int nvg_worker_execv(const char *path,char *const argv[]){
#ifdef __APPLE__
    return nvg_worker_execve(path,argv,*_NSGetEnviron());
#else
    extern char **environ;
    return nvg_worker_execve(path,argv,environ);
#endif
}
