/* Linux C-locale character operations, GNU strerror_r and clock adapters.
 * Deliberately no host locale mutation or process-wide signal handlers. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <sched.h>
#include <errno.h>
#include <limits.h>
#include <fnmatch.h>
#include <locale.h>
#include <pthread.h>
#include <unistd.h>
int *nvg_errno_location(void);
static int fail(int e){*nvg_errno_location()=e;return -1;}
static int range(int c,int a,int b){return c>=a&&c<=b;}
int nvg_islower(int c){return range(c,'a','z');}
int nvg_isupper(int c){return range(c,'A','Z');}
int nvg_isalpha(int c){return nvg_islower(c)||nvg_isupper(c);}
int nvg_isdigit(int c){return range(c,'0','9');}
int nvg_isalnum(int c){return nvg_isalpha(c)||nvg_isdigit(c);}
int nvg_isspace(int c){return c==' '||range(c,9,13);}
int nvg_isxdigit(int c){return nvg_isdigit(c)||range(c,'a','f')||range(c,'A','F');}
int nvg_isprint(int c){return range(c,32,126);}
/* NVRTC (its front end's own lexer): the C locale, as the rest of this family */
int nvg_iscntrl(int c){return range(c,0,31)||c==127;}
int nvg_ispunct(int c){return range(c,33,126)&&!nvg_isalnum(c);}
int nvg_tolower(int c){return nvg_isupper(c)?c+32:c;}
int nvg_toupper(int c){return nvg_islower(c)?c-32:c;}
int nvg_iswalpha(uint32_t c){return c<=127&&nvg_isalpha((int)c);}
int nvg_iswdigit(uint32_t c){return c<=127&&nvg_isdigit((int)c);}
uint32_t nvg_btowc(int c){return range(c,0,127)?(uint32_t)c:UINT32_MAX;}
int nvg_wctob(uint32_t c){return c<=127?(int)c:-1;}
size_t nvg___ctype_get_mb_cur_max(void){return 1;}
int nvg_strncasecmp(const char *a,const char *b,size_t n){
    while(n--){
        int x=nvg_tolower((unsigned char)*a++),y=nvg_tolower((unsigned char)*b++);
        if(x!=y||!x)return x-y;
    }
    return 0;
}
int nvg_strcasecmp(const char *a,const char *b){
    while(1){
        int x=nvg_tolower((unsigned char)*a++),y=nvg_tolower((unsigned char)*b++);
        if(x!=y||!x)return x-y;
    }
}
int nvg_strcoll(const char *a,const char *b){return strcmp(a,b);}
/* Linux strtok is not required to be thread-safe; use per-thread cursor.
 * Delimiter set can change between calls, just as with strtok_r. */
static _Thread_local char *cursor;
char *nvg_strtok(char *s,const char *delim){
    if(s)cursor=s;
    if(!cursor)return NULL;
    char *start=cursor+strspn(cursor,delim);
    if(!*start){cursor=NULL;return NULL;}
    cursor=start+strcspn(start,delim);
    if(*cursor)*cursor++=0;else cursor=NULL;
    return start;
}
/* Linux errno number -> C-locale text. No Darwin strerror lookup.
 * Entries 41 and 58 are unused on x86 Linux. */
static const char *const messages[134]={
    [0]="Success",[1]="Operation not permitted",[2]="No such file or directory",
    [3]="No such process",[4]="Interrupted system call",[5]="Input/output error",
    [6]="No such device or address",[7]="Argument list too long",[8]="Exec format error",
    [9]="Bad file descriptor",[10]="No child processes",[11]="Resource temporarily unavailable",
    [12]="Cannot allocate memory",[13]="Permission denied",[14]="Bad address",
    [15]="Block device required",[16]="Device or resource busy",[17]="File exists",
    [18]="Invalid cross-device link",[19]="No such device",[20]="Not a directory",
    [21]="Is a directory",[22]="Invalid argument",[23]="Too many open files in system",
    [24]="Too many open files",[25]="Inappropriate ioctl for device",[26]="Text file busy",
    [27]="File too large",[28]="No space left on device",[29]="Illegal seek",
    [30]="Read-only file system",[31]="Too many links",[32]="Broken pipe",
    [33]="Numerical argument out of domain",[34]="Numerical result out of range",
    [35]="Resource deadlock avoided",[36]="File name too long",[37]="No locks available",
    [38]="Function not implemented",[39]="Directory not empty",[40]="Too many levels of symbolic links",
    [42]="No message of desired type",[43]="Identifier removed",[44]="Channel number out of range",
    [45]="Level 2 not synchronized",[46]="Level 3 halted",[47]="Level 3 reset",
    [48]="Link number out of range",[49]="Protocol driver not attached",[50]="No CSI structure available",
    [51]="Level 2 halted",[52]="Invalid exchange",[53]="Invalid request descriptor",
    [54]="Exchange full",[55]="No anode",[56]="Invalid request code",[57]="Invalid slot",
    [59]="Bad font file format",[60]="Device not a stream",[61]="No data available",
    [62]="Timer expired",[63]="Out of streams resources",[64]="Machine is not on the network",
    [65]="Package not installed",[66]="Object is remote",[67]="Link has been severed",
    [68]="Advertise error",[69]="Srmount error",[70]="Communication error on send",
    [71]="Protocol error",[72]="Multihop attempted",[73]="RFS specific error",
    [74]="Bad message",[75]="Value too large for defined data type",[76]="Name not unique on network",
    [77]="File descriptor in bad state",[78]="Remote address changed",[79]="Can not access a needed shared library",
    [80]="Accessing a corrupted shared library",[81]=".lib section in a.out corrupted",
    [82]="Attempting to link in too many shared libraries",[83]="Cannot exec a shared library directly",
    [84]="Invalid or incomplete multibyte or wide character",[85]="Interrupted system call should be restarted",
    [86]="Streams pipe error",[87]="Too many users",[88]="Socket operation on non-socket",
    [89]="Destination address required",[90]="Message too long",[91]="Protocol wrong type for socket",
    [92]="Protocol not available",[93]="Protocol not supported",[94]="Socket type not supported",
    [95]="Operation not supported",[96]="Protocol family not supported",[97]="Address family not supported by protocol",
    [98]="Address already in use",[99]="Cannot assign requested address",[100]="Network is down",
    [101]="Network is unreachable",[102]="Network dropped connection on reset",
    [103]="Software caused connection abort",[104]="Connection reset by peer",[105]="No buffer space available",
    [106]="Transport endpoint is already connected",[107]="Transport endpoint is not connected",
    [108]="Cannot send after transport endpoint shutdown",[109]="Too many references: cannot splice",
    [110]="Connection timed out",[111]="Connection refused",[112]="Host is down",
    [113]="No route to host",[114]="Operation already in progress",[115]="Operation now in progress",
    [116]="Stale file handle",[117]="Structure needs cleaning",[118]="Not a XENIX named type file",
    [119]="No XENIX semaphores available",[120]="Is a named type file",[121]="Remote I/O error",
    [122]="Disk quota exceeded",[123]="No medium found",[124]="Wrong medium type",
    [125]="Operation canceled",[126]="Required key not available",[127]="Key has expired",
    [128]="Key has been revoked",[129]="Key was rejected by service",[130]="Owner died",
    [131]="State not recoverable",[132]="Operation not possible due to RF-kill",[133]="Memory page has hardware error"
};
static const char *known(int e){return e>=0&&e<134?messages[e]:NULL;}
static _Thread_local char unknown[64];
char *nvg_strerror(int e){
    const char *s=known(e);if(s)return (char*)s;
    int old=errno;snprintf(unknown,sizeof(unknown),"Unknown error %d",e);errno=old;return unknown;
}
/* GNU ABI, char* return (not POSIX/XSI int). Known messages use static
 * storage; unknown messages use caller buffer, including truncation. */
char *nvg_strerror_r(int e,char *buf,size_t n){
    const char *s=known(e);if(s)return (char*)s;
    if(buf&&n){int old=errno;snprintf(buf,n,"Unknown error %d",e);errno=old;}
    return buf;
}
/* XSI strerror_r (glibc __xpg_strerror_r): 0, or EINVAL for an unknown number (the buffer still gets
 * "Unknown error N"), or ERANGE when the message does not fit (truncated, still terminated). */
int nvg___xpg_strerror_r(int e,char *buf,size_t n){
    const char *s=known(e);char tmp[64];int rc=0;
    if(!s){int old=errno;snprintf(tmp,sizeof tmp,"Unknown error %d",e);errno=old;s=tmp;rc=22;}
    size_t len=strlen(s);
    if(!buf||!n)return 34;
    if(len>=n){memcpy(buf,s,n-1);buf[n-1]=0;return 34;}
    memcpy(buf,s,len+1);return rc;
}
struct nvg_sleep_time {int64_t sec,nsec;};
_Static_assert(sizeof(struct nvg_sleep_time)==16&&sizeof(time_t)==8,"Linux LP64 timespec");
static int sleep_error(int e){
    switch(e){case EINTR:return 4;case EINVAL:return 22;case EFAULT:return 14;
        case ENOSYS:return 38;case EOVERFLOW:return 75;default:return 5;}
}
int nvg_nanosleep(const struct nvg_sleep_time *req,struct nvg_sleep_time *rem){
    if(!req)return fail(14);
    if(req->sec<0||req->nsec<0||req->nsec>=1000000000)return fail(22);
    struct timespec t={(time_t)req->sec,(long)req->nsec},left={0};
    int old=errno,rc=nanosleep(&t,rem?&left:NULL),e=errno;errno=old;
    if(rc&&e==EINTR&&rem){rem->sec=left.tv_sec;rem->nsec=left.tv_nsec;}
    return rc?fail(sleep_error(e)):0;
}
int nvg_usleep(unsigned usec){
    struct nvg_sleep_time t={usec/1000000,(int64_t)(usec%1000000)*1000};
    return nvg_nanosleep(&t,NULL);
}
int nvg_sched_yield(void){
    int old=errno,rc=sched_yield(),e=errno;errno=old;
    return rc?fail(sleep_error(e)):0;
}
int64_t nvg_clock(void){
    struct timespec t;int old=errno,rc=clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t),e=errno;errno=old;
    if(rc)return fail(sleep_error(e));
    int64_t fraction=t.tv_nsec/1000;
    if(t.tv_sec<0||t.tv_sec>(INT64_MAX-fraction)/1000000)return fail(75);
    return (int64_t)t.tv_sec*1000000+fraction;
}

/* Linux flag numbers differ from Darwin. C-locale scope is thread-local. */
int nvg_fnmatch(const char *pattern,const char *value,int flags){
    if(!pattern||!value)return fail(14);
    int native=0;
    if(flags&1)native|=FNM_PATHNAME;
    if(flags&2)native|=FNM_NOESCAPE;
    if(flags&4)native|=FNM_PERIOD;
    if(flags&~7)return fail(95);
    int old=errno;
    locale_t loc=newlocale(LC_ALL_MASK,"C",(locale_t)0);
    if(!loc){errno=old;return fail(12);}
    locale_t prev=uselocale(loc);
    if(!prev){freelocale(loc);errno=old;return fail(5);}
    int rc=fnmatch(pattern,value,native);
    if(!uselocale(prev)){errno=old;return fail(5);}
    freelocale(loc);errno=old;
    if(!rc)return 0;
    if(rc==FNM_NOMATCH)return 1;
    return fail(5);
}
/* Report host scheduling limits for the corresponding policy, not
 * pretend Darwin has Linux scheduling classes or fixed priority ranges. */
static int priority_limit(int policy,int upper){
    int native;
    switch(policy){case 0:native=SCHED_OTHER;break;case 1:native=SCHED_FIFO;break;case 2:native=SCHED_RR;break;default:return fail(95);}
    int old=errno,rc=upper?sched_get_priority_max(native):sched_get_priority_min(native),e=errno;errno=old;
    return rc<0?fail(sleep_error(e)):rc;
}
int nvg_sched_get_priority_min(int policy){return priority_limit(policy,0);}
int nvg_sched_get_priority_max(int policy){return priority_limit(policy,1);}
/* Linux sched_getscheduler (NVIDIA 620.85.02 eglcore asks it): the policy of the calling process, from the calling
 * thread's own policy; Darwin has no per-process call and no other process's policy to read here. */
int nvg_sched_getscheduler(int pid){
    if(pid<0)return fail(22);
    if(pid!=0&&pid!=(int)getpid())return fail(3);
    int pol=0;struct sched_param sp;
    if(pthread_getschedparam(pthread_self(),&pol,&sp))return 0;
    return pol==SCHED_FIFO?1:pol==SCHED_RR?2:0;
}

/* Linux C-locale signal descriptions, not Darwin signal numbering. */
char *nvg_strsignal(int signal){
    static const char *const names[]={NULL,"Hangup","Interrupt","Quit","Illegal instruction",
        "Trace/breakpoint trap","Aborted","Bus error","Floating point exception","Killed",
        "User defined signal 1","Segmentation fault","User defined signal 2","Broken pipe",
        "Alarm clock","Terminated","Stack fault","Child exited","Continued","Stopped (signal)",
        "Stopped","Stopped (tty input)","Stopped (tty output)","Urgent I/O condition",
        "CPU time limit exceeded","File size limit exceeded","Virtual timer expired",
        "Profiling timer expired","Window changed","I/O possible","Power failure","Bad system call"};
    static _Thread_local char buf[64];
    if(signal>0&&signal<32)return (char*)names[signal];
    int old=errno;
    if(signal>=34&&signal<=64)snprintf(buf,sizeof(buf),"Real-time signal %d",signal-34);
    else snprintf(buf,sizeof(buf),"Unknown signal %d",signal);
    errno=old;return buf;
}

/* C/POSIX locale only: GNU gettext returns the original msgid. No
 * catalog loading or global host locale mutation. Domain codeset state
 * is independent of lookup and uses stable, bounded string storage. */
#define NVG_DOMAIN_MAX 32
#define NVG_CODESET_MAX 64
struct nvg_domain_code {char domain[128];const char *code;};
static struct nvg_domain_code domains[NVG_DOMAIN_MAX];
static char codes[NVG_CODESET_MAX][128];
static unsigned code_count;
static pthread_mutex_t domain_lock=PTHREAD_MUTEX_INITIALIZER;
char *nvg_dgettext(const char *domain,const char *msgid){
    (void)domain;
    return (char*)msgid;
}
char *nvg_bind_textdomain_codeset(const char *domain,const char *codeset){
    if(!domain||!*domain||strlen(domain)>=sizeof(domains[0].domain)||
       (codeset&&strlen(codeset)>=sizeof(codes[0]))){fail(22);return NULL;}
    pthread_mutex_lock(&domain_lock);
    unsigned i=0,empty=NVG_DOMAIN_MAX;
    for(;i<NVG_DOMAIN_MAX;i++){
        if(!domains[i].domain[0]){if(empty==NVG_DOMAIN_MAX)empty=i;}
        else if(!strcmp(domains[i].domain,domain))break;
    }
    char *result=NULL;
    if(!codeset){
        if(i<NVG_DOMAIN_MAX)result=(char*)domains[i].code;
    }else{
        unsigned j=0;
        for(;j<code_count;j++)if(!strcmp(codes[j],codeset))break;
        if((i==NVG_DOMAIN_MAX&&empty==NVG_DOMAIN_MAX)||j==NVG_CODESET_MAX)fail(12);
        else{
            if(j==code_count){strcpy(codes[j],codeset);code_count++;}
            if(i==NVG_DOMAIN_MAX){i=empty;strcpy(domains[i].domain,domain);}
            domains[i].code=codes[j];result=codes[j];
        }
    }
    pthread_mutex_unlock(&domain_lock);
    return result;
}
