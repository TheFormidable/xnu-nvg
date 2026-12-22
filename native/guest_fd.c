/* Experimental isolated guest descriptor namespace. Not interposed into
 * ELF imports until all fd consumers have migrated. No kernel escape dispatch. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include "guest_fd.h"
#include "vfd.h"
#include "uvm_fd.h"
#include <pthread.h>
#ifdef __APPLE__
#include <mach/mach.h>
#include <mach/mach_vm.h>
#endif
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <errno.h>
#include <string.h>
#include <stdio.h>
#include "nvg_note.h"   /* refusals reach the unified log too */
#include <time.h>
#include <sys/socket.h>
#include "io_trace.h"
NVG_IO_ENABLE(nvg_device_trace_enable)
int *nvg_errno_location(void);
enum { FREE=0, HOST=1, CONTROL=2, DEVICE=3, UVM=4, EVENT=5, LIMIT=1024 };
struct entry {int kind,host,cloexec;nvg_vfd token;int claimed;int sx;int fl;};   /* sx: socket extras slot+1 (Stage 149), 0 none;
 * fl: Linux file status flags of a CONTROL/DEVICE/UVM file: access mode, O_APPEND 0x400, O_NONBLOCK 0x800 */
static struct entry table[LIMIT];
static uint64_t generations[LIMIT];
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
#include "lock_wait.h"
static struct nvg_lock_wait lock_wait={.name="guest_fd"};
__attribute__((destructor)) static void lock_wait_at_exit(void){nvg_lock_wait_report(&lock_wait);}
static int fail(int e){*nvg_errno_location()=e;return -1;}
static int duplicate_native(int fd);
static int map_error(int e){
    switch(e){
        case EPERM:return 1;case ENOENT:return 2;case EINTR:return 4;case EIO:return 5;
        case EEXIST:return 17;case ENOTDIR:return 20;case EISDIR:return 21;
        case ELOOP:return 40;case ENAMETOOLONG:return 36;case ESPIPE:return 29;
        case EROFS:return 30;case EFBIG:return 27;case EOVERFLOW:return 75;
        case EBADF:return 9;case ENOTTY:return 25;case EAGAIN:return 11;case ENOMEM:return 12;
        case EACCES:return 13;case EFAULT:return 14;case EINVAL:return 22;
        case ENFILE:return 23;case EMFILE:return 24;case ENOSPC:return 28;
        case EPIPE:return 32;case ENOTSUP:return 95;default:return 5;
    }
}
/* GPU connections: never inherited, never duplicated into a fork. */
/* Eventfd counters live in this process only, so a fork or an inherited spawn
 * descriptor could never share them: they are kept out of both like the GPU kinds. */
static int virtual_kind(int kind){return kind==CONTROL||kind==DEVICE||kind==UVM||kind==EVENT;}

/* ---------- Linux eventfd (EVENT) ----------
 * A real 64-bit counter with eventfd(2) semantics: EFD_SEMAPHORE, EFD_NONBLOCK,
 * EFD_CLOEXEC; 8-byte reads and writes; EINVAL for short buffers and for
 * UINT64_MAX; EAGAIN (non-blocking) or a wait (blocking) when the counter is
 * zero on read or would pass UINT64_MAX-1 on write. poll/select readiness comes
 * from a private host socketpair that holds one byte exactly while the counter
 * is nonzero, so a host poll() on its read end reports POLLIN iff Linux would.
 * The non-blocking flag belongs to the open file description, shared by dups.
 * Token: slot index in the low 16 bits, slot generation above. Lock order:
 * the descriptor table lock, then efd_lock; efd code never takes the table lock. */
#define EFD_LIMIT 1024   /* as many as guest descriptors (Linux: RLIMIT_NOFILE) */
struct efd {int used,refs,semaphore,nonblock,signalled,ready[2];uint64_t count,generation;pthread_cond_t changed;int timer;};
static void tfd_forget(nvg_vfd token);
static struct efd efds[EFD_LIMIT];
static pthread_mutex_t efd_lock=PTHREAD_MUTEX_INITIALIZER;
static struct efd *efd_get(nvg_vfd token){
    unsigned i=(unsigned)(token&0xffff);
    if(i>=EFD_LIMIT||!efds[i].used||efds[i].generation!=token>>16)return NULL;
    return &efds[i];
}
/* Keep the readiness byte in step with the counter; called with efd_lock held. */
static int efd_sync(struct efd *o){
    int saved=errno,rc=0;
    if(o->count&&!o->signalled){
        char b=1;if(write(o->ready[1],&b,1)!=1)rc=map_error(errno);else o->signalled=1;
    }else if(!o->count&&o->signalled){
        char b;if(read(o->ready[0],&b,1)!=1)rc=map_error(errno);else o->signalled=0;
    }
    errno=saved;return rc;
}
static int efd_create(unsigned initval,int semaphore,int nonblock,nvg_vfd *out){
    int sp[2],saved=errno,e=0;
    if(socketpair(AF_UNIX,SOCK_STREAM,0,sp)){e=errno;errno=saved;return map_error(e);}
    for(int k=0;k<2&&!e;k++){
        int f=fcntl(sp[k],F_GETFL);
        if(f<0||fcntl(sp[k],F_SETFD,FD_CLOEXEC)<0||fcntl(sp[k],F_SETFL,f|O_NONBLOCK)<0)e=errno;
    }
    errno=saved;
    int rc=e?map_error(e):0;
    if(!rc){
        pthread_mutex_lock(&efd_lock);
        unsigned i=0;while(i<EFD_LIMIT&&efds[i].used)i++;
        if(i==EFD_LIMIT)rc=24;
        else{
            struct efd *o=&efds[i];uint64_t g=o->generation+1;
            *o=(struct efd){1,1,semaphore,nonblock,0,{sp[0],sp[1]},initval,g,PTHREAD_COND_INITIALIZER,0};
            if((rc=efd_sync(o)))o->used=0;
            else *out=(g<<16)|i;
        }
        pthread_mutex_unlock(&efd_lock);
    }
    if(rc){close(sp[0]);close(sp[1]);errno=saved;}
    return rc;
}
static int efd_ref(nvg_vfd token){
    pthread_mutex_lock(&efd_lock);struct efd *o=efd_get(token);int rc=0;
    if(!o)rc=9;else o->refs++;
    pthread_mutex_unlock(&efd_lock);return rc;
}
static int efd_unref(nvg_vfd token){
    pthread_mutex_lock(&efd_lock);struct efd *o=efd_get(token);int rc=0,a=-1,b=-1;
    if(!o)rc=9;
    int timer=0;
    if(o&&!--o->refs){a=o->ready[0];b=o->ready[1];timer=o->timer;pthread_cond_destroy(&o->changed);o->used=0;}
    pthread_mutex_unlock(&efd_lock);
    if(timer)tfd_forget(token);
    if(a>=0){int saved=errno;close(a);close(b);errno=saved;}
    return rc;
}
static void tfd_flush(nvg_vfd token);
static ssize_t efd_read(nvg_vfd token,void *buf,size_t n){
    if(n<8)return fail(22);
    if(!buf)return fail(14);
    tfd_flush(token);
    pthread_mutex_lock(&efd_lock);struct efd *o=efd_get(token);int rc=0;uint64_t v=0;
    while(o&&!o->count&&!o->nonblock)pthread_cond_wait(&o->changed,&efd_lock);
    if(!o)rc=9;
    else if(!o->count)rc=11;
    else{
        uint64_t old=o->count;v=o->semaphore?1:old;o->count-=v;
        if((rc=efd_sync(o)))o->count=old;
        else pthread_cond_broadcast(&o->changed);
    }
    pthread_mutex_unlock(&efd_lock);
    if(rc)return fail(rc);
    memcpy(buf,&v,8);return 8;
}
static ssize_t efd_write(nvg_vfd token,const void *buf,size_t n){
    if(n<8)return fail(22);
    if(!buf)return fail(14);
    uint64_t v;memcpy(&v,buf,8);
    if(v==UINT64_MAX)return fail(22);
    pthread_mutex_lock(&efd_lock);struct efd *o=efd_get(token);int rc=0;
    while(o&&!o->timer&&UINT64_MAX-1-o->count<v&&!o->nonblock)pthread_cond_wait(&o->changed,&efd_lock);
    if(!o)rc=9;
    else if(o->timer)rc=22;
    else if(UINT64_MAX-1-o->count<v)rc=11;
    else if(v){
        uint64_t old=o->count;o->count+=v;
        if((rc=efd_sync(o)))o->count=old;
        else pthread_cond_broadcast(&o->changed);
    }
    pthread_mutex_unlock(&efd_lock);
    return rc?fail(rc):8;
}
/* Linux eventfd F_GETFL: O_RDWR plus O_NONBLOCK. F_SETFL changes only O_NONBLOCK. */
static int efd_flags(nvg_vfd token,int set,int nonblock){
    pthread_mutex_lock(&efd_lock);struct efd *o=efd_get(token);int v;
    if(!o)v=-9;
    else{if(set){o->nonblock=nonblock;pthread_cond_broadcast(&o->changed);}v=2|(o->nonblock?0x800:0);}
    pthread_mutex_unlock(&efd_lock);return v;
}
/* poll/select only: a duplicate of the readiness end; write-full is reported separately. */
static int efd_ready_fd(nvg_vfd token,int *full){
    pthread_mutex_lock(&efd_lock);struct efd *o=efd_get(token);int v;
    if(!o)v=fail(9);
    else{v=duplicate_native(o->ready[0]);*full=o->count==UINT64_MAX-1;}
    pthread_mutex_unlock(&efd_lock);return v;
}

/* ---------- Linux timerfd ----------
 * A timerfd is the eventfd counter above (read returns and clears the number of
 * expirations, poll reports POLLIN while it is nonzero, write is EINVAL) fed by
 * one host thread that keeps every armed timer's next deadline on the monotonic
 * clock. Lock order: tfd_lock, then efd_lock. */
#define TFD_LIMIT 256
struct tfd {int used;nvg_vfd token;uint64_t next,interval;int realtime;};
static struct tfd tfds[TFD_LIMIT];
static pthread_mutex_t tfd_lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t tfd_changed=PTHREAD_COND_INITIALIZER;
static int tfd_running;
static uint64_t tfd_now(clockid_t c){struct timespec t;clock_gettime(c,&t);return (uint64_t)t.tv_sec*1000000000ull+(uint64_t)t.tv_nsec;}
static void tfd_forget(nvg_vfd token){
    pthread_mutex_lock(&tfd_lock);
    for(int i=0;i<TFD_LIMIT;i++)if(tfds[i].used&&tfds[i].token==token)tfds[i].used=0;
    pthread_cond_broadcast(&tfd_changed);
    pthread_mutex_unlock(&tfd_lock);
}
/* Adds the expirations due at `now` to the timer's counter. Called with tfd_lock held. */
static void tfd_expire(struct tfd *t,uint64_t now){
    if(!t->used||!t->next||t->next>now)return;
    uint64_t n=1;
    if(t->interval){n+=(now-t->next)/t->interval;t->next+=n*t->interval;}else t->next=0;
    pthread_mutex_lock(&efd_lock);
    struct efd *o=efd_get(t->token);
    if(!o)t->used=0;
    else{o->count=UINT64_MAX-1-o->count<n?UINT64_MAX-1:o->count+n;(void)efd_sync(o);pthread_cond_broadcast(&o->changed);}
    pthread_mutex_unlock(&efd_lock);
}
/* A read sees every expiration up to now, as on Linux, even if the host woke the timer thread late. */
static void tfd_flush(nvg_vfd token){
    pthread_mutex_lock(&efd_lock);struct efd *o=efd_get(token);int timer=o&&o->timer;pthread_mutex_unlock(&efd_lock);
    if(!timer)return;
    pthread_mutex_lock(&tfd_lock);
    uint64_t now=tfd_now(CLOCK_MONOTONIC);
    for(int i=0;i<TFD_LIMIT;i++)if(tfds[i].used&&tfds[i].token==token)tfd_expire(&tfds[i],now);
    pthread_mutex_unlock(&tfd_lock);
}
static void *tfd_main(void *unused){
    (void)unused;
    pthread_mutex_lock(&tfd_lock);
    for(;;){
        uint64_t now=tfd_now(CLOCK_MONOTONIC),first=0;
        for(int i=0;i<TFD_LIMIT;i++){
            struct tfd *t=&tfds[i];
            if(!t->used||!t->next)continue;
            tfd_expire(t,now);
            if(t->used&&t->next&&(!first||t->next<first))first=t->next;
        }
        if(!first)pthread_cond_wait(&tfd_changed,&tfd_lock);
        else{
#ifdef __APPLE__
            /* relative wait: a step of the wall clock must not move the deadline */
            uint64_t left=first-now;
            struct timespec rel={(time_t)(left/1000000000ull),(long)(left%1000000000ull)};
            (void)pthread_cond_timedwait_relative_np(&tfd_changed,&tfd_lock,&rel);
#else
            uint64_t wall=tfd_now(CLOCK_REALTIME)+(first-now);
            struct timespec until={(time_t)(wall/1000000000ull),(long)(wall%1000000000ull)};
            (void)pthread_cond_timedwait(&tfd_changed,&tfd_lock,&until);
#endif
        }
    }
    return NULL;
}
/* Registers a new counter as a timer and starts the timer thread on first use. */
static int tfd_register(nvg_vfd token,int realtime){
    int rc=24;
    pthread_mutex_lock(&tfd_lock);
    if(!tfd_running){
        pthread_t th;pthread_attr_t at;pthread_attr_init(&at);pthread_attr_setdetachstate(&at,PTHREAD_CREATE_DETACHED);
        int e=pthread_create(&th,&at,tfd_main,NULL);pthread_attr_destroy(&at);
        if(e){pthread_mutex_unlock(&tfd_lock);return map_error(e);}
        tfd_running=1;
    }
    for(int i=0;i<TFD_LIMIT;i++)if(!tfds[i].used){tfds[i]=(struct tfd){1,token,0,0,realtime};rc=0;break;}
    if(!rc){pthread_mutex_lock(&efd_lock);struct efd *o=efd_get(token);if(o)o->timer=1;else rc=9;pthread_mutex_unlock(&efd_lock);}
    pthread_mutex_unlock(&tfd_lock);
    return rc;
}
struct linux_itimerspec {int64_t interval_sec,interval_nsec,value_sec,value_nsec;};
/* timerfd_settime on a counter token: 0 or a Linux errno. */
static int tfd_settime(nvg_vfd token,int absolute,const struct linux_itimerspec *nv,struct linux_itimerspec *old){
    if(nv->value_sec<0||nv->interval_sec<0||nv->value_nsec<0||nv->value_nsec>999999999||nv->interval_nsec<0||nv->interval_nsec>999999999)return 22;
    uint64_t value=(uint64_t)nv->value_sec*1000000000ull+(uint64_t)nv->value_nsec,interval=(uint64_t)nv->interval_sec*1000000000ull+(uint64_t)nv->interval_nsec;
    int rc=22;
    pthread_mutex_lock(&tfd_lock);
    uint64_t now=tfd_now(CLOCK_MONOTONIC);
    for(int i=0;i<TFD_LIMIT;i++){
        struct tfd *t=&tfds[i];
        if(!t->used||t->token!=token)continue;
        if(old){
            uint64_t left=t->next?(t->next>now?t->next-now:1):0;
            *old=(struct linux_itimerspec){(int64_t)(t->interval/1000000000ull),(int64_t)(t->interval%1000000000ull),(int64_t)(left/1000000000ull),(int64_t)(left%1000000000ull)};
        }
        if(!value){t->next=0;t->interval=0;}
        else{
            if(absolute){uint64_t base=tfd_now(t->realtime?CLOCK_REALTIME:CLOCK_MONOTONIC);value=value>base?value-base:0;}
            t->next=now+value;if(!t->next)t->next=1;
            t->interval=interval;
        }
        pthread_mutex_lock(&efd_lock);
        struct efd *o=efd_get(token);
        if(o){o->count=0;(void)efd_sync(o);}
        pthread_mutex_unlock(&efd_lock);
        rc=0;break;
    }
    pthread_cond_broadcast(&tfd_changed);
    pthread_mutex_unlock(&tfd_lock);
    return rc;
}
/* Each kind's own token space: RM descriptors in vfd.c, UVM in uvm_fd.c, eventfd above. */
static int virtual_dup(int kind,nvg_vfd token,nvg_vfd *out){
    if(kind==EVENT){int rc=efd_ref(token);if(!rc)*out=token;return rc;}
    if(kind!=UVM)return nvg_vfd_dup(token,out);
    uint32_t t=0;int rc=nvg_uvm_dup((uint32_t)token,&t);if(!rc)*out=(nvg_vfd)t;return rc;
}
static int virtual_close(int kind,nvg_vfd token){
    if(kind==EVENT)return efd_unref(token);
    return kind==UVM?nvg_uvm_close((uint32_t)token):nvg_vfd_close(token);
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
/* ---------- Stage 149: socket extras ----------
 * State that belongs to a socket's open-file description and that Darwin's kernel cannot hold: the emulated Linux
 * SOCK_SEQPACKET marker with its send/receive serialisation (guest_events.c frames), and the private path an emulated
 * Linux abstract name was bound to (removed when the last guest descriptor of the binding process closes, as the
 * abstract name disappears with its socket). Shared by dup()s; counted under the descriptor table lock. */
#define SX_LIMIT 1024   /* as many as guest descriptors */
struct sockx {int used,refs;unsigned flags;pid_t owner;dev_t dev;ino_t ino;char path[104];int lockfd;pthread_mutex_t send,recv;};
static struct sockx sockxs[SX_LIMIT];
static int sx_new(unsigned flags){
    for(int i=0;i<SX_LIMIT;i++)if(!sockxs[i].used){
        struct sockx *x=&sockxs[i];memset(x->path,0,sizeof x->path);
        x->used=1;x->refs=1;x->flags=flags;x->owner=0;x->dev=0;x->ino=0;x->lockfd=-1;
        pthread_mutex_init(&x->send,NULL);pthread_mutex_init(&x->recv,NULL);return i+1;
    }
    return 0;
}
static void sx_ref(int sx){if(sx>0&&sx<=SX_LIMIT)sockxs[sx-1].refs++;}
/* An abstract name goes away with its binding socket, as on Linux: the socket file, then "<name>.lock" while this
 * process still holds its flock (only if that path is still the locked inode), then the lock itself. Only the process
 * that bound it does this (a forked child never does). Called with the table lock held, or at exit. */
static void sx_release_name(struct sockx *x){
    if(!x->path[0]||x->owner!=getpid())return;
    struct stat st;int old=errno;
    if(!lstat(x->path,&st)&&S_ISSOCK(st.st_mode)&&st.st_dev==x->dev&&st.st_ino==x->ino)(void)unlink(x->path);
    char lockpath[PATH_MAX];struct stat held;
    if(x->lockfd>=0&&snprintf(lockpath,sizeof lockpath,"%s.lock",x->path)<(int)sizeof lockpath&&!fstat(x->lockfd,&held)&&
       !lstat(lockpath,&st)&&st.st_dev==held.st_dev&&st.st_ino==held.st_ino)(void)unlink(lockpath);
    errno=old;x->path[0]=0;
}
/* Process exit closes no guest descriptor, but Linux frees abstract names when the process's sockets close. */
static void sx_exit(void){
    if(pthread_mutex_trylock(&lock))return;   /* exiting while another thread is inside the table: leave it */
    for(int i=0;i<SX_LIMIT;i++)if(sockxs[i].used)sx_release_name(&sockxs[i]);
    nvg_lock_release(&lock,&lock_wait);
}
static void sx_unref(int sx){
    if(sx<=0||sx>SX_LIMIT)return;
    struct sockx *x=&sockxs[sx-1];
    if(--x->refs)return;
    sx_release_name(x);
    if(x->lockfd>=0)close_native(x->lockfd);   /* releases the name's flock once no other copy holds it */
    pthread_mutex_destroy(&x->send);pthread_mutex_destroy(&x->recv);
    x->used=0;
}
/* A separate open-file description owns each inode's guest record locks.
 * Temporary pins and spawned child descriptors cannot retain those locks.
 * Only this closed worker namespace is emulated, not arbitrary host fcntl. */
struct record_lock {int used,fd;dev_t dev;ino_t ino;};
static struct record_lock record_locks[LIMIT];
/* Host-only pre-fork check. OFD locks would be inherited with the wrong
 * process ownership; never duplicate them or virtual GPU resources. */
int nvg_guest_fork_allowed(void){
    nvg_lock_timed(&lock,&lock_wait);int ok=1;
    for(int i=0;i<LIMIT;i++)if(record_locks[i].used||virtual_kind(table[i].kind)){ok=0;break;}
    nvg_lock_release(&lock,&lock_wait);return ok;
}
static int same_inode(const struct stat *st,const struct record_lock *r){
    return r->used&&st->st_dev==r->dev&&st->st_ino==r->ino;
}
static struct record_lock *find_record(const struct stat *st){
    for(int i=0;i<LIMIT;i++)if(same_inode(st,&record_locks[i]))return &record_locks[i];
    return NULL;
}
/* Called under table lock before guest close/replacement/FILE consumption.
 * Closing this independent OFD releases every region for this inode. */
static void release_records(int host){
    int saved=errno;struct stat st;
    if(!fstat(host,&st)){
        struct record_lock *r=find_record(&st);
        if(r){close_native(r->fd);memset(r,0,sizeof(*r));}
    }
    errno=saved;
}
#if defined(F_OFD_SETLK) && defined(F_OFD_GETLK)
static int independent_lock_fd(int host,const struct stat *expected){
    char path[4096];
#ifdef __APPLE__
    if(fcntl(host,F_GETPATH,path)<0)return -1;
    struct stat before;
    if(lstat(path,&before)<0)return -1;
    if(!S_ISREG(before.st_mode)||before.st_dev!=expected->st_dev||before.st_ino!=expected->st_ino){errno=ENOTSUP;return -1;}
    int fd=open(path,O_RDWR|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);   /* read locks need read access (nvg_guest_lock) */
    if(fd<0)fd=open(path,O_WRONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0)fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
#else
    int n=snprintf(path,sizeof(path),"/proc/self/fd/%d",host);
    if(n<0||(size_t)n>=sizeof(path)){errno=EINVAL;return -1;}
    int fd=open(path,O_RDWR|O_CLOEXEC|O_NONBLOCK);
    if(fd<0)fd=open(path,O_WRONLY|O_CLOEXEC|O_NONBLOCK);
    if(fd<0)fd=open(path,O_RDONLY|O_CLOEXEC|O_NONBLOCK);
#endif
    if(fd<0)return -1;
    struct stat actual;
    if(fstat(fd,&actual)<0){int e=errno;close_native(fd);errno=e;return -1;}
    if(!S_ISREG(actual.st_mode)||actual.st_dev!=expected->st_dev||actual.st_ino!=expected->st_ino){
        close_native(fd);errno=ENOTSUP;return -1;
    }
    return fd;
}
#endif
int nvg_worker_lockf(int fd,int cmd,int64_t length){
    /* Linux F_ULOCK=0,F_LOCK=1,F_TLOCK=2,F_TEST=3. Capture the
     * current offset once; keep blocking waits outside the table mutex. */
    if(cmd<0||cmd>3)return fail(22);
#if defined(F_OFD_SETLK) && defined(F_OFD_GETLK)
    int saved=errno,rc=0;uint64_t generation=0;int64_t start=0;
    for(int first=1;;first=0){
        int conflict=0;
        nvg_lock_timed(&lock,&lock_wait);
        if(!live(fd)||( !first&&generation!=generations[fd]))rc=9;
        else if(table[fd].kind!=HOST)rc=95;
        else{
            int host=table[fd].host;struct stat st;
            if(fstat(host,&st)<0)rc=map_error(errno);
            else if(!S_ISREG(st.st_mode))rc=95;
            else{
                if(first){
                    generation=generations[fd];
                    off_t pos=lseek(host,0,SEEK_CUR);
                    if(pos<0)rc=map_error(errno);
                    else{
                        start=(int64_t)pos;
                        if(length<0){
                            if(length< -start)rc=22;
                            else if(length==INT64_MIN)rc=22;
                            else{start+=length;length=-length;}
                        }
                        if(length>0&&start>INT64_MAX-length)rc=75;
                    }
                }
                struct record_lock *r=rc?NULL:find_record(&st);
                int created=0;
                if(!rc&&(cmd==1||cmd==2)){
                    int flags=fcntl(host,F_GETFL);
                    if(flags<0)rc=map_error(errno);
                    else if((flags&O_ACCMODE)==O_RDONLY)rc=9;
                    if(!rc&&!r){
                        for(int i=0;i<LIMIT;i++)if(!record_locks[i].used){r=&record_locks[i];break;}
                        if(!r)rc=24;
                        else{
                            int n=independent_lock_fd(host,&st);
                            if(n<0){rc=map_error(errno);r=NULL;}
                            else{*r=(struct record_lock){1,n,st.st_dev,st.st_ino};created=1;}
                        }
                    }
                }
                if(!rc){
                    struct flock fl={.l_type=cmd==0?F_UNLCK:cmd==3?F_RDLCK:F_WRLCK,
                        .l_whence=SEEK_SET,.l_start=(off_t)start,.l_len=(off_t)length,.l_pid=0};
                    if(cmd==0&&!r){/* No guest-owned lock to release. */}
                    else if(fcntl(r?r->fd:host,cmd==3?F_OFD_GETLK:F_OFD_SETLK,&fl)<0){
                        int e=errno;rc=e==EDEADLK?35:map_error(e);
                        conflict=(e==EAGAIN||e==EACCES);
                    }else if(cmd==3&&fl.l_type!=F_UNLCK)rc=13;
                }
                if(rc&&created){close_native(r->fd);memset(r,0,sizeof(*r));}
            }
        }
        nvg_lock_release(&lock,&lock_wait);
        if(cmd!=1||!conflict)break;
        struct timespec pause={0,10000000};
        if(nanosleep(&pause,NULL)<0){rc=map_error(errno);break;}
        rc=0;
    }
    errno=saved;return rc?fail(rc):0;
#else
    (void)fd;(void)length;return fail(95);
#endif
}
static int import_native(int host,int cloexec,int socket_only){
    if(cloexec!=0&&cloexec!=1)return fail(22);
    /* Own a duplicate before checking type; external caller must keep
     * source alive until import returns. All native copies are CLOEXEC. */
    int owned=duplicate_native(host);if(owned<0)return -1;
    struct stat st;int old=errno,rc=fstat(owned,&st),e=errno;errno=old;
    if(rc){close_native(owned);return fail(map_error(e));}
    /* socket_only 2: the one character device served, the kernel's random bytes (openat_impl) */
    if(socket_only==2?!S_ISCHR(st.st_mode):socket_only?!S_ISSOCK(st.st_mode):(!S_ISREG(st.st_mode)&&!S_ISFIFO(st.st_mode)&&!S_ISDIR(st.st_mode))){
        close_native(owned);return fail(95);
    }
    nvg_lock_timed(&lock,&lock_wait);
    int i=slot(3);
    if(i>=0)table[i]=(struct entry){HOST,owned,cloexec,0,0,0,0};
    nvg_lock_release(&lock,&lock_wait);
    if(i<0){close_native(owned);return fail(24);}return i;
}
int nvg_guest_import(int host,int cloexec){return import_native(host,cloexec,0);}
int nvg_guest_import_socket(int host,int cloexec){return import_native(host,cloexec,1);}
/* Stage 149: a socket with socket extras (flags: NVG_SOCK_SEQPACKET). */
int nvg_guest_import_socket_flags(int host,int cloexec,unsigned flags){
    int g=import_native(host,cloexec,1);
    if(g<0||!flags)return g;
    nvg_lock_timed(&lock,&lock_wait);int sx=sx_new(flags);
    if(sx)table[g].sx=sx;
    nvg_lock_release(&lock,&lock_wait);
    if(!sx){(void)nvg_guest_close(g);return fail(24);}
    return g;
}
/* The socket extras of fd with one reference taken (0: none; -1: EBADF/ENOTSOCK-like). *flags as recorded. */
int nvg_guest_sock_acquire(int fd,unsigned *flags){
    nvg_lock_timed(&lock,&lock_wait);int sx=0;
    if(!live(fd)){nvg_lock_release(&lock,&lock_wait);return fail(9);}
    if(table[fd].kind==HOST&&table[fd].sx){sx=table[fd].sx;sx_ref(sx);}
    if(flags)*flags=sx?sockxs[sx-1].flags:0;
    nvg_lock_release(&lock,&lock_wait);return sx;
}
void nvg_guest_sock_release(int sx){nvg_lock_timed(&lock,&lock_wait);sx_unref(sx);nvg_lock_release(&lock,&lock_wait);}
/* Per-description serialisation (which: 0 send, 1 receive); valid while a reference is held. */
void nvg_guest_sock_lock(int sx,int which,int on){
    if(sx<=0||sx>SX_LIMIT)return;
    pthread_mutex_t *m=which?&sockxs[sx-1].recv:&sockxs[sx-1].send;
    if(on)pthread_mutex_lock(m);else pthread_mutex_unlock(m);
}
/* Record the private path fd's emulated abstract name was bound to and take the name's lock descriptor (creates the
 * extras if needed). On failure the caller keeps lockfd. */
static pthread_once_t sx_exit_once=PTHREAD_ONCE_INIT;
static void sx_exit_register(void){(void)atexit(sx_exit);}
int nvg_guest_sock_bound(int fd,const char *path,int lockfd){
    pthread_once(&sx_exit_once,sx_exit_register);
    struct stat st;int old=errno,rc=lstat(path,&st),e=errno;errno=old;
    if(rc)return fail(map_error(e));
    if(strlen(path)>=sizeof sockxs[0].path)return fail(36);
    nvg_lock_timed(&lock,&lock_wait);rc=0;
    if(!live(fd)||table[fd].kind!=HOST)rc=9;
    else{
        if(!table[fd].sx&&!(table[fd].sx=sx_new(0)))rc=24;
        if(!rc){struct sockx *x=&sockxs[table[fd].sx-1];if(x->path[0])rc=22;else{snprintf(x->path,sizeof x->path,"%s",path);x->owner=getpid();x->dev=st.st_dev;x->ino=st.st_ino;x->lockfd=lockfd;}}
    }
    nvg_lock_release(&lock,&lock_wait);return rc?fail(rc):0;
}
/* guest_events.c installs the SEQPACKET read/write paths, so read(2)/write(2) on such a socket keep message boundaries. */
static ssize_t (*seq_io)(int,void*,size_t,int);
void nvg_guest_seq_io_hook(ssize_t (*fn)(int,void*,size_t,int)){seq_io=fn;}
static int seqpacket_fd(int fd){unsigned f=0;int sx=nvg_guest_sock_acquire(fd,&f);if(sx>0)nvg_guest_sock_release(sx);return sx>0&&(f&1);}
int nvg_guest_device_role(int fd){
    nvg_lock_timed(&lock,&lock_wait);
    int role=live(fd)?(table[fd].kind==CONTROL?1:table[fd].kind==DEVICE?2:0):0;
    nvg_lock_release(&lock,&lock_wait);return role;
}
int nvg_guest_open_control(const char *path,int flags){
    nvg_lock_timed(&lock,&lock_wait);
    int i=slot(3),rc=0;nvg_vfd token=0;
    if(i<0)rc=24;
    else if(!(rc=nvg_vfd_open(path,flags,&token)))
        table[i]=(struct entry){!strcmp(path,"/dev/nvidia0")?DEVICE:CONTROL,-1,!!(flags&0x80000),token,0,0,flags&(3|0xc00)};
    nvg_lock_release(&lock,&lock_wait);
    int result=rc?fail(rc):i;
    nvg_io_log("device_open",path,128,result,*nvg_errno_location(),(unsigned long)flags);
    return result;
}
/* /dev/nvidia-uvm: ENODEV without NVGUVM.kext, as before it existed. */
int nvg_guest_open_uvm(int flags){
    nvg_lock_timed(&lock,&lock_wait);
    int i=slot(3),rc=0;uint32_t token=0;
    if(i<0)rc=24;
    else if(!(rc=nvg_uvm_open(flags,&token)))
        table[i]=(struct entry){UVM,-1,!!(flags&0x80000),(nvg_vfd)token,0,0,flags&(3|0xc00)};
    nvg_lock_release(&lock,&lock_wait);
    int result=rc?fail(rc):i;
    nvg_io_log("device_open","/dev/nvidia-uvm",128,result,*nvg_errno_location(),(unsigned long)flags);
    return result;
}
/* eventfd(2): flags EFD_SEMAPHORE 1, EFD_NONBLOCK 0x800, EFD_CLOEXEC 0x80000; anything else EINVAL. */
int nvg_guest_eventfd(unsigned initval,int flags){
    if(flags&~(1|0x800|0x80000))return fail(22);
    nvg_vfd token=0;int rc=efd_create(initval,flags&1,!!(flags&0x800),&token);
    if(rc)return fail(rc);
    nvg_lock_timed(&lock,&lock_wait);
    int i=slot(3);
    if(i>=0)table[i]=(struct entry){EVENT,-1,!!(flags&0x80000),token,0,0,0};
    nvg_lock_release(&lock,&lock_wait);
    if(i<0){(void)efd_unref(token);return fail(24);}
    return i;
}
/* timerfd_create(2): CLOCK_REALTIME 0, CLOCK_MONOTONIC 1, CLOCK_BOOTTIME 7 and the two ALARM clocks 8, 9;
 * flags TFD_NONBLOCK 0x800, TFD_CLOEXEC 0x80000. */
int nvg_guest_timerfd_create(int clockid,int flags){
    if((clockid!=0&&clockid!=1&&clockid!=7&&clockid!=8&&clockid!=9)||(flags&~(0x800|0x80000)))return fail(22);
    nvg_vfd token=0;int rc=efd_create(0,0,!!(flags&0x800),&token);
    if(rc)return fail(rc);
    if((rc=tfd_register(token,clockid==0||clockid==8))){(void)efd_unref(token);return fail(rc);}
    nvg_lock_timed(&lock,&lock_wait);
    int i=slot(3);
    if(i>=0)table[i]=(struct entry){EVENT,-1,!!(flags&0x80000),token,0,0,0};
    nvg_lock_release(&lock,&lock_wait);
    if(i<0){(void)efd_unref(token);return fail(24);}
    return i;
}
static int event_token(int fd,nvg_vfd *out);
/* timerfd_settime(2): flags TFD_TIMER_ABSTIME 1 and TFD_TIMER_CANCEL_ON_SET 2 (the host clock is not set under us). */
int nvg_guest_timerfd_settime(int fd,int flags,const void *nv,void *old){
    if(flags&~3)return fail(22);
    if(!nv)return fail(14);
    nvg_vfd token=0;int rc=event_token(fd,&token);
    if(rc)return fail(rc==1?22:rc);
    struct linux_itimerspec in,out;memcpy(&in,nv,sizeof in);
    rc=tfd_settime(token,flags&1,&in,old?&out:NULL);
    (void)efd_unref(token);
    if(rc)return fail(rc);
    if(old)memcpy(old,&out,sizeof out);
    return 0;
}
/* shm_open(3)/shm_unlink(3): POSIX shared memory objects are files in one directory, as on Linux (/dev/shm);
 * on macOS that directory is the user's own temporary one. The guest gets an ordinary file descriptor. */
static int shm_path(const char *name,char *out,size_t cap){
    if(!name)return 14;
    while(*name=='/')name++;
    if(!*name||strchr(name,'/')||!strcmp(name,".")||!strcmp(name,".."))return 22;
    if(strlen(name)>255)return 36;
    char dir[1024];
#ifdef __APPLE__
    size_t n=confstr(_CS_DARWIN_USER_TEMP_DIR,dir,sizeof dir-16);
    if(!n||n>sizeof dir-16)return 2;
#else
    strcpy(dir,"/tmp/");   /* host tests on Linux: /dev is not served to the guest */
#endif
    strcat(dir,"nvg-shm");
    int saved=errno;if(mkdir(dir,0700)&&errno!=EEXIST){int e=errno;errno=saved;return map_error(e);}errno=saved;
    return snprintf(out,cap,"%s/%s",dir,name)<(int)cap?0:36;
}
int nvg_guest_shm_open(const char *name,int oflag,unsigned mode){
    char path[1400];int rc=shm_path(name,path,sizeof path);
    if(rc)return fail(rc);
    return nvg_guest_open(path,oflag|0x80000|0x20000,mode);
}
int nvg_guest_shm_unlink(const char *name){
    char path[1400];int rc=shm_path(name,path,sizeof path);
    if(rc)return fail(rc);
    int saved=errno;
    if(unlink(path)){int e=errno;errno=saved;return fail(map_error(e));}
    errno=saved;return 0;
}
/* Takes a reference on an eventfd descriptor's counter: 0, EBADF, or 1 for another kind. */
static int event_token(int fd,nvg_vfd *out){
    nvg_lock_timed(&lock,&lock_wait);int rc;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=EVENT)rc=1;
    else if(!(rc=efd_ref(table[fd].token)))*out=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_guest_uvm_token(int fd,uint32_t *out){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=UVM)rc=25;
    else *out=(uint32_t)table[fd].token;
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Stage 145 (zero-copy): a control descriptor that names an IOSurface plane for vkAllocateMemory's OPAQUE_FD import
 * (vfd.c import_surface). Close-on-exec; the ICD owns it after a successful import, the caller closes it otherwise. */
int nvg_guest_surface_token(uint32_t surface,uint32_t plane,uint64_t size){
    nvg_lock_timed(&lock,&lock_wait);
    int i=slot(3),rc=0;nvg_vfd token=0;
    if(i<0)rc=24;
    else if(!(rc=nvg_vfd_open("/dev/nvidiactl",2|0x80000,&token))){
        rc=nvg_vfd_surface_token(token,surface,plane,size);
        if(rc)(void)nvg_vfd_close(token);
        else table[i]=(struct entry){CONTROL,-1,1,token,0,0,2};
    }
    nvg_lock_release(&lock,&lock_wait);
    int result=rc?fail(rc):i;
    nvg_io_log("surface_token",NULL,0,result,*nvg_errno_location(),(unsigned long)surface);
    return result;
}
int nvg_guest_surface_dirty(uint32_t surface,uint32_t plane,uint32_t block,uint32_t *status){
    int rc=nvg_vfd_surface_dirty(surface,plane,block,status);
    return rc?fail(rc):0;
}
int nvg_guest_surface_refresh(uint32_t surface,uint32_t plane,uint64_t size,uint32_t *status,uint32_t *block){
    int rc=nvg_vfd_surface_refresh(surface,plane,size,status,block);
    return rc?fail(rc):0;
}
int nvg_guest_dup(int fd,int minimum,int cloexec){
    if(minimum<0||minimum>=LIMIT||(cloexec!=0&&cloexec!=1))return fail(22);
    nvg_lock_timed(&lock,&lock_wait);
    int i=-1,rc=0;
    if(!live(fd))rc=9;
    else if((i=slot(minimum))<0)rc=24;
    else{
        struct entry e=table[fd];e.cloexec=cloexec;e.claimed=0;
        if(virtual_kind(e.kind))rc=virtual_dup(e.kind,e.token,&e.token);
        else{e.host=duplicate_native(e.host);if(e.host<0)rc=*nvg_errno_location();}
        if(!rc){table[i]=e;sx_ref(e.sx);}
    }
    nvg_lock_release(&lock,&lock_wait);return rc?fail(rc):i;
}
int nvg_guest_getfd(int fd){
    nvg_lock_timed(&lock,&lock_wait);int v=live(fd)?table[fd].cloexec:-1;
    nvg_lock_release(&lock,&lock_wait);return v<0?fail(9):v;
}
int nvg_guest_setfd(int fd,int flags){
    if(flags&~1)return fail(22);
    nvg_lock_timed(&lock,&lock_wait);int ok=live(fd);
    if(ok)table[fd].cloexec=flags;
    nvg_lock_release(&lock,&lock_wait);return ok?0:fail(9);
}
/* NVG_FD_TRACE=1 (diagnostics of resource release): every guest pipe made and every guest pipe end closed, with the
 * guest caller's return address (module and offset are resolved offline from the NVG_INPROC "mapped" lines). */
static int fd_trace_on(void){static int on=-1;if(on<0){const char *e=getenv("NVG_FD_TRACE");on=e&&e[0]=='1'&&!e[1];}return on;}
static void fd_trace(const char *op,int a,int b,const void *caller){
    int saved=errno;fprintf(stderr,"NVG_FD op=%s fd=%d fd2=%d caller=%p\n",op,a,b,caller);fflush(stderr);errno=saved;
}
int nvg_guest_close(int fd){
    if(fd_trace_on()){
        nvg_lock_timed(&lock,&lock_wait);int h=live(fd)&&table[fd].kind==HOST?table[fd].host:-1;nvg_lock_release(&lock,&lock_wait);
        struct stat st;int saved=errno;
        if(h>=0&&!fstat(h,&st)&&S_ISFIFO(st.st_mode))fd_trace("close_pipe",fd,-1,__builtin_return_address(0));
        errno=saved;
    }
    nvg_lock_timed(&lock,&lock_wait);
    if(!live(fd)){nvg_lock_release(&lock,&lock_wait);return fail(9);}
    if(table[fd].claimed){nvg_lock_release(&lock,&lock_wait);return fail(16);}
    struct entry e=table[fd];int rc=0;
    if(virtual_kind(e.kind))rc=virtual_close(e.kind,e.token);
    else{release_records(e.host);close_native(e.host);sx_unref(e.sx);}
    if(!rc){table[fd]=(struct entry){0};generations[fd]++;}
    nvg_lock_release(&lock,&lock_wait);return rc?fail(rc):0;
}
/* Only on the terminal path of the isolated worker. Close device
 * descriptors first, then controls; try explicit owned root free before
 * final close. No ordinary host descriptor is touched. */
int nvg_guest_worker_close_rm(void){
#ifdef __APPLE__
    /* Unlike fork, terminal cleanup needs current quiescence rather than
     * never-threaded history. Only permit one live Mach thread; do not
     * suspend other threads or infer quiescence from import traces. */
    thread_act_array_t threads=NULL;mach_msg_type_number_t count=0;
    kern_return_t kr=task_threads(mach_task_self(),&threads,&count);
    if(kr==KERN_SUCCESS){
        for(mach_msg_type_number_t i=0;i<count;i++)mach_port_deallocate(mach_task_self(),threads[i]);
        if(threads)vm_deallocate(mach_task_self(),(vm_address_t)threads,(vm_size_t)count*sizeof(*threads));
    }
    if(kr!=KERN_SUCCESS||!pthread_main_np()||count!=1){
        fprintf(stderr,"NVG_RM_CLEANUP_REFUSED main=%d threaded_history=%d live_threads=%u mach_status=0x%x\n",
            pthread_main_np(),pthread_is_threaded_np(),(unsigned)count,(unsigned)kr);
        return 16;
    }
#endif
    nvg_lock_timed(&lock,&lock_wait);
    int rc=0;
    /* UVM first: its VA spaces and channels sit on the RM clients below. */
    for(int i=0;i<LIMIT;i++)if(table[i].kind==UVM){
        if(table[i].claimed){if(!rc)rc=16;continue;}
        int err=nvg_uvm_close((uint32_t)table[i].token);
        if(err){if(!rc)rc=err;}
        else{table[i]=(struct entry){0};generations[i]++;}
    }
    for(int kind=DEVICE;kind>=CONTROL;kind--){
        for(int i=0;i<LIMIT;i++)if(table[i].kind==kind){
            struct entry *e=&table[i];
            if(e->claimed){if(!rc)rc=16;continue;}
            if(kind==CONTROL){
                int err=nvg_vfd_worker_free_root(e->token);
                if(err&&!rc)rc=err;
            }
            int err=nvg_vfd_close(e->token);
            if(err){if(!rc)rc=err;}
            else{*e=(struct entry){0};generations[i]++;}
        }
    }
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Pin ordinary open-file descriptions using a private native duplicate.
 * No registry lock held during a potentially blocking read/write. */
int nvg_guest_pin_native(int fd){
    nvg_lock_timed(&lock,&lock_wait);int v;
    if(!live(fd))v=fail(9);
    else if(table[fd].kind!=HOST)v=fail(95);
    else v=duplicate_native(table[fd].host);
    nvg_lock_release(&lock,&lock_wait);return v;
}
/* poll/select only: the native descriptor whose readiness is this guest
 * descriptor's readiness. HOST: its own duplicate. EVENT: the counter's
 * readiness end; *write_full tells the caller to drop POLLOUT (counter at
 * UINT64_MAX-1). Every other kind: EOPNOTSUPP, as nvg_guest_pin_native. */
int nvg_guest_pin_ready(int fd,int *write_full){
    *write_full=0;
    nvg_lock_timed(&lock,&lock_wait);int v;
    if(!live(fd))v=fail(9);
    else if(table[fd].kind==EVENT)v=efd_ready_fd(table[fd].token,write_full);
    else if(table[fd].kind!=HOST)v=fail(95);
    else v=duplicate_native(table[fd].host);
    nvg_lock_release(&lock,&lock_wait);return v;
}
_Static_assert(NVG_SPAWN_FD_LIMIT==LIMIT,"spawn descriptor bound");
int nvg_guest_spawn_snapshot(struct nvg_spawn_fd *out,int highest){
    if(!out||highest<0||highest>=LIMIT)return 22;
    for(int i=0;i<LIMIT;i++)out[i]=(struct nvg_spawn_fd){-1,0,0};
    nvg_lock_timed(&lock,&lock_wait);
    int rc=0;
    for(int i=0;i<LIMIT;i++)if(live(i)&&i>highest)highest=i;
    for(int i=0;!rc&&i<LIMIT;i++)if(live(i)){
        const struct entry *e=&table[i];
        out[i].cloexec=e->cloexec;
        if(virtual_kind(e->kind)){
            out[i].virtual_fd=1;
            if(!e->cloexec)rc=95; /* Never inherit a GPU connection. */
        }else{
            int saved=errno,n=fcntl(e->host,F_DUPFD_CLOEXEC,highest+1),error=errno;errno=saved;
            if(n<0)rc=map_error(error);else out[i].native=n;
        }
    }
    nvg_lock_release(&lock,&lock_wait);
    if(rc)for(int i=0;i<LIMIT;i++)if(out[i].native>=0){close_native(out[i].native);out[i].native=-1;}
    return rc;
}
/* isatty returns 0 on failure, unlike other fd operations.
 * Hold the namespace lock for the short host query; never use the guest
 * integer as a native fd, allocate an extra fd, or access a GPU connection. */
int nvg_guest_isatty(int fd){
    int saved=errno,rc=0,result=0;
    nvg_lock_timed(&lock,&lock_wait);
    if(!live(fd))rc=9;
    else if(table[fd].kind!=HOST)rc=25;
    else{
        errno=0;
        result=isatty(table[fd].host);
        if(!result)rc=errno?map_error(errno):25;
    }
    nvg_lock_release(&lock,&lock_wait);
    errno=saved;
    if(rc)*nvg_errno_location()=rc;
    return result?1:0;
}
ssize_t nvg_guest_read(int fd,void *buf,size_t n){
    nvg_vfd t;int k=event_token(fd,&t);
    if(k==9)return fail(9);
    if(!k){ssize_t v=efd_read(t,buf,n);int e=*nvg_errno_location();(void)efd_unref(t);*nvg_errno_location()=e;return v;}
    if(seq_io&&seqpacket_fd(fd))return seq_io(fd,buf,n,0);
    int native=nvg_guest_pin_native(fd);if(native<0)return -1;
    int old=errno;ssize_t v=read(native,buf,n);int e=errno;errno=old;
    close_native(native);return v<0?fail(map_error(e)):v;
}
ssize_t nvg_guest_write(int fd,const void *buf,size_t n){
    nvg_vfd t;int k=event_token(fd,&t);
    if(k==9)return fail(9);
    if(!k){ssize_t v=efd_write(t,buf,n);int e=*nvg_errno_location();(void)efd_unref(t);*nvg_errno_location()=e;return v;}
    if(seq_io&&seqpacket_fd(fd))return seq_io(fd,(void*)buf,n,1);
    int native=nvg_guest_pin_native(fd);if(native<0)return -1;
    int old=errno;ssize_t v=write(native,buf,n);int e=errno;errno=old;
    close_native(native);return v<0?fail(map_error(e)):v;
}
int nvg_guest_caps(int fd,uint64_t *out){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_caps(token,out);
    return rc?fail(rc):0;
}
int nvg_guest_empty(void){
    nvg_lock_timed(&lock,&lock_wait);int empty=1;
    for(int i=0;i<LIMIT;i++)if(table[i].kind){empty=0;break;}
    nvg_lock_release(&lock,&lock_wait);return empty;
}

/* Linux x86-64 flag values. Always make native descriptors CLOEXEC.
 * No O_PATH, O_DIRECT, O_TMPFILE, or device passthrough. */
static int translate_open(int flags,int *native){
    const int supported=3|0x40|0x80|0x200|0x400|0x800|0x8000|0x10000|0x20000|0x80000;
    if((flags&~supported)||(flags&3)==3)return fail(22);
    int f=O_CLOEXEC;
    switch(flags&3){case 0:f|=O_RDONLY;break;case 1:f|=O_WRONLY;break;case 2:f|=O_RDWR;break;}
    if(flags&0x40)f|=O_CREAT;
    if(flags&0x80)f|=O_EXCL;
    if(flags&0x400)f|=O_APPEND;
    if(flags&0x800)f|=O_NONBLOCK;
    if(flags&0x10000)f|=O_DIRECTORY;
    if(flags&0x20000)f|=O_NOFOLLOW;
    *native=f;return 0;
}
/* Native regular files/directories only. Precheck and verify after opening.
 * This is not a filesystem sandbox: pathname races are not prevented.
 * O_TRUNC is applied after descriptor type verification. */
/* /proc/self/maps for the guest (libcuda reads it to find holes for its VA ranges): a snapshot,
 * taken at open, of this process's real address space from mach_vm_region, one line per VM region
 * in the Linux format "lo-hi perms offset 00:00 0". Nothing is invented: no path, device or inode
 * is claimed, and a region the kernel reports is listed as it is. Read-only opens only. */
static int open_proc_maps(int flags){
#ifdef __APPLE__
    if(flags&~(0x8000|0x80000|0x20000))return fail((flags&3)?13:22);
    char dir[PATH_MAX];size_t n=confstr(_CS_DARWIN_USER_TEMP_DIR,dir,sizeof dir);
    if(!n||n>=sizeof dir-24)return fail(2);
    char path[PATH_MAX];snprintf(path,sizeof path,"%snvg-maps.XXXXXX",dir);
    int saved=errno,fd=mkstemp(path),e=errno;
    if(fd<0){errno=saved;return fail(map_error(e));}
    unlink(path);fcntl(fd,F_SETFD,FD_CLOEXEC);
    int w=dup(fd);FILE *f=w<0?NULL:fdopen(w,"w");
    if(!f){if(w>=0)close_native(w);close_native(fd);errno=saved;return fail(12);}
    mach_vm_address_t at=0;int bad=0;
    for(;;){
        mach_vm_size_t size=0;vm_region_basic_info_data_64_t info;
        mach_msg_type_number_t count=VM_REGION_BASIC_INFO_COUNT_64;mach_port_t object=MACH_PORT_NULL;
        kern_return_t kr=mach_vm_region(mach_task_self(),&at,&size,VM_REGION_BASIC_INFO_64,(vm_region_info_t)&info,&count,&object);
        if(kr==KERN_INVALID_ADDRESS)break;
        if(kr!=KERN_SUCCESS){bad=1;break;}
        if(object!=MACH_PORT_NULL)mach_port_deallocate(mach_task_self(),object);
        if(getenv("NVG_VM_TRACE")&&at<0x100000000ull&&at+size>0x5000000ull)
            fprintf(stderr,"NVG_VM_TRACE maps low region 0x%llx-0x%llx prot=%d\n",(unsigned long long)at,(unsigned long long)(at+size),info.protection);
        if(fprintf(f,"%llx-%llx %c%c%c%c %08llx 00:00 0\n",(unsigned long long)at,(unsigned long long)(at+size),
                   info.protection&VM_PROT_READ?'r':'-',info.protection&VM_PROT_WRITE?'w':'-',
                   info.protection&VM_PROT_EXECUTE?'x':'-',info.shared?'s':'p',(unsigned long long)info.offset)<0){bad=1;break;}
        if(at+size<at)break;
        at+=size;
    }
    if(fclose(f)||bad||lseek(fd,0,SEEK_SET)){close_native(fd);errno=saved;return fail(5);}
    errno=saved;
    int out=nvg_guest_import(fd,!!(flags&0x80000));
    close_native(fd);return out;
#else
    /* the Linux host-test build: the kernel's own file, under the same flag checks */
    if(flags&~(0x8000|0x80000|0x20000))return fail((flags&3)?13:22);
    int saved=errno,fd=open("/proc/self/maps",O_RDONLY|O_CLOEXEC),e=errno;
    if(fd<0){errno=saved;return fail(map_error(e));}
    errno=saved;int out=nvg_guest_import(fd,!!(flags&0x80000));
    close_native(fd);return out;
#endif
}
/* /proc/meminfo for the guest: the driver open64()s and read()s it (see stdio_bridge.c). Read-only opens only. */
#ifdef __APPLE__
#include "nvg_meminfo.h"
static int open_proc_meminfo(int flags){
    if(flags&~(0x8000|0x80000|0x20000))return fail((flags&3)?13:22);
    char text[512];int w=nvg_meminfo_text(text,sizeof text);
    if(w<0)return fail(5);
    char dir[PATH_MAX];size_t n=confstr(_CS_DARWIN_USER_TEMP_DIR,dir,sizeof dir);
    if(!n||n>=sizeof dir-24)return fail(2);
    char path[PATH_MAX];snprintf(path,sizeof path,"%snvg-mem.XXXXXX",dir);
    int saved=errno,fd=mkstemp(path),e=errno;
    if(fd<0){errno=saved;return fail(map_error(e));}
    unlink(path);fcntl(fd,F_SETFD,FD_CLOEXEC);
    if(write(fd,text,(size_t)w)!=w||lseek(fd,0,SEEK_SET)){close_native(fd);errno=saved;return fail(5);}
    errno=saved;
    int out=nvg_guest_import(fd,!!(flags&0x80000));
    close_native(fd);return out;
}
#endif
static int openat_impl(int dir,const char *path,int flags,unsigned mode){
    if(!path)return fail(14);
    if(!*path)return fail(2);
    char mapped[2048];
    if((flags&3)==0&&!(flags&(0x40|0x200)))path=nvg_guest_data_path(path,mapped,sizeof mapped);
    if(!strcmp(path,"/dev/nvidiactl")||!strcmp(path,"/dev/nvidia0"))return nvg_guest_open_control(path,flags);
    if(!strcmp(path,"/dev/nvidia-uvm"))return nvg_guest_open_uvm(flags);
    if((!strcmp(path,"/dev/urandom")||!strcmp(path,"/dev/random"))&&(flags&3)==0){
        /* the kernel's random bytes, read-only: the host's own device */
        int saved=errno,fd=open(path,O_RDONLY|O_CLOEXEC);
        if(fd<0){int e=errno;errno=saved;return fail(map_error(e));}
        errno=saved;
        int out=import_native(fd,!!(flags&0x80000),2);
        close_native(fd);
        return out;
    }
    if(!strncmp(path,"/dev/",5)||!strcmp(path,"/dev"))return fail(19);
    if(!strcmp(path,"/proc/self/maps"))return open_proc_maps(flags);
#ifdef __APPLE__
    if(!strcmp(path,"/proc/meminfo"))return open_proc_meminfo(flags);
#endif
    int nf;if(translate_open(flags,&nf))return -1;
    if((flags&0x200)&&(flags&3)==0)return fail(22);
    int saved=errno,base=AT_FDCWD,owned=-1;
    if(path[0]!='/'&&dir!=-100){
        owned=nvg_guest_pin_native(dir);if(owned<0)return -1;
        base=owned;
    }
    struct stat st;
    int rc=fstatat(base,path,&st,(flags&0x20000)?AT_SYMLINK_NOFOLLOW:0),e=errno;
    if(!rc&&!S_ISREG(st.st_mode)&&!S_ISDIR(st.st_mode)){
        if(owned>=0)close_native(owned);
        errno=saved;return fail(S_ISLNK(st.st_mode)?40:95);
    }
    if(rc&&(e!=ENOENT||!(flags&0x40))){
        if(owned>=0)close_native(owned);
        errno=saved;return fail(map_error(e));
    }
    int fd=openat(base,path,nf|O_NONBLOCK,(mode_t)(mode&07777u));e=errno;
    if(owned>=0)close_native(owned);
    errno=saved;
    if(fd<0)return fail(map_error(e));
    rc=fstat(fd,&st);e=errno;errno=saved;
    if(rc||(!S_ISREG(st.st_mode)&&!S_ISDIR(st.st_mode))){
        close_native(fd);return fail(rc?map_error(e):95);
    }
    if(!(flags&0x800)){
        int current=fcntl(fd,F_GETFL);
        rc=current<0?-1:fcntl(fd,F_SETFL,current&~O_NONBLOCK);
        e=errno;errno=saved;
        if(rc<0){close_native(fd);return fail(map_error(e));}
    }
    if(flags&0x200){
        rc=ftruncate(fd,0);e=errno;errno=saved;
        if(rc){close_native(fd);return fail(map_error(e));}
    }
    int out=nvg_guest_import(fd,!!(flags&0x80000));
    close_native(fd);return out;
}
int nvg_guest_openat(int dir,const char *path,int flags,unsigned mode){
    int rc=openat_impl(dir,path,flags,mode);
    nvg_io_log("openat",path,512,rc,*nvg_errno_location(),(unsigned long)(unsigned)flags);return rc;
}
int nvg_guest_open(const char *path,int flags,unsigned mode){return nvg_guest_openat(-100,path,flags,mode);}
int nvg_guest_dup2(int fd,int dest){
    if(dest<0||dest>=LIMIT)return fail(9);
    nvg_lock_timed(&lock,&lock_wait);
    int rc=0;
    if(!live(fd))rc=9;
    else if(fd!=dest&&table[dest].claimed)rc=16;
    else if(fd!=dest){
        struct entry e=table[fd];e.cloexec=0;e.claimed=0;
        /* Prepare alias before changing destination. */
        if(virtual_kind(e.kind))rc=virtual_dup(e.kind,e.token,&e.token);
        else{e.host=duplicate_native(e.host);if(e.host<0)rc=*nvg_errno_location();}
        if(!rc){
            struct entry old=table[dest];
            if(virtual_kind(old.kind))rc=virtual_close(old.kind,old.token);
            else if(old.kind==HOST){release_records(old.host);close_native(old.host);sx_unref(old.sx);}
            if(!rc){table[dest]=e;generations[dest]++;sx_ref(e.sx);}
            else if(virtual_kind(e.kind))(void)virtual_close(e.kind,e.token);
            else close_native(e.host);
        }
    }
    nvg_lock_release(&lock,&lock_wait);return rc?fail(rc):dest;
}
int nvg_guest_pipe2(int out[2],int flags){
    if(!out)return fail(14);
    if(flags&~(0x800|0x80000))return fail(22);
    int saved=errno,p[2],rc=pipe(p),e=errno;errno=saved;
    if(rc)return fail(map_error(e));
    if(flags&0x800){
        for(int i=0;i<2;i++){
            int f=fcntl(p[i],F_GETFL);
            if(f<0||fcntl(p[i],F_SETFL,f|O_NONBLOCK)<0){
                e=errno;close_native(p[0]);close_native(p[1]);errno=saved;return fail(map_error(e));
            }
        }
    }
    errno=saved;
    int a=nvg_guest_import(p[0],!!(flags&0x80000)),b=-1;
    if(a>=0)b=nvg_guest_import(p[1],!!(flags&0x80000));
    int ge=*nvg_errno_location();
    close_native(p[0]);close_native(p[1]);
    if(a<0||b<0){if(a>=0)nvg_guest_close(a);return fail(ge);}
    out[0]=a;out[1]=b;
    if(fd_trace_on())fd_trace("pipe2",a,b,__builtin_return_address(0));
    return 0;
}
int64_t nvg_guest_lseek(int fd,int64_t offset,int whence){
    if(whence<0||whence>2)return fail(22);
    int n=nvg_guest_pin_native(fd);if(n<0)return -1;
    int old=errno;off_t v=lseek(n,(off_t)offset,whence),e=errno;errno=old;
    close_native(n);return v<0?fail((int)map_error((int)e)):(int64_t)v;
}
int nvg_guest_ftruncate(int fd,int64_t length){
    if(length<0)return fail(22);
    int n=nvg_guest_pin_native(fd);if(n<0)return -1;
    int old=errno,rc=ftruncate(n,(off_t)length),e=errno;errno=old;
    close_native(n);return rc?fail(map_error(e)):0;
}
/* Real reservation on regular guest files. Darwin subset: empty files,
 * offset zero, allocation before extending EOF. Never simulate allocation
 * with ftruncate alone. Caller must serialize changes to the file. */
static int reserve_file(int fd,int64_t offset,int64_t length){
    if(offset<0||length<=0||offset>INT64_MAX-length)return 22;
    int saved_guest=*nvg_errno_location();
    int n=nvg_guest_pin_native(fd);
    if(n<0){int ge=*nvg_errno_location();*nvg_errno_location()=saved_guest;return ge;}
    int saved=errno,rc=0;
    struct stat st;
    if(fstat(n,&st))rc=map_error(errno);
    else if(!S_ISREG(st.st_mode))rc=95;
    else{
#ifdef __APPLE__
        if(offset||st.st_size)rc=95;
        else{
            fstore_t store={.fst_flags=F_ALLOCATEALL,.fst_posmode=F_PEOFPOSMODE,.fst_offset=0,.fst_length=(off_t)length,.fst_bytesalloc=0};
            if(fcntl(n,F_PREALLOCATE,&store)<0)rc=map_error(errno);
            else if(store.fst_bytesalloc<length)rc=28;
            else if(ftruncate(n,(off_t)length))rc=map_error(errno);
        }
#else
        int e=posix_fallocate(n,(off_t)offset,(off_t)length);rc=e?map_error(e):0;
#endif
    }
    close_native(n);errno=saved;*nvg_errno_location()=saved_guest;return rc;
}
int nvg_worker_fallocate64(int fd,int mode,int64_t offset,int64_t length){
    if(mode)return fail(95);
    int rc=reserve_file(fd,offset,length);return rc?fail(rc):0;
}
int nvg_worker_posix_fallocate(int fd,int64_t offset,int64_t length){return reserve_file(fd,offset,length);}
/* Linux record locks (F_GETLK 5, F_SETLK 6, F_SETLKW 7), for SQLite inside libnvoptix's disk cache. They are the
 * guest process's POSIX locks, kept as nvg_worker_lockf keeps its own: on the one independent descriptor this process
 * holds per locked file (record_locks), with open-file-description locks, because every host call of this runtime
 * works on a duplicate that it closes and a native POSIX lock would die with the first of those. Any guest close of
 * the file releases them, as POSIX says. Linux's own OFD commands (36..38) are another owner model: refused. */
struct linux_flock {int16_t type,whence;int32_t pad;int64_t start,len;int32_t pid,pad2;};
_Static_assert(sizeof(struct linux_flock)==32&&offsetof(struct linux_flock,start)==8&&offsetof(struct linux_flock,pid)==24,"Linux struct flock");
int nvg_guest_lock(int fd,int cmd,void *arg){
    if(cmd<5||cmd>7)return fail(95);
#if defined(F_OFD_SETLK) && defined(F_OFD_GETLK)
    struct linux_flock *g=arg;
    if(!g)return fail(14);
    if(g->type<0||g->type>2||g->whence<0||g->whence>2)return fail(22);
    int saved=errno,rc=0;uint64_t generation=0;
    for(int first=1;;first=0){
        int conflict=0;
        nvg_lock_timed(&lock,&lock_wait);
        if(!live(fd)||(!first&&generation!=generations[fd]))rc=9;
        else if(table[fd].kind!=HOST)rc=95;
        else{
            int host=table[fd].host;struct stat st;generation=generations[fd];
            if(fstat(host,&st)<0)rc=map_error(errno);
            else if(!S_ISREG(st.st_mode))rc=95;
            else{
                int64_t start=g->start;
                if(g->whence==1){off_t pos=lseek(host,0,SEEK_CUR);if(pos<0)rc=map_error(errno);else if(start>INT64_MAX-(int64_t)pos)rc=75;else start+=(int64_t)pos;}
                else if(g->whence==2){if(start>INT64_MAX-(int64_t)st.st_size)rc=75;else start+=(int64_t)st.st_size;}
                if(!rc&&start<0)rc=22;
                struct record_lock *r=rc?NULL:find_record(&st);
                int created=0;
                if(!rc&&!r&&g->type!=2){
                    for(int i=0;i<LIMIT;i++)if(!record_locks[i].used){r=&record_locks[i];break;}
                    if(!r)rc=24;
                    else{
                        int n=independent_lock_fd(host,&st);
                        if(n<0){rc=map_error(errno);r=NULL;}
                        else{*r=(struct record_lock){1,n,st.st_dev,st.st_ino};created=1;}
                    }
                }
                if(!rc&&(r||cmd==5)){
                    struct flock fl={.l_type=g->type==0?F_RDLCK:g->type==1?F_WRLCK:F_UNLCK,.l_whence=SEEK_SET,.l_start=(off_t)start,.l_len=(off_t)g->len,.l_pid=0};
                    if(fcntl(r?r->fd:host,cmd==5?F_OFD_GETLK:F_OFD_SETLK,&fl)<0){
                        int e=errno;conflict=(e==EAGAIN||e==EACCES);rc=conflict?11:e==EDEADLK?35:e==ENOLCK?37:map_error(e);
                    }else if(cmd==5){
                        g->type=fl.l_type==F_RDLCK?0:fl.l_type==F_WRLCK?1:2;
                        if(fl.l_type!=F_UNLCK){g->whence=0;g->start=(int64_t)fl.l_start;g->len=(int64_t)fl.l_len;g->pid=(int32_t)fl.l_pid;}
                    }
                }
                /* a get that only probed, or a set that failed, leaves no descriptor of ours behind */
                if(created&&(rc||cmd==5)){close_native(r->fd);memset(r,0,sizeof(*r));}
            }
        }
        nvg_lock_release(&lock,&lock_wait);
        if(cmd!=7||!conflict)break;
        struct timespec pause={0,10000000};
        if(nanosleep(&pause,NULL)<0){rc=map_error(errno);break;}
        rc=0;
    }
    errno=saved;return rc?fail(rc):0;
#else
    (void)fd;(void)arg;return fail(95);
#endif
}
int nvg_guest_fcntl(int fd,int cmd,int arg){
    switch(cmd){
        case 0:return nvg_guest_dup(fd,arg,0);
        case 1:return nvg_guest_getfd(fd);
        case 2:return nvg_guest_setfd(fd,arg);
        case 1030:return nvg_guest_dup(fd,arg,1);
        case 3:case 4:break;
        default:return fail(95);
    }
    nvg_lock_timed(&lock,&lock_wait);
    if(!live(fd)){nvg_lock_release(&lock,&lock_wait);return fail(9);}
    if(table[fd].kind==EVENT){
        nvg_vfd t=table[fd].token;nvg_lock_release(&lock,&lock_wait);
        if(cmd==4&&(arg&~(3|0x400|0x800|0x8000)))return fail(95);
        int v=efd_flags(t,cmd==4,!!(arg&0x800));
        if(v<0)return fail(-v);
        return cmd==4?0:v;
    }
    if(virtual_kind(table[fd].kind)){
        /* As Linux setfl: the access mode and creation flags are ignored, O_APPEND and O_NONBLOCK change; O_ASYNC,
         * O_DIRECT and O_NOATIME would need support these files do not have. NVIDIA's NVML opens /dev/nvidiaN with
         * O_NONBLOCK and clears it before it uses the file. */
        if(cmd==4&&(arg&(0x2000|0x4000|0x40000))){nvg_lock_release(&lock,&lock_wait);return fail(95);}
        if(cmd==4)table[fd].fl=(table[fd].fl&3)|(arg&0xc00);
        int v=table[fd].fl;nvg_lock_release(&lock,&lock_wait);
        return cmd==3?v|0x8000:0;
    }
    int n=duplicate_native(table[fd].host);nvg_lock_release(&lock,&lock_wait);
    if(n<0)return -1;
    int saved=errno,v=fcntl(n,F_GETFL),e=errno;errno=saved;
    if(v<0){close_native(n);return fail(map_error(e));}
    if(cmd==4){
        if(arg&~(3|0x400|0x800|0x8000)){close_native(n);return fail(95);}
        v&=~(O_APPEND|O_NONBLOCK);
        if(arg&0x400)v|=O_APPEND;
        if(arg&0x800)v|=O_NONBLOCK;
        int rc=fcntl(n,F_SETFL,v);e=errno;errno=saved;close_native(n);
        return rc<0?fail(map_error(e)):0;
    }
    close_native(n);
    int out=v&O_ACCMODE;
    if(v&O_APPEND)out|=0x400;
    if(v&O_NONBLOCK)out|=0x800;
    return out|0x8000;
}

/* FILE/DIR adapters exclusively claim the guest slot. The returned host pin
 * is independent and must be closed by the consumer. No guest code calls
 * these helpers directly. The claim prevents close/dup2 reuse of the slot. */
int nvg_guest_claim_native(int fd){
    nvg_lock_timed(&lock,&lock_wait);int v;
    if(!live(fd))v=fail(9);
    else if(table[fd].kind!=HOST)v=fail(95);
    else if(table[fd].claimed)v=fail(16);
    else{v=duplicate_native(table[fd].host);if(v>=0)table[fd].claimed=1;}
    nvg_lock_release(&lock,&lock_wait);return v;
}
int nvg_guest_release_claim(int fd,int consume){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;
    if(!live(fd)||table[fd].kind!=HOST||!table[fd].claimed)rc=9;
    else if(consume){release_records(table[fd].host);close_native(table[fd].host);sx_unref(table[fd].sx);table[fd]=(struct entry){0};generations[fd]++;}
    else table[fd].claimed=0;
    nvg_lock_release(&lock,&lock_wait);return rc?fail(rc):0;
}

/* Trusted host setup only. Never an ELF import; no special-device import. */
int nvg_guest_install_stdio_fd(int dest,int host){
    if(dest<0||dest>2)return fail(22);
    int owned=duplicate_native(host);if(owned<0)return -1;
    struct stat st;int old=errno,rc=fstat(owned,&st),e=errno;errno=old;
    if(rc||(!S_ISREG(st.st_mode)&&!S_ISFIFO(st.st_mode))){
        close_native(owned);return fail(rc?map_error(e):95);
    }
    nvg_lock_timed(&lock,&lock_wait);
    if(live(dest))rc=16;
    else{table[dest]=(struct entry){HOST,owned,0,0,0,0,0};rc=0;}
    nvg_lock_release(&lock,&lock_wait);
    if(rc){close_native(owned);return fail(rc);}return 0;
}
struct nvg_write_iov {void *base;size_t length;};
_Static_assert(sizeof(struct nvg_write_iov)==16,"Linux x86-64 iovec");
ssize_t nvg_guest_writev(int fd,const struct nvg_write_iov *iov,int count){
    if(count<0||count>1024)return fail(22);
    if(count&&!iov)return fail(14);
    struct iovec native[1024];size_t total=0;
    for(int i=0;i<count;i++){
        if(iov[i].length>(size_t)SSIZE_MAX-total)return fail(22);
        native[i].iov_base=iov[i].base;native[i].iov_len=iov[i].length;total+=iov[i].length;
    }
    int pin=nvg_guest_pin_native(fd);if(pin<0)return -1;
    int old=errno;ssize_t rc=writev(pin,native,count);int e=errno;errno=old;
    close_native(pin);return rc<0?fail(map_error(e)):rc;
}

/* Pointer belongs to the trusted in-process guest, not an untrusted IPC
 * buffer. No nested pointers or kernel passthrough. On error leave unchanged. */
int nvg_guest_version(int fd,struct nvg_rm_version *arg){
    nvg_lock_timed(&lock,&lock_wait);
    int rc;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else if(!arg)rc=14;
    else{
        struct nvg_rm_version request=*arg,response={0};
        nvg_io_log("version_request",request.version,sizeof(request.version),0,0,request.cmd);
        if(request.cmd!=NVG_VERSION_QUERY&&request.cmd!=NVG_VERSION_STRICT)rc=95;
        else if(request.cmd==NVG_VERSION_STRICT&&
                !memchr(request.version,0,sizeof(request.version)))rc=22;
        else{
            /* Always obtain the actual version on this control connection.
             * The reviewed kernel query is read-only. Never substitute the
             * userspace version for its result. */
            rc=nvg_vfd_version(table[fd].token,&response);
            if(!rc){
                if(request.cmd==NVG_VERSION_QUERY)*arg=response;
                else{
                    request.reply=response.reply;
                    if(strcmp(request.version,response.version)){
                        /* Recognized request, version mismatch. Report the
                         * actual RM version and fail with EINVAL. */
                        memset(request.version,0,sizeof(request.version));
                        memcpy(request.version,response.version,strlen(response.version)+1);
                        rc=22;
                    }
                    *arg=request;
                }
                nvg_io_log("version_response",response.version,sizeof(response.version),
                    rc?-1:0,rc,request.cmd);
            }
        }
    }
    nvg_lock_release(&lock,&lock_wait);
    return rc?fail(rc):0;
}

/* Output array is caller-owned writable guest memory. The actual service
 * exposes one GPU. Only after a valid physical reply, zero unused records. */
int nvg_guest_card(int fd,struct nvg_rm_card *arg,size_t n){
    if(!n||n>NVG_CARD_MAX)return fail(22);
    nvg_lock_timed(&lock,&lock_wait);
    int rc;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else if(!arg)rc=14;
    else{
        struct nvg_rm_card card={0};
        rc=nvg_vfd_card(table[fd].token,&card);
        if(!rc){
            memset(arg,0,n*sizeof(*arg));
            memcpy(arg,&card,sizeof(card));
        }
    }
    nvg_lock_release(&lock,&lock_wait);
    return rc?fail(rc):0;
}

/* Linux answers with the result of the file's open (nv.c: nvlfp->open_rc, ->adapter_status), which an O_NONBLOCK open of
 * /dev/nvidiaN may finish in the background. Here an fd exists only once its open has finished and succeeded, so the
 * answer is that open's: rc 0 and NV_OK. NVIDIA's NVML asks it to finish GPU_ASYNC_ATTACH_ID (its WAIT_ATTACH_ID). */
int nvg_guest_wait_open(int fd,struct nvg_wait_open *out){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL&&table[fd].kind!=DEVICE)rc=25;
    else if(!out)rc=14;
    else{out->rc=0;out->adapter_status=0;}
    nvg_lock_release(&lock,&lock_wait);return rc?fail(rc):0;
}
int nvg_guest_nvrm_index(int fd,uint32_t *out){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL&&table[fd].kind!=DEVICE)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again */
    if(!rc)rc=nvg_vfd_index(token,out);
    return rc?fail(rc):0;
}

int nvg_guest_register(int fd,const struct nvg_rm_register *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0,ctl_token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=DEVICE)rc=25;
    else if(!arg)rc=14;
    else if(!live(arg->ctl_fd))rc=9;
    else if(table[arg->ctl_fd].kind!=CONTROL)rc=22;
    else { token=table[fd].token; ctl_token=table[arg->ctl_fd].token; }
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the tokens again */
    if(!rc)rc=nvg_vfd_register(token,ctl_token);
    return rc?fail(rc):0;
}

int nvg_guest_os_event(int fd,int release,struct nvg_os_event *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=DEVICE)rc=25;
    else if(!arg)rc=14;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again */
    if(!rc)rc=nvg_vfd_os_event(token,fd,release,arg);
    return rc?fail(rc):0;
}
/* NV01_EVENT_OS_EVENT: the control names the RM client; data is the guest
 * fd of the event file, resolved here to its registry token. */
int nvg_guest_alloc_event(int fd,struct nvg_rm_alloc *arg,uint64_t data){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0,data_token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL&&table[fd].kind!=DEVICE)rc=25;   /* a device file must be registered (registry) */
    else if(!arg)rc=14;
    else if(data>INT32_MAX||!live((int)data))rc=9;
    else if(table[data].kind!=DEVICE)rc=25;
    else { token=table[fd].token; data_token=table[data].token; }
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the tokens again */
    if(!rc)rc=nvg_vfd_alloc_event(token,data_token,arg,data);
    return rc?fail(rc):0;
}
/* Snapshot the registry tokens of guest device files without holding this
 * table's lock across the wait; the registry validates them again (a file
 * closed meanwhile yields EBADF there). Returns the ready count. */
int nvg_guest_event_poll(const int *fds,const int16_t *events,int16_t *revents,size_t n,int timeout){
    nvg_vfd tokens[128];
    if(!n||n>128)return fail(22);
    nvg_lock_timed(&lock,&lock_wait);int rc=0;
    for(size_t i=0;i<n&&!rc;i++){
        if(!live(fds[i]))tokens[i]=0; /* registry reports POLLNVAL */
        else if(table[fds[i]].kind!=DEVICE)rc=95;
        else tokens[i]=table[fds[i]].token;
    }
    nvg_lock_release(&lock,&lock_wait);
    if(rc)return fail(rc);
    int count=0;
    rc=nvg_vfd_event_poll(tokens,events,revents,(unsigned)n,timeout,&count);
    return rc?fail(rc):count;
}
int nvg_guest_numa_info(int fd,struct nvg_numa_info *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=DEVICE)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again */
    if(!rc)rc=nvg_vfd_numa_info(token,arg);
    return rc?fail(rc):0;
}
int nvg_guest_context_dma39(int fd,struct nvg_context_dma39 *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_context_dma39(token,arg);
    return rc?fail(rc):0;
}
int nvg_guest_root_alloc(int fd,struct nvg_rm_alloc *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_root_alloc(token,arg);
    return rc?fail(rc):0;
}
int nvg_guest_generic_alloc(int fd,struct nvg_rm_alloc *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_generic_alloc(token,arg);
    return rc?fail(rc):0;
}
int nvg_guest_va_dup(int fd,struct nvg_dup55 *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_va_dup(token,arg);
    return rc?fail(rc):0;
}
int nvg_guest_rm_share(int fd,struct nvg_share57 *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_rm_share(token,arg);
    return rc?fail(rc):0;
}
int nvg_guest_attach_gpus_fd(int fd,const struct nvg_attach_fd *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_attach_gpus_fd(token,arg);
    return rc?fail(rc):0;
}
int nvg_guest_map_prepare(int fd,struct nvg_linux_map_mem *arg){
    if(!arg)return fail(14);
    if((arg->offset&4095u)||arg->linear||(!nvg_worker_map_profile(arg->length,arg->flags)&&
       !(arg->flags==NVG_MAP_USERMODE_CUDA_FLAGS&&arg->length==NVG_WORKER_MAP_BYTES)&&
       !(arg->flags==NVG_MAP_RUSD_CUDA_FLAGS&&arg->length==NVG_WORKER_RUSD_BYTES)&&
       !(nvg_map_cuda_fixed_flags(arg->flags)&&nvg_worker_map_profile(arg->length,0)))){
        /* unbudgeted: one line per refused mapping request, with everything the guest asked for */
        fprintf(stderr,"NVG_MAP_PREPARE_REFUSED where=profile object=0x%x length=0x%llx offset=0x%llx flags=0x%x linear=0x%llx rc=95\n",
            arg->memory,(unsigned long long)arg->length,(unsigned long long)arg->offset,arg->flags,(unsigned long long)arg->linear);
        return fail(95);
    }
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0,map_token=0;
    if(!live(fd)||!live(arg->fd))rc=9;
    else if(table[fd].kind!=CONTROL||(table[arg->fd].kind!=CONTROL&&table[arg->fd].kind!=DEVICE))rc=25;
    else if((arg->flags==1||arg->flags==NVG_MAP_RUSD_CUDA_FLAGS)&&table[arg->fd].kind!=CONTROL)rc=25;
    else { token=table[fd].token; map_token=table[arg->fd].token; }
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the tokens again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_map_prepare(token,map_token,arg);
    if(rc)fprintf(stderr,"NVG_MAP_PREPARE_REFUSED where=%s object=0x%x length=0x%llx flags=0x%x rc=%d\n",
        rc==9||rc==25?"fd":"runtime",arg->memory,(unsigned long long)arg->length,arg->flags,rc);
    return rc?fail(rc):0;
}
int nvg_guest_map_claim(int fd,size_t bytes,int prot,int flags,int64_t offset,uint64_t *out){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=DEVICE&&table[fd].kind!=CONTROL)rc=95;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again */
    if(!rc)rc=nvg_vfd_map_claim(token,bytes,prot,flags,offset,out);
    return rc?fail(rc):0;
}
int nvg_guest_map_claim_fixed(int fd,size_t bytes,int prot,uint64_t fixed,int64_t offset){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=DEVICE&&table[fd].kind!=CONTROL)rc=95;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again */
    if(!rc)rc=nvg_vfd_map_claim_fixed(token,bytes,prot,fixed,offset);
    return rc?fail(rc):0;
}
int nvg_guest_map_update(int fd,struct nvg_linux_update_map *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;else if(table[fd].kind!=CONTROL)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again */
    if(!rc)rc=nvg_vfd_map_update(token,arg);
    return rc?fail(rc):0;
}
int nvg_guest_map_unmap(int fd,struct nvg_linux_unmap_mem *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;else if(table[fd].kind!=CONTROL)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again */
    if(!rc)rc=nvg_vfd_map_unmap(token,arg);
    return rc?fail(rc):0;
}
/* 2 means not a tracked GPU range; caller may try ordinary VM registry. */
int nvg_guest_map_munmap(uint64_t address,size_t bytes){return nvg_vfd_map_munmap(address,bytes);}
int nvg_guest_alloc_register_memory(int fd,struct nvg_linux_alloc_mem *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=DEVICE)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_alloc_register_memory(token,arg);
    return rc?fail(rc):0;
}
int nvg_guest_alloc_system_memory(int fd,struct nvg_linux_alloc_mem *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0,map_token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=DEVICE)rc=25;
    else if(arg->fd>=0&&(!live(arg->fd)||(table[arg->fd].kind!=CONTROL&&table[arg->fd].kind!=DEVICE)))rc=9;
    else { token=table[fd].token; map_token=arg->fd>=0?table[arg->fd].token:0; }
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the tokens again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_alloc_system_memory(token,map_token,arg);
    return rc?fail(rc):0;
}
int nvg_guest_alloc_os_descriptor(int fd,struct nvg_linux_alloc_mem *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL&&table[fd].kind!=DEVICE)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_alloc_os_descriptor(token,arg);
    return rc?fail(rc):0;
}
int nvg_guest_heap(int fd,struct nvg_heap32 *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_heap(token,arg);
    return rc?fail(rc):0;
}
int nvg_guest_root_free(int fd,struct nvg_rm_free *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_root_free(token,arg);
    return rc?fail(rc):0;
}

int nvg_guest_gpu_info(int fd,struct nvg_rm_control *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else if(arg&&arg->cmd==NVG_EXPORT_OBJECT_FD){
        nvg_vfd token=table[fd].token,etoken=0;
        nvg_lock_release(&lock,&lock_wait);   /* PA5: read params and call vfd without holding this table */
        struct nvg_export_fd input={0};
        rc=0;
        if(arg->flags||arg->size!=sizeof(input))rc=95;
        else if(!arg->params)rc=14;
        else{
#ifdef __APPLE__
            mach_vm_size_t copied=0;
            kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),(mach_vm_address_t)arg->params,
                sizeof(input),(mach_vm_address_t)(uintptr_t)&input,&copied);
            if(kr!=KERN_SUCCESS||copied!=sizeof(input))rc=14;
#else
            memcpy(&input,(const void*)(uintptr_t)arg->params,sizeof(input));
#endif
        }
        if(!rc){
            if(input.type!=1||input.flags)rc=95;
            else{
                nvg_lock_timed(&lock,&lock_wait);
                if(!live(input.fd))rc=9;
                else if(table[input.fd].kind!=CONTROL)rc=25;
                else etoken=table[input.fd].token;
                nvg_lock_release(&lock,&lock_wait);
            }
        }
        if(!rc)rc=nvg_vfd_export_fd(token,etoken,arg,&input);
        return rc?fail(rc):0;
    }
    /* NV0000 IMPORT_OBJECT_FROM_FD: the descriptor in the parameters is a guest control fd holding an export */
    else if(arg&&arg->cmd==NVG_IMPORT_OBJECT_FD){
        nvg_vfd token=table[fd].token,etoken=0;
        nvg_lock_release(&lock,&lock_wait);   /* PA5: read params and call vfd without holding this table */
        struct nvg_import_fd input={0};
        rc=0;
        if(arg->flags||arg->size!=sizeof(input))rc=95;
        else if(!arg->params)rc=14;
        else{
#ifdef __APPLE__
            mach_vm_size_t copied=0;
            kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),(mach_vm_address_t)arg->params,
                sizeof(input),(mach_vm_address_t)(uintptr_t)&input,&copied);
            if(kr!=KERN_SUCCESS||copied!=sizeof(input))rc=14;
#else
            memcpy(&input,(const void*)(uintptr_t)arg->params,sizeof(input));
#endif
        }
        if(!rc){
            if(input.type!=1)rc=95;
            else{
                nvg_lock_timed(&lock,&lock_wait);
                if(!live(input.fd))rc=9;
                else if(table[input.fd].kind!=CONTROL)rc=25;
                else etoken=table[input.fd].token;
                nvg_lock_release(&lock,&lock_wait);
            }
        }
        if(!rc)rc=nvg_vfd_import_fd(token,etoken,arg,&input);
        return rc?fail(rc):0;
    }
    /* NV0000 GET_EXPORT_OBJECT_INFO and IMPORT_OBJECTS_FROM_FD: the first parameter is a guest control fd holding an export */
    else if(arg&&(arg->cmd==NVG_EXPORT_OBJECT_INFO||arg->cmd==NVG_IMPORT_OBJECTS_FD)){
        nvg_vfd token=table[fd].token,etoken=0;
        nvg_lock_release(&lock,&lock_wait);   /* PA5: read params and call vfd without holding this table */
        int32_t efd=-1;
        rc=0;
        if(arg->flags||arg->size<4||(arg->cmd==NVG_EXPORT_OBJECT_INFO?arg->size>NVG_EXPORT_OBJECT_INFO_MAX:arg->size!=sizeof(struct nvg_import_objects_fd)))rc=95;
        else if(!arg->params)rc=14;
        else{
#ifdef __APPLE__
            mach_vm_size_t copied=0;
            kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),(mach_vm_address_t)arg->params,
                sizeof(efd),(mach_vm_address_t)(uintptr_t)&efd,&copied);
            if(kr!=KERN_SUCCESS||copied!=sizeof(efd))rc=14;
#else
            memcpy(&efd,(const void*)(uintptr_t)arg->params,sizeof(efd));
#endif
        }
        if(!rc){
            nvg_lock_timed(&lock,&lock_wait);
            if(!live(efd))rc=9;
            else if(table[efd].kind!=CONTROL)rc=25;
            else etoken=table[efd].token;
            nvg_lock_release(&lock,&lock_wait);
        }
        if(!rc)rc=arg->cmd==NVG_EXPORT_OBJECT_INFO?nvg_vfd_export_info(token,etoken,arg):nvg_vfd_import_objects(token,etoken,arg);
        return rc?fail(rc):0;
    }
    else{   /* PA5: a plain control holds only vfd's lock, not this table's: the token is checked again by vfd */
        const nvg_vfd token=table[fd].token;
        nvg_lock_release(&lock,&lock_wait);
        rc=nvg_vfd_gpu_info(token,arg);return rc?fail(rc):0;
    }
    nvg_lock_release(&lock,&lock_wait);return rc?fail(rc):0;
}

int nvg_guest_memory_roundtrip(int fd,uint32_t memory,struct nvg_map_result *out){
    nvg_lock_timed(&lock,&lock_wait);int rc;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else rc=nvg_vfd_roundtrip(table[fd].token,memory,out);
    nvg_lock_release(&lock,&lock_wait);return rc?fail(rc):0;
}

int nvg_guest_memory_zero(int fd,uint32_t memory,struct nvg_map_result *out){
    nvg_lock_timed(&lock,&lock_wait);int rc;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else rc=nvg_vfd_zero_memory(table[fd].token,memory,out);
    nvg_lock_release(&lock,&lock_wait);return rc?fail(rc):0;
}
int nvg_guest_notifier_read(int fd,struct nvg_notifier_result *out){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_notifier_read(token,out);
    return rc?fail(rc):0;
}
int nvg_guest_userd_read(int fd,uint32_t *out){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_userd_read(token,out);
    return rc?fail(rc):0;
}
int nvg_guest_usermode_probe(int fd,struct nvg_map_result *out){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_usermode_probe(token,out);
    return rc?fail(rc):0;
}
int nvg_guest_packet_probe(int fd,struct nvg_map_result *out){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_packet_probe(token,out);
    return rc?fail(rc):0;
}
static int guest_submit(int fd,unsigned count,struct nvg_submit_result *out){
    nvg_lock_timed(&lock,&lock_wait);int rc;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else rc=nvg_vfd_submit_probe(table[fd].token,count,out);
    nvg_lock_release(&lock,&lock_wait);return rc?fail(rc):0;
}
int nvg_guest_submit_probe(int fd,struct nvg_submit_result *out){return guest_submit(fd,1,out);}
int nvg_guest_submit_series(int fd,struct nvg_submit_result *out){return guest_submit(fd,16,out);}
int nvg_guest_submit_stress(int fd,struct nvg_submit_result *out){return guest_submit(fd,256,out);}
int nvg_guest_submit_wrap(int fd,struct nvg_submit_result *out){return guest_submit(fd,1024,out);}
int nvg_guest_submit_copy(int fd,struct nvg_submit_result *out){return guest_submit(fd,2,out);}
int nvg_guest_submit_vram(int fd,struct nvg_submit_result *out){return guest_submit(fd,4,out);}
int nvg_guest_dma_map(int fd,struct nvg_dma_map *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_dma_map(token,arg);
    return rc?fail(rc):0;
}
int nvg_guest_dma_unmap(int fd,struct nvg_dma_unmap *arg){
    nvg_lock_timed(&lock,&lock_wait);int rc=0;nvg_vfd token=0;
    if(!live(fd))rc=9;
    else if(table[fd].kind!=CONTROL)rc=25;
    else token=table[fd].token;
    nvg_lock_release(&lock,&lock_wait);   /* PA5: vfd checks the token again; its RM call does not hold this table */
    if(!rc)rc=nvg_vfd_dma_unmap(token,arg);
    return rc?fail(rc):0;
}
