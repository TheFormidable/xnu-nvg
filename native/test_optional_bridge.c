/* Stage 146: ABI adapters of the optional libcuda module (linked against the whole ABI runtime). */
#define _DARWIN_C_SOURCE 1
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <pthread.h>
int *nvg_errno_location(void);
int64_t nvg___getdelim(char **,size_t *,int,FILE *);
void nvg_free(void *);
int nvg_pthread_spin_init(void *,int),nvg_pthread_spin_lock(void *),nvg_pthread_spin_trylock(void *),nvg_pthread_spin_unlock(void *),nvg_pthread_spin_destroy(void *);
int nvg_pthread_rwlockattr_init(void *),nvg_pthread_rwlockattr_setpshared(void *,int),nvg_pthread_rwlockattr_destroy(void *);
int nvg_pthread_rwlock_init(void *,const void *),nvg_pthread_rwlock_wrlock(void *),nvg_pthread_rwlock_unlock(void *),nvg_pthread_rwlock_destroy(void *);
int nvg_pthread_attr_init(void *),nvg_pthread_attr_setstack(void *,void *,size_t),nvg_pthread_create(uint64_t *,const void *,void *(*)(void *),void *),nvg_pthread_join(uint64_t,void **);
int nvg_pthread_kill(uint64_t,int);uint64_t nvg_pthread_self(void);
int nvg_guest_close(int);
int nvg_optional_eventfd(unsigned,int),nvg_optional_shm_open(const char *,int,unsigned),nvg_optional_timerfd_create(int,int);
void *nvg_optional_mremap(void *,size_t,size_t,int,...);
int nvg_msync(void *,size_t,int),nvg_optional_refusals(char *,size_t),nvg___register_atfork(void(*)(void),void(*)(void),void(*)(void),void*),nvg_atfork_registered(void);
int nvg_setenv(const char *,const char *,int),nvg_unsetenv(const char *);long nvg_lround(double);
int nvg_rename(const char *,const char *),nvg_rmdir(const char *),nvg_mkdir(const char *,unsigned),nvg_mkfifo(const char *,unsigned);
int nvg_fscanf(FILE *,const char *,...);
void *nvg_dlmopen(long,const char *,int);char *nvg_dlerror(void);
struct si{int64_t up;uint64_t loads[3],total,free,shared,buffer,tswap,fswap;uint16_t procs,pad;uint32_t pad2;uint64_t th,fh;uint32_t unit;char f[4];};
int nvg_sysinfo(struct si *);
static volatile int counter;static int spin;
static void *spinner(void *p){(void)p;for(int i=0;i<100000;i++){nvg_pthread_spin_lock(&spin);counter++;nvg_pthread_spin_unlock(&spin);}return NULL;}
static void *ret7(void *p){(void)p;return (void*)7;}
static void nop(void){}
int main(void){
    int *e=nvg_errno_location();
    char dir[]="/tmp/nvg-opt-XXXXXX";assert(mkdtemp(dir));
    char path[256];snprintf(path,sizeof path,"%s/f",dir);
    FILE *f=fopen(path,"w+");fputs("alpha\nbeta\n\nlast",f);rewind(f);
    char *line=NULL;size_t n=0;
    assert(nvg___getdelim(&line,&n,'\n',f)==6&&!strcmp(line,"alpha\n"));
    assert(nvg___getdelim(&line,&n,'\n',f)==5&&!strcmp(line,"beta\n"));
    assert(nvg___getdelim(&line,&n,'\n',f)==1&&!strcmp(line,"\n"));
    assert(nvg___getdelim(&line,&n,'\n',f)==4&&!strcmp(line,"last"));
    assert(nvg___getdelim(&line,&n,'\n',f)==-1);nvg_free(line);
    rewind(f);char w[8];assert(nvg_fscanf(f,"%7s",w)==1&&!strcmp(w,"alpha"));
    assert(nvg_fscanf(f,"%as",w)==-1&&*e==22);fclose(f);
    char p2[256];snprintf(p2,sizeof p2,"%s/g",dir);
    assert(!nvg_rename(path,p2)&&access(p2,0)==0&&nvg_rename(path,p2)==-1&&*e==2);
    snprintf(path,sizeof path,"%s/fifo",dir);assert(!nvg_mkfifo(path,0600));unlink(path);
    snprintf(path,sizeof path,"%s/d",dir);assert(!nvg_mkdir(path,0700)&&!nvg_rmdir(path)&&nvg_rmdir(path)==-1&&*e==2);
    unlink(p2);rmdir(dir);
    /* spinlocks */
    assert(!nvg_pthread_spin_init(&spin,0));assert(!nvg_pthread_spin_trylock(&spin)&&nvg_pthread_spin_trylock(&spin)==16);nvg_pthread_spin_unlock(&spin);
    pthread_t t[4];for(int i=0;i<4;i++)pthread_create(&t[i],NULL,spinner,NULL);for(int i=0;i<4;i++)pthread_join(t[i],NULL);
    assert(counter==400000&&!nvg_pthread_spin_destroy(&spin));
    /* rwlock with glibc's default private attribute */
    unsigned char attr[8]={0xff},rw[56]={0};
    assert(!nvg_pthread_rwlockattr_init(attr)&&!nvg_pthread_rwlockattr_setpshared(attr,0)&&nvg_pthread_rwlockattr_setpshared(attr,1)==95);
    assert(!nvg_pthread_rwlock_init(rw,attr)&&!nvg_pthread_rwlock_wrlock(rw)&&!nvg_pthread_rwlock_unlock(rw)&&!nvg_pthread_rwlock_destroy(rw));
    unsigned char bad[8]={1};assert(nvg_pthread_rwlock_init(rw,bad)==95);assert(!nvg_pthread_rwlockattr_destroy(attr));
    /* caller stack */
    unsigned char ta[56];size_t ss=1<<20;void *stk=mmap(NULL,ss,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANON,-1,0);
    assert(!nvg_pthread_attr_init(ta)&&nvg_pthread_attr_setstack(ta,NULL,ss)==22&&!nvg_pthread_attr_setstack(ta,stk,ss));
    uint64_t th;void *rv;assert(!nvg_pthread_create(&th,ta,ret7,NULL)&&!nvg_pthread_join(th,&rv)&&rv==(void*)7);
    assert(!nvg_pthread_kill(nvg_pthread_self(),0)&&nvg_pthread_kill(nvg_pthread_self(),10)==95);
    /* refusals: real Linux errors, counted */
    /* eventfd is real (test_guest_eventfd covers its semantics); only bad flags fail */
    int ef=nvg_optional_eventfd(0,0x80800);assert(ef>=3&&!nvg_guest_close(ef));
    assert(nvg_optional_eventfd(0,2)==-1&&*e==22);
    assert(nvg_optional_shm_open("/x",0,0)==-1&&*e==38&&nvg_optional_timerfd_create(1,0)==-1&&*e==38);
    assert(nvg_optional_mremap(stk,ss,2*ss,1)==(void*)-1&&*e==38);
    assert(!nvg_dlmopen(0,"libx.so",2)&&nvg_dlerror());
    char r[512];nvg_optional_refusals(r,sizeof r);assert(!strstr(r,"eventfd")&&strstr(r,"\"mremap\":1")&&strstr(r,"\"pthread_kill\":1"));
    /* memory / env / math */
    assert(!nvg_msync(stk,4096,4)&&nvg_msync(stk,4096,5)==-1&&*e==22&&nvg_msync(stk,4096,8)==-1);
    munmap(stk,ss);
    assert(nvg_setenv("","x",1)==-1&&*e==22&&!nvg_setenv("NVG_OPT_TEST","1",1)&&!strcmp(getenv("NVG_OPT_TEST"),"1")&&!nvg_unsetenv("NVG_OPT_TEST")&&!getenv("NVG_OPT_TEST"));
    assert(nvg_lround(2.5)==3&&nvg_lround(-2.5)==-3);
    struct si s;assert(!nvg_sysinfo(&s)&&s.total>(1ull<<30)&&s.unit==1&&s.up>0&&s.procs>0);
    /* atfork: registered handlers block every later fork */
    assert(!nvg_atfork_registered()&&!nvg___register_atfork(nop,nop,nop,NULL)&&nvg_atfork_registered());
    printf("OPTIONAL_BRIDGE PASS refusals={%s} ram=%llu MiB procs=%u\n",r,(unsigned long long)(s.total>>20),s.procs);return 0;
}
