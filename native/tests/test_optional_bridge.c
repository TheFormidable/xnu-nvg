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
/* Stage 149 (NGX core, DLSS snippet) */
#include <wchar.h>
#include <stdarg.h>
int nvg_optional_fork(void),nvg_optional_shmget(int,size_t,int),nvg_optional_shmdt(const void *),nvg_optional_sigaction(int,const void *,void *);
void *nvg_optional_shmat(int,const void *,int);int nvg_optional_raise(int),nvg_optional_tcgetattr(int,void *);
int nvg_optional_getaddrinfo(const char *,const char *,const void *,void **),nvg_optional_getnameinfo(const void *,unsigned,char *,unsigned,char *,unsigned,int);
void *nvg_optional_gethostbyname(const char *);void nvg_optional_freeaddrinfo(void *);const char *nvg_optional_gai_strerror(int);
long nvg_optional_sendto(int,const void *,size_t,int,const void *,unsigned),nvg_optional_recvfrom(int,void *,size_t,int,void *,unsigned *);
int nvg_getentropy(void *,size_t),nvg___xpg_strerror_r(int,char *,size_t);
const uint16_t **nvg___ctype_b_loc(void);const int32_t **nvg___ctype_tolower_loc(void);
char *nvg_gettext(const char *);
struct gtm{int sec,min,hour,mday,mon,year,wday,yday,isdst,pad;long gmtoff;const char *zone;};struct gtm *nvg_gmtime(const int64_t *);struct gtm *nvg_gmtime_r(const int64_t *,struct gtm *);
wchar_t *nvg_wcsdup(const wchar_t *);int nvg_wcsncasecmp(const wchar_t *,const wchar_t *,size_t);
size_t nvg_mbstowcs(wchar_t *,const char *,size_t),nvg_wcsrtombs(char *,const wchar_t **,size_t,void *);
int nvg_vswprintf(wchar_t *,size_t,const wchar_t *,va_list),nvg_vsscanf(const char *,const char *,va_list);
float nvg_fminf(float,float),nvg_roundf(float);
static int tl_order;
static void tl_a(void *p){tl_order=tl_order*10+(int)(intptr_t)p;}
static void *tl_thread(void *x){extern int nvg___cxa_thread_atexit_impl(void (*)(void *),void *,void *);
    assert(!nvg___cxa_thread_atexit_impl(tl_a,(void*)1,NULL)&&!nvg___cxa_thread_atexit_impl(tl_a,(void*)2,NULL));return x;}
void *nvg___newlocale(int,const char *,void *),*nvg___uselocale(void *);
static int sw(wchar_t *o,size_t n,const wchar_t *f,...){va_list ap;va_start(ap,f);int v=nvg_vswprintf(o,n,f,ap);va_end(ap);return v;}
static int ss(const char *in,const char *f,...){va_list ap;va_start(ap,f);int v=nvg_vsscanf(in,f,ap);va_end(ap);return v;}
int nvg_optional_vfork(void),nvg_optional_iopl(int),nvg_optional_sched_getcpu(void),nvg_optional_pthread_setaffinity_np(uint64_t,size_t,const void *);
int nvg_optional_pthread_getaffinity_np(uint64_t,size_t,unsigned char *);void *nvg_optional_setmntent(const char *,const char *);
void *nvg___sched_cpualloc(size_t);void nvg___sched_cpufree(void *);char *nvg___strtok_r(char *,const char *,char **);
double nvg_atof(const char *);uint32_t nvg_htonl(uint32_t);float nvg_modff(float,float *);unsigned nvg_sleep(unsigned);
long nvg_pread(int,void *,size_t,int64_t),nvg_pwrite(int,const void *,size_t,int64_t);int nvg_asprintf(char **,const char *,...);
int64_t nvg_timegm(struct gtm *);int nvg_guest_open(const char *,int,unsigned);
extern char *nvg_program_invocation_name;
static void nvml_bridges(void){
    int *e=nvg_errno_location();
    {extern int nvg_optional_getpriority(int,unsigned);*e=0;
     assert(nvg_optional_getpriority(0,0)==nvg_optional_getpriority(0,(unsigned)getpid())&&*e==0);
     assert(nvg_optional_getpriority(2,0)==-1&&*e==3);}
    assert(nvg_optional_vfork()==-1&&*e==38&&nvg_optional_iopl(3)==-1&&*e==38&&nvg_optional_sched_getcpu()==-1&&*e==38);
    assert(nvg_optional_pthread_setaffinity_np(0,8,NULL)==38&&!nvg_optional_setmntent("/proc/mounts","r")&&*e==38);
    unsigned char set[128];assert(!nvg_optional_pthread_getaffinity_np(0,sizeof set,set)&&(set[0]&1)&&nvg_optional_pthread_getaffinity_np(0,0,set)==22);
    unsigned long *c=nvg___sched_cpualloc(130);assert(c);c[2]=1;nvg___sched_cpufree(c);
    char text[]="a,b",*save=NULL;assert(!strcmp(nvg___strtok_r(text,",",&save),"a")&&!strcmp(nvg___strtok_r(NULL,",",&save),"b"));
    assert(nvg_atof("2.5")==2.5&&nvg_htonl(1)==0x01000000u);float ip;assert(nvg_modff(3.25f,&ip)==0.25f&&ip==3.0f);
    assert(nvg_sleep(0)==0);
    char *msg=NULL;assert(nvg_asprintf(&msg,"%s-%d","nvml",7)==6&&!strcmp(msg,"nvml-7"));nvg_free(msg);
    char tmp[]="/tmp/nvg_pread_XXXXXX";int h=mkstemp(tmp);assert(h>=0&&write(h,"0123456789",10)==10);close(h);
    int g=nvg_guest_open(tmp,2,0);assert(g>=0);char b[4]={0};
    assert(nvg_pread(g,b,3,4)==3&&!memcmp(b,"456",3)&&nvg_pwrite(g,"xy",2,8)==2&&nvg_pread(g,b,2,8)==2&&!memcmp(b,"xy",2));
    assert(!nvg_guest_close(g)&&!unlink(tmp));
    struct gtm t={0};t.year=70;t.mday=32;   /* 1970-01-32 normalizes to February 1 */
    assert(nvg_timegm(&t)==31*86400&&t.mon==1&&t.mday==1&&!strcmp(t.zone,"GMT"));
    assert(nvg_program_invocation_name&&strstr(nvg_program_invocation_name,"test_optional_bridge"));
}
static void stage149(void){
    int *e=nvg_errno_location();
    /* honest refusals */
    assert(nvg_optional_fork()==-1&&*e==38&&nvg_optional_shmget(1,4096,0)==-1&&*e==38);
    assert(nvg_optional_shmat(1,NULL,0)==(void*)-1&&*e==38&&nvg_optional_shmdt(NULL)==-1&&*e==38);
    assert(nvg_optional_sigaction(11,NULL,NULL)==-1&&*e==38&&nvg_optional_raise(5)==-1&&*e==38&&nvg_optional_tcgetattr(0,NULL)==-1&&*e==38);
    void *res=(void*)1;assert(nvg_optional_getaddrinfo("example.invalid","443",NULL,&res)==-11&&*e==38&&!res);
    assert(nvg_optional_getnameinfo(NULL,0,NULL,0,NULL,0,0)==-11&&!nvg_optional_gethostbyname("x"));
    nvg_optional_freeaddrinfo(NULL);assert(!strcmp(nvg_optional_gai_strerror(-11),"System error"));
    assert(nvg_optional_sendto(3,"x",1,0,NULL,0)==-1&&*e==38&&nvg_optional_recvfrom(3,NULL,0,0,NULL,NULL)==-1&&*e==38);
    /* entropy */
    unsigned char b[256]={0},z[256]={0};assert(!nvg_getentropy(b,256)&&memcmp(b,z,256)&&nvg_getentropy(b,257)==-1&&*e==5);
    /* XSI strerror_r */
    char m[64];assert(!nvg___xpg_strerror_r(2,m,sizeof m)&&!strcmp(m,"No such file or directory"));
    assert(nvg___xpg_strerror_r(2,m,4)==34&&!strcmp(m,"No "));
    assert(nvg___xpg_strerror_r(9999,m,sizeof m)==22&&!strcmp(m,"Unknown error 9999"));
    /* glibc ctype tables: index -128..255, C locale, glibc bit layout */
    const uint16_t *t=*nvg___ctype_b_loc();const int32_t *l=*nvg___ctype_tolower_loc();
    assert((t['A']&0x100)&&(t['a']&0x200)&&(t['5']&0x800)&&(t[' ']&0x2000)&&(t['\t']&1)&&!(t[0xe9]&0x400)&&t[-1]==0);
    assert(l['A']=='a'&&l['z']=='z'&&l[0xc9]==0xc9&&l[-1]==-1);
    /* newlocale/uselocale (GLIBC_2.3 names) bind to the same C locale object */
    void *c=nvg___newlocale(0x1fbf,"C",NULL);assert(c&&nvg___uselocale(c));
    assert(!nvg___newlocale(0x1fbf,"de_DE.UTF-8",NULL)&&*e==2);
    assert(!strcmp(nvg_gettext("hello"),"hello"));
    int64_t secs=86400*365;struct gtm *g=nvg_gmtime(&secs);
    assert(g&&g->year==71&&g->mon==0&&g->mday==1&&g->hour==0&&g->gmtoff==0&&!strcmp(g->zone,"GMT"));
    struct gtm own;int64_t day2=secs+86400;assert(nvg_gmtime_r(&day2,&own)==&own&&own.mday==2&&g->mday==1&&!nvg_gmtime_r(&day2,NULL));
    /* wide strings */
    wchar_t *d=nvg_wcsdup(L"NGX");assert(d&&!wcscmp(d,L"NGX"));nvg_free(d);
    assert(!nvg_wcsncasecmp(L"DLSS",L"dlss",4)&&nvg_wcsncasecmp(L"a",L"b",1)<0&&!nvg_wcsncasecmp(L"ab",L"AC",1));
    wchar_t w[8];assert(nvg_mbstowcs(w,"abc",8)==3&&!wcscmp(w,L"abc")&&nvg_mbstowcs(NULL,"abcd",0)==4);
    assert(nvg_mbstowcs(w,"\xc3\xa9",8)==(size_t)-1&&*e==84);
    const wchar_t *src=L"xyz";char n[8];assert(nvg_wcsrtombs(n,&src,8,NULL)==3&&!strcmp(n,"xyz")&&!src);
    wchar_t o[32];assert(sw(o,32,L"%d-%s-%ls",42,"ab",L"cd")==8&&!wcscmp(o,L"42-ab-cd"));
    assert(sw(o,4,L"%d",123456)==-1);
    assert(sw(o,32,L"%n",(int*)0)==-1&&*e==22);
    int x=0;char word[8];assert(ss("7 ngx","%d %7s",&x,word)==2&&x==7&&!strcmp(word,"ngx"));
    assert(nvg_fminf(1.5f,-2.0f)==-2.0f&&nvg_roundf(2.5f)==3.0f&&nvg_roundf(-2.5f)==-3.0f);
    {   /* cuBLAS bridges */
        extern float nvg_log2f(float),nvg_fmaf(float,float,float);extern unsigned __int128 nvg___udivti3(unsigned __int128,unsigned __int128);
        extern char *nvg___realpath_chk(const char *,char *,size_t);extern int nvg___cxa_thread_atexit_impl(void (*)(void *),void *,void *);
        extern void nvg_optional_tzset(void);
        assert(nvg_log2f(8.0f)==3.0f&&nvg_fmaf(2.0f,3.0f,1.0f)==7.0f);
        assert(nvg___udivti3(((unsigned __int128)1<<100),((unsigned __int128)1<<40))==((unsigned __int128)1<<60));
        char rp[4096];assert(nvg___realpath_chk("/",rp,sizeof rp)==rp&&!strcmp(rp,"/"));
        nvg_optional_tzset();
        tl_order=0;pthread_t th;assert(!pthread_create(&th,NULL,tl_thread,NULL)&&!pthread_join(th,NULL)&&tl_order==21);
    }
}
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
    /* shm_open and timerfd are real too (test_guest_eventfd covers them); only bad arguments fail */
    assert(nvg_optional_shm_open("/a/b",0,0)==-1&&*e==22&&nvg_optional_timerfd_create(99,0)==-1&&*e==22);
    int tf=nvg_optional_timerfd_create(1,0x80800);assert(tf>=3&&!nvg_guest_close(tf));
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
    stage149();nvml_bridges();
    printf("OPTIONAL_BRIDGE PASS refusals={%s} ram=%llu MiB procs=%u\n",r,(unsigned long long)(s.total>>20),s.procs);return 0;
}
