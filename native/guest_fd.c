/* Experimental isolated guest descriptor namespace. Not interposed into
 * ELF imports until all fd consumers have migrated. No kernel escape dispatch. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "guest_fd.h"
#include "vfd.h"
#include <pthread.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
int *nvg_errno_location(void);
enum { FREE=0, HOST=1, CONTROL=2, LIMIT=1024 };
struct entry {int kind,host,cloexec;nvg_vfd token;};
static struct entry table[LIMIT];
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static int fail(int e){*nvg_errno_location()=e;return -1;}
static int map_error(int e){
    switch(e){
        case EPERM:return 1;case EINTR:return 4;case EIO:return 5;
        case EBADF:return 9;case EAGAIN:return 11;case ENOMEM:return 12;
        case EACCES:return 13;case EFAULT:return 14;case EINVAL:return 22;
        case ENFILE:return 23;case EMFILE:return 24;case ENOSPC:return 28;
        case EPIPE:return 32;case ENOTSUP:return 95;default:return 5;
    }
}
static int live(int fd){return fd>=0&&fd<LIMIT&&table[fd].kind!=FREE;}
static int slot(int minimum){
    for(int i=minimum;i<LIMIT;i++)if(table[i].kind==FREE)return i;
    return -1;
}
static int duplicate_native(int fd){
    int old=errno,v=fcntl(fd,F_DUPFD_CLOEXEC,0),e=errno;errno=old;
    return v<0?fail(map_error(e)):v;
}
static void close_native(int fd){int old=errno;(void)close(fd);errno=old;}
int nvg_guest_import(int host,int cloexec){
    if(cloexec!=0&&cloexec!=1)return fail(22);
    /* Own a duplicate before checking type; external caller must keep
     * source alive until import returns. All native copies are CLOEXEC. */
    int owned=duplicate_native(host);if(owned<0)return -1;
    struct stat st;int old=errno,rc=fstat(owned,&st),e=errno;errno=old;
    if(rc){close_native(owned);return fail(map_error(e));}
    if(!S_ISREG(st.st_mode)&&!S_ISFIFO(st.st_mode)&&!S_ISDIR(st.st_mode)){
        close_native(owned);return fail(95);
    }
    pthread_mutex_lock(&lock);
    int i=slot(3);
    if(i>=0)table[i]=(struct entry){HOST,owned,cloexec,0};
    pthread_mutex_unlock(&lock);
    if(i<0){close_native(owned);return fail(24);}return i;
}
int nvg_guest_open_control(const char *path,int flags){
    pthread_mutex_lock(&lock);
    int i=slot(3),rc=0;nvg_vfd token=0;
    if(i<0)rc=24;
    else if(!(rc=nvg_vfd_open(path,flags,&token)))
        table[i]=(struct entry){CONTROL,-1,!!(flags&0x80000),token};
    pthread_mutex_unlock(&lock);
    return rc?fail(rc):i;
}
int nvg_guest_dup(int fd,int minimum,int cloexec){
    if(minimum<0||minimum>=LIMIT||(cloexec!=0&&cloexec!=1))return fail(22);
    pthread_mutex_lock(&lock);
    int i=-1,rc=0;
    if(!live(fd))rc=9;
    else if((i=slot(minimum))<0)rc=24;
    else{
        struct entry e=table[fd];e.cloexec=cloexec;
        if(e.kind==CONTROL)rc=nvg_vfd_dup(e.token,&e.token);
        else{e.host=duplicate_native(e.host);if(e.host<0)rc=*nvg_errno_location();}
        if(!rc)table[i]=e;
    }
    pthread_mutex_unlock(&lock);return rc?fail(rc):i;
}
int nvg_guest_getfd(int fd){
    pthread_mutex_lock(&lock);int v=live(fd)?table[fd].cloexec:-1;
    pthread_mutex_unlock(&lock);return v<0?fail(9):v;
}
int nvg_guest_setfd(int fd,int flags){
    if(flags&~1)return fail(22);
    pthread_mutex_lock(&lock);int ok=live(fd);
    if(ok)table[fd].cloexec=flags;
    pthread_mutex_unlock(&lock);return ok?0:fail(9);
}
int nvg_guest_close(int fd){
    pthread_mutex_lock(&lock);
    if(!live(fd)){pthread_mutex_unlock(&lock);return fail(9);}
    struct entry e=table[fd];int rc=0;
    if(e.kind==CONTROL)rc=nvg_vfd_close(e.token);
    else close_native(e.host);
    if(!rc)table[fd]=(struct entry){0};
    pthread_mutex_unlock(&lock);return rc?fail(rc):0;
}
/* Pin ordinary open-file descriptions using a private native duplicate.
 * No registry lock held during a potentially blocking read/write. */
static int pin(int fd){
    pthread_mutex_lock(&lock);int v;
    if(!live(fd))v=fail(9);
    else if(table[fd].kind!=HOST)v=fail(95);
    else v=duplicate_native(table[fd].host);
    pthread_mutex_unlock(&lock);return v;
}
ssize_t nvg_guest_read(int fd,void *buf,size_t n){
    int native=pin(fd);if(native<0)return -1;
    int old=errno;ssize_t v=read(native,buf,n);int e=errno;errno=old;
    close_native(native);return v<0?fail(map_error(e)):v;
}
ssize_t nvg_guest_write(int fd,const void *buf,size_t n){
    int native=pin(fd);if(native<0)return -1;
    int old=errno;ssize_t v=write(native,buf,n);int e=errno;errno=old;
    close_native(native);return v<0?fail(map_error(e)):v;
}
int nvg_guest_caps(int fd,uint64_t *out){
    pthread_mutex_lock(&lock);int rc;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else rc=nvg_vfd_caps(table[fd].token,out);
    pthread_mutex_unlock(&lock);return rc?fail(rc):0;
}
int nvg_guest_empty(void){
    pthread_mutex_lock(&lock);int empty=1;
    for(int i=0;i<LIMIT;i++)if(table[i].kind){empty=0;break;}
    pthread_mutex_unlock(&lock);return empty;
}
