/* Isolated consumer integration; never registered in the vendor ELF resolver.
 * Caller serializes operations on each FILE/DIR, including close. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "guest_consumers.h"
#include "guest_fd.h"
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
int *nvg_errno_location(void);
FILE *nvg_fdopen(int,const char *);
int nvg_fclose(FILE *);
void *nvg_mmap(void *,size_t,int,int,int,int64_t);
static int fail(int e){*nvg_errno_location()=e;return -1;}
static void close_native(int fd){int e=errno;(void)close(fd);errno=e;}
int nvg_guest_fxstat(int ver,int fd,struct nvg_stat *out){
    int pin=nvg_guest_pin_native(fd);if(pin<0)return -1;
    int rc=nvg___fxstat(ver,pin,out);close_native(pin);return rc;
}
void *nvg_guest_mmap(void *p,size_t n,int prot,int flags,int fd,int64_t off){
    if(flags&0x20)return nvg_mmap(p,n,prot,flags,fd,off);
    int pin=nvg_guest_pin_native(fd);if(pin<0)return MAP_FAILED;
    void *v=nvg_mmap(p,n,prot,flags,pin,off);close_native(pin);return v;
}
#define LIMIT 1024
struct owner {void *stream;int kind,fd;};
static struct owner owners[LIMIT];
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static int register_owner(void *stream,int kind,int fd){
    pthread_mutex_lock(&lock);int i;
    for(i=0;i<LIMIT&&owners[i].stream;i++){}
    if(i<LIMIT)owners[i]=(struct owner){stream,kind,fd};
    pthread_mutex_unlock(&lock);return i<LIMIT?0:fail(24);
}
static int get_owner(void *stream,int kind,int take){
    int fd=-1;pthread_mutex_lock(&lock);
    if(stream)for(int i=0;i<LIMIT;i++)
        if(owners[i].stream==stream&&owners[i].kind==kind){
            fd=owners[i].fd;if(take)owners[i]=(struct owner){0};break;
        }
    pthread_mutex_unlock(&lock);return fd<0?fail(9):fd;
}
FILE *nvg_guest_fdopen(int fd,const char *mode){
    int pin=nvg_guest_claim_native(fd);if(pin<0)return NULL;
    FILE *f=nvg_fdopen(pin,mode);
    if(!f){close_native(pin);nvg_guest_release_claim(fd,0);return NULL;}
    if(register_owner(f,1,fd)){
        int e=*nvg_errno_location();nvg_fclose(f);nvg_guest_release_claim(fd,0);fail(e);return NULL;
    }
    return f;
}
static int mode_flags(const char *m){
    if(!m||!*m)return -1;
    int flags;
    switch(*m++){case 'r':flags=0;break;case 'w':flags=1|0x40|0x200;break;
        case 'a':flags=1|0x40|0x400;break;default:return -1;}
    int plus=0,binary=0;
    while(*m){if(*m=='+'&&!plus)plus=1;else if(*m=='b'&&!binary)binary=1;else return -1;m++;}
    if(plus)flags=(flags&~3)|2;
    return flags;
}
FILE *nvg_guest_fopen(const char *path,const char *mode){
    int flags=mode_flags(mode);
    if(flags<0){fail(22);return NULL;}
    /* Do not even open the control client on a stdio path. */
    if(path&&(!strcmp(path,"/dev/nvidiactl"))){fail(95);return NULL;}
    int fd=nvg_guest_open(path,flags,0666);if(fd<0)return NULL;
    FILE *f=nvg_guest_fdopen(fd,mode);
    if(!f){int e=*nvg_errno_location();nvg_guest_close(fd);fail(e);}
    return f;
}
int nvg_guest_fileno(FILE *f){return get_owner(f,1,0);}
int nvg_guest_fclose(FILE *f){
    int fd=get_owner(f,1,1);if(fd<0)return -1;
    int rc=nvg_fclose(f),e=*nvg_errno_location();
    int release=nvg_guest_release_claim(fd,1);
    if(rc){fail(e);return rc;}return release;
}
struct nvg_dir *nvg_guest_opendir(const char *path){
    struct nvg_dir *d=nvg_opendir(path);if(!d)return NULL;
    int native=nvg_dirfd(d);
    int fd=native<0?-1:nvg_guest_import(native,1);
    if(fd<0){int e=*nvg_errno_location();nvg_closedir(d);fail(e);return NULL;}
    int pin=nvg_guest_claim_native(fd);
    if(pin<0){int e=*nvg_errno_location();nvg_guest_close(fd);nvg_closedir(d);fail(e);return NULL;}
    close_native(pin);
    if(register_owner(d,2,fd)){
        int e=*nvg_errno_location();nvg_guest_release_claim(fd,1);nvg_closedir(d);fail(e);return NULL;
    }
    return d;
}
int nvg_guest_dirfd(struct nvg_dir *d){return get_owner(d,2,0);}
int nvg_guest_closedir(struct nvg_dir *d){
    int fd=get_owner(d,2,1);if(fd<0)return -1;
    int rc=nvg_closedir(d),e=*nvg_errno_location();
    int release=nvg_guest_release_claim(fd,1);
    if(rc){fail(e);return rc;}return release;
}
