#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdint.h>
#include <stddef.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <time.h>
#include <pthread.h>
#include <signal.h>
#include <sched.h>
int *nvg_errno_location(void);
int nvg_tolower(int),nvg_toupper(int),nvg_isalpha(int),nvg_isalnum(int),nvg_isspace(int);
int nvg_isxdigit(int),nvg_isprint(int),nvg_islower(int),nvg_isupper(int),nvg_isdigit(int);
int nvg_iswalpha(uint32_t),nvg_iswdigit(uint32_t),nvg_wctob(uint32_t);
uint32_t nvg_btowc(int);
size_t nvg___ctype_get_mb_cur_max(void);
int nvg_strcasecmp(const char*,const char*),nvg_strncasecmp(const char*,const char*,size_t),nvg_strcoll(const char*,const char*);
char *nvg_strtok(char*,const char*),*nvg_strerror(int),*nvg_strerror_r(int,char*,size_t);
struct nvg_sleep_time {int64_t sec,nsec;};
int nvg_nanosleep(const struct nvg_sleep_time*,struct nvg_sleep_time*);
int nvg_usleep(unsigned),nvg_sched_yield(void);
int64_t nvg_clock(void);
char *nvg_strsignal(int);
char *nvg_dgettext(const char*,const char*),*nvg_bind_textdomain_codeset(const char*,const char*);
int nvg_fnmatch(const char *,const char *,int);
int nvg_sched_get_priority_min(int),nvg_sched_get_priority_max(int);
static void handler(int s){(void)s;}
static void *interrupt(void *p){
    pthread_t *target=p;
    struct timespec t={0,20000000};nanosleep(&t,NULL);
    assert(!pthread_kill(*target,SIGUSR1));return NULL;
}
int main(void){
    int *e=nvg_errno_location();*e=77;errno=EBUSY;
    for(int c=0;c<256;c++){
        int lower=c>='a'&&c<='z',upper=c>='A'&&c<='Z',digit=c>='0'&&c<='9';
        assert(nvg_isalpha(c)==(lower||upper)&&nvg_isalnum(c)==(lower||upper||digit));
        assert(nvg_islower(c)==lower&&nvg_isupper(c)==upper&&nvg_isdigit(c)==digit);
        assert(nvg_tolower(c)==(upper?c+32:c)&&nvg_toupper(c)==(lower?c-32:c));
        assert(nvg_isprint(c)==(c>=32&&c<=126));
        assert(nvg_isspace(c)==(c==32||(c>=9&&c<=13)));
        assert(nvg_isxdigit(c)==(digit||(c>='a'&&c<='f')||(c>='A'&&c<='F')));
    }
    assert(nvg_tolower(-1)==-1&&!nvg_isalpha(-1)&&!nvg_iswalpha(0xe9));
    assert(nvg_iswdigit('5')&&!nvg_iswdigit(0xff15));
    assert(nvg_btowc(128)==UINT32_MAX&&nvg_btowc('A')=='A'&&nvg_wctob(UINT32_MAX)==-1);
    assert(nvg___ctype_get_mb_cur_max()==1);
    assert(!nvg_strcasecmp("NvIdIa","nvidia")&&nvg_strcasecmp("\xff","\x7f")>0);
    assert(!nvg_strncasecmp("ABx","aby",2)&&nvg_strncasecmp("ABx","aby",3)<0);
    assert(nvg_strcoll("Z","a")<0);
    char text[]=":one::two;three";
    assert(!strcmp(nvg_strtok(text,":"),"one"));
    assert(!strcmp(nvg_strtok(NULL,":;"),"two"));
    assert(!strcmp(nvg_strtok(NULL,";"),"three")&&!nvg_strtok(NULL,";"));
    assert(!strcmp(nvg_strerror(11),"Resource temporarily unavailable"));
    assert(!strcmp(nvg_strerror(95),"Operation not supported"));
    assert(!strcmp(nvg_strerror(110),"Connection timed out"));
    assert(!strcmp(nvg_strerror(999),"Unknown error 999"));
    char b[8]="canary";
    assert(!strcmp(nvg_strerror_r(22,b,sizeof(b)),"Invalid argument")&&!strcmp(b,"canary"));
    assert(nvg_strerror_r(-9,b,sizeof(b))==b&&!strcmp(b,"Unknown"));
    assert(*e==77&&errno==EBUSY);
    struct nvg_sleep_time invalid={0,1000000000},zero={0,0},rem={123,456};
    assert(nvg_nanosleep(&invalid,&rem)==-1&&*e==22&&rem.sec==123);
    assert(!nvg_nanosleep(&zero,&rem)&&rem.sec==123&&!nvg_usleep(1000)&&!nvg_sched_yield());
    int64_t before=nvg_clock();assert(before>=0&&nvg_clock()>=before);
    struct sigaction sa={0},previous;sa.sa_handler=handler;sigemptyset(&sa.sa_mask);
    assert(!sigaction(SIGUSR1,&sa,&previous));
    pthread_t target=pthread_self(),worker;assert(!pthread_create(&worker,NULL,interrupt,&target));
    struct nvg_sleep_time request={2,0};
    assert(nvg_nanosleep(&request,&rem)==-1&&*e==4&&rem.sec>=0&&rem.sec<2&&rem.nsec>=0&&rem.nsec<1000000000);
    assert(!pthread_join(worker,NULL)&&!sigaction(SIGUSR1,&previous,NULL));
    *e=77;errno=EBUSY;
    assert(!nvg_fnmatch("*.so","nvidia.so",0)&&nvg_fnmatch("*.so","nvidia.dylib",0)==1);
    assert(nvg_fnmatch("*","a/b",1)==1&&!nvg_fnmatch("*","a/b",0));
    assert(nvg_fnmatch("*",".hidden",4)==1&&!nvg_fnmatch("*",".hidden",0));
    const char escaped_star[]={'a',0x5c,'*',0};
    assert(!nvg_fnmatch(escaped_star,"a*",0)&&nvg_fnmatch(escaped_star,"a*",2)==1);
    assert(*e==77&&errno==EBUSY);
    assert(nvg_fnmatch("*","a",32)==-1&&*e==95);
    assert(nvg_sched_get_priority_min(0)==sched_get_priority_min(SCHED_OTHER));
    assert(nvg_sched_get_priority_max(1)==sched_get_priority_max(SCHED_FIFO));
    assert(nvg_sched_get_priority_max(99)==-1&&*e==95);
    *e=77;errno=EBUSY;
    assert(!strcmp(nvg_strsignal(7),"Bus error")&&!strcmp(nvg_strsignal(10),"User defined signal 1"));
    assert(!strcmp(nvg_strsignal(34),"Real-time signal 0")&&!strcmp(nvg_strsignal(999),"Unknown signal 999"));
    assert(*e==77&&errno==EBUSY);
    const char message[]="NVIDIA";
    assert(nvg_dgettext("gpu",message)==message);
    assert(!nvg_bind_textdomain_codeset("gpu",NULL));
    char *original=nvg_bind_textdomain_codeset("gpu","UTF-8");
    assert(original&&!strcmp(original,"UTF-8"));
    assert(nvg_bind_textdomain_codeset("gpu",NULL)==original);
    assert(!strcmp(nvg_bind_textdomain_codeset("gpu","ASCII"),"ASCII")&&!strcmp(original,"UTF-8"));
    assert(!strcmp(nvg_bind_textdomain_codeset("other","UTF-8"),"UTF-8"));
    assert(!strcmp(nvg_bind_textdomain_codeset("gpu",NULL),"ASCII"));
    assert(!strcmp(nvg_dgettext("gpu",message),message)&&*e==77&&errno==EBUSY);
    assert(!nvg_bind_textdomain_codeset("",NULL)&&*e==22);
    puts("GETTEXT_C_LOCALE_FIXTURE PASS: identity lookup, domain codeset state and stable strings");
    puts("STRSIGNAL_FIXTURE PASS: Linux signal numbering and thread-local descriptions");
    puts("PATTERN_PRIORITY_FIXTURE PASS: translated Linux flags and host policy limits");
    puts("TEXT_TIME_ABI_FIXTURE PASS: C locale, GNU errno text, tokenization, clocks and interrupted sleep");
}
