/* C/POSIX guest locale and explicit Unicode iconv adapters.
 * Linux public ctype layout only; no glibc private category data or host global locale mutation. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <wchar.h>
#include <locale.h>
#include <iconv.h>
#include <pthread.h>
#include <errno.h>
#include <time.h>
#include <stdio.h>
#include <stdatomic.h>
#include "calendar_abi.h"
#ifdef __APPLE__
#include <xlocale.h>
#endif
_Static_assert(sizeof(wchar_t)==4&&sizeof(long double)==16,"x86-64 locale ABI");
int *nvg_errno_location(void);
static int fail(int e){*nvg_errno_location()=e;return -1;}
static int err(int e){switch(e){case E2BIG:return 7;case EINVAL:return 22;case EILSEQ:return 84;
    case EBADF:return 9;case ENOMEM:return 12;case ERANGE:return 34;case ENOENT:return 2;
    default:return 5;}}
/* Public Linux x86-64 struct __locale_struct. GNU C++ facets directly
 * index the three ctype pointers. Private __locale_data objects are NOT
 * implemented; never expose native Darwin category objects. */
struct guest_locale {
    void *categories[13];
    const uint16_t *ctype_b;
    const int32_t *ctype_tolower,*ctype_toupper;
    const char *names[13];
};
_Static_assert(sizeof(struct guest_locale)==232,"Linux locale layout");
_Static_assert(offsetof(struct guest_locale,ctype_b)==104,"Linux ctype offset");
_Static_assert(offsetof(struct guest_locale,names)==128,"Linux names offset");
static struct guest_locale c_locale;
static uint16_t classes_table[384];
static int32_t lower_table[384],upper_table[384];
static atomic_uint trace_budget;
void nvg_locale_trace_enable(void){atomic_store(&trace_budget,64);}
static int trace_take(void){
    unsigned n=atomic_load(&trace_budget);
    while(n&&!atomic_compare_exchange_weak(&trace_budget,&n,n-1)){}
    return n!=0;
}
static void trace_newlocale(int mask,const char *name,void *base,int error){
    if(!trace_take())return;
    int saved=errno;
    fprintf(stderr,"NVG_LOCALE op=newlocale mask=0x%x name=%.80s base=%s error=%d\n",
        (unsigned)mask,name?name:"(null)",base?"present":"null",error);
    fflush(stderr);errno=saved;
}
#define GLOBAL ((void *)(intptr_t)-1)
static _Thread_local void *selected;
static int valid(void *p){return p==&c_locale;}
static int supported(void *p){return valid(p)||p==GLOBAL;}
static pthread_once_t once=PTHREAD_ONCE_INIT;
static locale_t native;
static void create_c(void){
    native=newlocale(LC_ALL_MASK,"C",NULL);
    if(!native)return;
    for(int i=-128;i<=255;i++){
        int c=i<0?i+256:i;
        int upper=c>='A'&&c<='Z',lower=c>='a'&&c<='z',digit=c>='0'&&c<='9';
        int alpha=upper||lower,alnum=alpha||digit,graph=c>=33&&c<=126;
        int hex=digit||(c>='A'&&c<='F')||(c>='a'&&c<='f');
        int space=c==32||(c>=9&&c<=13),blank=c==32||c==9;
        int print=c>=32&&c<=126,cntrl=c<32||c==127,punct=graph&&!alnum;
        unsigned f=(upper?0x100:0)|(lower?0x200:0)|(alpha?0x400:0)|(digit?0x800:0)|
            (hex?0x1000:0)|(space?0x2000:0)|(print?0x4000:0)|(graph?0x8000:0)|
            (blank?1:0)|(cntrl?2:0)|(punct?4:0)|(alnum?8:0);
        classes_table[i+128]=(uint16_t)(i<0?0:f);
        lower_table[i+128]=i==-1?-1:upper?c+32:c;
        upper_table[i+128]=i==-1?-1:lower?c-32:c;
    }
    c_locale.ctype_b=classes_table+128;
    c_locale.ctype_tolower=lower_table+128;
    c_locale.ctype_toupper=upper_table+128;
    for(int i=0;i<13;i++)c_locale.names[i]="C";
}
static locale_t native_c(void){
    int saved=errno;pthread_once(&once,create_c);errno=saved;
    if(!native)fail(12);
    return native;
}
static int is_c_name(const char *s){return !strcmp(s,"C")||!strcmp(s,"POSIX");}
/* In-process host (Stage 145): the guest's empty locale name means C whatever the
 * host application's LANG/LC_* say. The disposable worker gets LC_ALL=C from its
 * parent instead and never calls this. Only C/POSIX exists either way. */
static atomic_int pinned_c;
int nvg_locale_pin_c(void){atomic_store(&pinned_c,1);return 0;}
static int c_environment(void){
    if(atomic_load(&pinned_c))return 1;
    const char *all=getenv("LC_ALL");
    if(all&&*all)return is_c_name(all);
    const char *lang=getenv("LANG");
    if(lang&&*lang&&!is_c_name(lang))return 0;
    static const char *const vars[]={"LC_CTYPE","LC_NUMERIC","LC_TIME","LC_COLLATE","LC_MONETARY","LC_MESSAGES",
        "LC_PAPER","LC_NAME","LC_ADDRESS","LC_TELEPHONE","LC_MEASUREMENT","LC_IDENTIFICATION"};
    for(size_t i=0;i<sizeof(vars)/sizeof(vars[0]);i++){
        const char *v=getenv(vars[i]);if(v&&*v&&!is_c_name(v))return 0;
    }
    return 1;
}
void *nvg___newlocale(int mask,const char *name,void *base){
    int original=mask,error=0;
    /* glibc legacy LC_ALL bit, used by GNU libstdc++ _S_create_c_locale. */
    if(mask==0x40)mask=0x1fbf;
    if(!name||(mask&~0x1fbf)||(base&&!valid(base)))error=22;
    else if(mask&&!is_c_name(name)&&(*name||!c_environment()))error=2;
    else if(!native_c())error=12;
    trace_newlocale(original,name,base,error);
    if(error){fail(error);return NULL;}
    return &c_locale;
}
void *nvg___duplocale(void *p){
    if(!supported(p)){fail(22);return NULL;}
    return nvg___newlocale(0,"C",NULL);
}
void nvg___freelocale(void *p){if(!valid(p))fail(22);}
void *nvg___uselocale(void *p){
    void *old=selected?selected:GLOBAL;
    if(!p)return old;
    if(!supported(p)){fail(22);return NULL;}
    selected=p;return old;
}
static int check(void *p){return valid(p)?1:(fail(22),0);}
#define NUM(T,N,H) T nvg_##N(const char *s,char **end,void *l){ \
    if(!check(l))return 0; \
    locale_t c=native_c();if(!c)return 0; \
    int old=errno;errno=0;T v=H(s,end,c);int e=errno;errno=old;if(e)fail(err(e));return v; }
NUM(double,__strtod_l,strtod_l)
NUM(float,__strtof_l,strtof_l)
NUM(long double,strtold_l,strtold_l)
unsigned long nvg_wcstoul(const wchar_t *s,wchar_t **end,int base){
    if(base&&(base<2||base>36)){fail(22);return 0;}
    locale_t c=native_c();if(!c)return 0;
    int old=errno;errno=0;unsigned long v=wcstoul_l(s,end,base,c);
    int e=errno;errno=old;if(e)fail(err(e));return v;
}
int nvg___strcoll_l(const char *a,const char *b,void *l){return check(l)?strcmp(a,b):0;}
int nvg___wcscoll_l(const wchar_t *a,const wchar_t *b,void *l){return check(l)?wcscmp(a,b):0;}
size_t nvg___strxfrm_l(char *d,const char *s,size_t n,void *l){
    if(!check(l))return 0;
    size_t len=strlen(s);if(n)memcpy(d,s,n<=len?n:len+1);return len;
}
size_t nvg___wcsxfrm_l(wchar_t *d,const wchar_t *s,size_t n,void *l){
    if(!check(l))return 0;
    size_t len=wcslen(s);if(n)wmemcpy(d,s,n<=len?n:len+1);return len;
}
static int between(uint32_t c,uint32_t a,uint32_t b){return c>=a&&c<=b;}
uint32_t nvg___towlower_l(uint32_t c,void *l){return check(l)&&between(c,'A','Z')?c+32:c;}
uint32_t nvg___towupper_l(uint32_t c,void *l){return check(l)&&between(c,'a','z')?c-32:c;}
static const char *const classes[]={"alnum","alpha","blank","cntrl","digit","graph","lower","print","punct","space","upper","xdigit"};
unsigned long nvg___wctype_l(const char *name,void *l){
    if(!check(l)||!name)return 0;
    for(size_t i=0;i<sizeof(classes)/sizeof(classes[0]);i++)if(!strcmp(name,classes[i]))return i+1;
    return 0;
}
int nvg___iswctype_l(uint32_t c,unsigned long cls,void *l){
    if(!check(l))return 0;
    int lower=between(c,'a','z'),upper=between(c,'A','Z'),digit=between(c,'0','9');
    int alnum=lower||upper||digit,graph=between(c,33,126);
    switch(cls){
        case 1:return alnum;case 2:return lower||upper;case 3:return c==9||c==32;
        case 4:return c<32||c==127;case 5:return digit;case 6:return graph;
        case 7:return lower;case 8:return between(c,32,126);case 9:return graph&&!alnum;
        case 10:return c==32||between(c,9,13);case 11:return upper;
        case 12:return digit||between(c,'a','f')||between(c,'A','F');default:return 0;
    }
}
char *nvg___nl_langinfo_l(int item,void *l){
    if(!check(l))return (char*)"";
    /* glibc CODESET and LC_NUMERIC items. Other items explicitly unsupported. */
    switch(item){case 14:return (char*)"ANSI_X3.4-1968";case 0x10000:return (char*)".";
        case 0x10001:case 0x10002:return (char*)"";
        default:
            if(trace_take()){
                int saved=errno;fprintf(stderr,"NVG_LOCALE op=langinfo_unsupported item=0x%x\n",(unsigned)item);
                fflush(stderr);errno=saved;
            }
            fail(95);return (char*)"";
    }
}
char *nvg_nl_langinfo(int item){return nvg___nl_langinfo_l(item,&c_locale);}   /* libstdc++ */
/* C locale is stateless, so Linux's 8-byte mbstate_t never stores native
 * state. Reject noninitial state, and preserve caller pointers on size queries. */
static int initial(const void *state){
    uint64_t v=0;if(state)memcpy(&v,state,8);
    if(v){fail(22);return 0;}return 1;
}
size_t nvg_mbrtowc(wchar_t *out,const char *s,size_t n,void *state){
    if(!initial(state))return (size_t)-1;
    if(!s)return 0;
    if(!n)return (size_t)-2;
    unsigned char c=(unsigned char)*s;
    if(c>127){fail(84);return (size_t)-1;}
    if(out)*out=(wchar_t)c;
    return c?1:0;
}
size_t nvg_wcrtomb(char *out,wchar_t c,void *state){
    if(!initial(state))return (size_t)-1;
    if(!out)return 1;
    if((uint32_t)c>127){fail(84);return (size_t)-1;}
    *out=(char)c;return 1;
}
size_t nvg_mbsnrtowcs(wchar_t *out,const char **src,size_t bytes,size_t n,void *state){
    if(!initial(state)||!src||!*src){fail(22);return (size_t)-1;}
    const char *p=*src;size_t i=0;
    for(;i<bytes&&(!out||i<n);i++){
        unsigned char c=(unsigned char)p[i];
        if(c>127){if(out)*src=p+i;fail(84);return (size_t)-1;}
        if(out)out[i]=(wchar_t)c;
        if(!c){if(out)*src=NULL;return i;}
    }
    if(out)*src=p+i;
    return i;
}
size_t nvg_mbsrtowcs(wchar_t *out,const char **src,size_t n,void *state){
    return nvg_mbsnrtowcs(out,src,SIZE_MAX,n,state);
}
size_t nvg_wcsnrtombs(char *out,const wchar_t **src,size_t chars,size_t n,void *state){
    if(!initial(state)||!src||!*src){fail(22);return (size_t)-1;}
    const wchar_t *p=*src;size_t i=0;
    for(;i<chars&&(!out||i<n);i++){
        if((uint32_t)p[i]>127){if(out)*src=p+i;fail(84);return (size_t)-1;}
        if(out)out[i]=(char)p[i];
        if(!p[i]){if(out)*src=NULL;return i;}
    }
    if(out)*src=p+i;
    return i;
}
/* Native iconv performs real conversion. Restrict encoding names to
 * stateless explicitly endian Unicode / ASCII / Latin-1, no //IGNORE.
 * Native handles never exposed; monotonic guest tokens avoid stale aliases. */
#define LIMIT 4096   /* iconv conversions open at once: glibc sets no number */
struct conversion {uintptr_t token;iconv_t cd;};
static struct conversion cv[LIMIT];
static uintptr_t next=1;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static const char *encoding(const char *s){
    static const char *const names[]={"UTF-8","UTF-16LE","UTF-16BE","UTF-32LE","UTF-32BE","ASCII","ISO-8859-1"};
    if(!s)return NULL;
    for(size_t i=0;i<sizeof(names)/sizeof(names[0]);i++)if(!strcasecmp(s,names[i]))return names[i];
    if(!strcasecmp(s,"UTF8"))return "UTF-8";
    if(!strcasecmp(s,"WCHAR_T"))return "UTF-32LE";
    if(!strcasecmp(s,"ANSI_X3.4-1968")||!strcasecmp(s,"US-ASCII"))return "ASCII";
    return NULL;
}
static struct conversion *lookup(void *p){
    uintptr_t key=(uintptr_t)p;
    if(key)for(size_t i=0;i<LIMIT;i++)if(cv[i].token==key)return &cv[i];
    return NULL;
}
void *nvg_iconv_open(const char *to,const char *from){
    const char *t=encoding(to),*f=encoding(from);
    if(!t||!f){fail(22);return GLOBAL;}
    pthread_mutex_lock(&lock);
    size_t i=0;while(i<LIMIT&&cv[i].token)i++;
    if(i==LIMIT||next==UINTPTR_MAX){pthread_mutex_unlock(&lock);fail(12);return GLOBAL;}
    int old=errno;iconv_t cd=iconv_open(t,f);int e=errno;errno=old;
    if(cd==(iconv_t)-1){pthread_mutex_unlock(&lock);fail(err(e));return GLOBAL;}
    uintptr_t token=next++;cv[i]=(struct conversion){token,cd};
    pthread_mutex_unlock(&lock);return (void*)token;
}
size_t nvg_iconv(void *p,char **in,size_t *inleft,char **out,size_t *outleft){
    pthread_mutex_lock(&lock);struct conversion *c=lookup(p);
    if(!c){pthread_mutex_unlock(&lock);fail(9);return (size_t)-1;}
    if(in&&*in&&(!inleft||!out||!*out||!outleft)){
        pthread_mutex_unlock(&lock);fail(22);return (size_t)-1;
    }
    /* Darwin SDKs differ in const qualification of iconv input. */
    int old=errno;size_t rc=iconv(c->cd,(void*)in,inleft,out,outleft);int e=errno;errno=old;
    pthread_mutex_unlock(&lock);
    if(rc==(size_t)-1)fail(err(e));
    return rc;
}
int nvg_iconv_close(void *p){
    pthread_mutex_lock(&lock);struct conversion *c=lookup(p);
    if(!c){pthread_mutex_unlock(&lock);return fail(9);}
    int old=errno,rc=iconv_close(c->cd),e=errno;errno=old;
    if(!rc)c->token=0;
    pthread_mutex_unlock(&lock);return rc?fail(err(e)):0;
}

/* Calendar conversion shares the same immutable C locale as numeric _l.
 * TZ is the real host timezone. The caller must serialize TZ mutations. */
_Static_assert(sizeof(time_t)==8,"LP64 time_t required");
struct nvg_tm *nvg_localtime_r(const int64_t *seconds,struct nvg_tm *out){
    if(!seconds||!out){fail(14);return NULL;}
    time_t t=(time_t)*seconds;
    struct tm n={0};
    int saved=errno;errno=0;
    struct tm *v=localtime_r(&t,&n);int e=errno;errno=saved;
    if(!v){fail(e==EOVERFLOW?75:e?err(e):75);return NULL;}
    struct nvg_tm g={n.tm_sec,n.tm_min,n.tm_hour,n.tm_mday,n.tm_mon,n.tm_year,
        n.tm_wday,n.tm_yday,n.tm_isdst,0,n.tm_gmtoff,n.tm_zone};
    memcpy(out,&g,sizeof(g));return out;
}
static _Thread_local struct nvg_tm local_result;
struct nvg_tm *nvg_localtime(const int64_t *seconds){
    return nvg_localtime_r(seconds,&local_result);
}
static int calendar_native(const struct nvg_tm *g,struct tm *n){
    if(!g)return fail(14);
    memset(n,0,sizeof(*n));
    n->tm_sec=g->sec;n->tm_min=g->min;n->tm_hour=g->hour;
    n->tm_mday=g->mday;n->tm_mon=g->mon;n->tm_year=g->year;
    n->tm_wday=g->wday;n->tm_yday=g->yday;n->tm_isdst=g->isdst;
    n->tm_gmtoff=(long)g->gmtoff;n->tm_zone=(char*)g->zone;
    return 0;
}
/* mktime normalizes the caller's tm in place, as glibc does; difftime is plain arithmetic on 64-bit time_t. */
int64_t nvg_mktime(struct nvg_tm *g){
    struct tm n;if(calendar_native(g,&n))return -1;
    int saved=errno;time_t t=mktime(&n);errno=saved;
    if(t==(time_t)-1){fail(75);return -1;}
    struct nvg_tm r={n.tm_sec,n.tm_min,n.tm_hour,n.tm_mday,n.tm_mon,n.tm_year,n.tm_wday,n.tm_yday,n.tm_isdst,0,n.tm_gmtoff,n.tm_zone};
    memcpy(g,&r,sizeof(r));return (int64_t)t;
}
double nvg_difftime(int64_t a,int64_t b){return (double)a-(double)b;}
/* Restrict to reviewed portable C-locale specifiers; GNU extensions and
 * modifiers (including %s, %:z, %-d) require dedicated semantic tests. */
static int format_ok(const char *f){
    if(!f)return fail(14);
    while(*f){
        if(*f++!='%')continue;
        if(!*f||!strchr("aAbBcCdDeFgGhHIjmMnprRStTuUVwWxXyYzZ%",*f))return fail(95);
        f++;
    }
    return 0;
}
static size_t format_time(char *out,size_t n,const char *f,const struct nvg_tm *g){
    if(n&&!out){fail(14);return 0;}
    if(!n)return 0;
    struct tm v;
    if(format_ok(f)||calendar_native(g,&v))return 0;
    locale_t l=native_c();if(!l)return 0;
    int saved=errno;size_t rc=strftime_l(out,n,f,&v,l);errno=saved;return rc;
}
size_t nvg_strftime(char *out,size_t n,const char *f,const struct nvg_tm *g){
    return format_time(out,n,f,g);
}
size_t nvg___strftime_l(char *out,size_t n,const char *f,const struct nvg_tm *g,void *l){
    return check(l)?format_time(out,n,f,g):0;
}
size_t nvg___wcsftime_l(wchar_t *out,size_t n,const wchar_t *f,const struct nvg_tm *g,void *l){
    if(!check(l))return 0;
    if(!f||(n&&!out)){fail(14);return 0;}
    if(!n)return 0;
    struct tm v;if(calendar_native(g,&v))return 0;
    for(const wchar_t *p=f;*p;p++){
        if(*p!=L'%')continue;
        ++p;
        if(!*p||!wcschr(L"aAbBcCdDeFgGhHIjmMnprRStTuUVwWxXyYzZ%",*p)){fail(95);return 0;}
    }
    locale_t c=native_c();if(!c)return 0;
    int saved=errno;size_t rc=wcsftime_l(out,n,f,&v,c);errno=saved;return rc;
}

/* ---------- Stage 149: NGX core and DLSS snippet (optional modules 35, 36) ----------
 * glibc's per-thread ctype table pointers. Only the C locale exists, so every thread's
 * pointers name the same immutable tables the locale object exposes. */
static _Thread_local const uint16_t *ctype_b_tls;
static _Thread_local const int32_t *ctype_lower_tls,*ctype_upper_tls;
static int ctype_ready(void){
    if(!native_c())return 0;
    ctype_b_tls=c_locale.ctype_b;ctype_lower_tls=c_locale.ctype_tolower;ctype_upper_tls=c_locale.ctype_toupper;
    return 1;
}
/* glibc never returns NULL here; a host that cannot build the C locale has nothing honest to give */
static void ctype_fatal(void){fputs("NVG_OPTIONAL_FATAL C locale tables unavailable\n",stderr);fflush(stderr);abort();}
const uint16_t **nvg___ctype_b_loc(void){if(!ctype_b_tls&&!ctype_ready())ctype_fatal();return &ctype_b_tls;}
const int32_t **nvg___ctype_tolower_loc(void){if(!ctype_lower_tls&&!ctype_ready())ctype_fatal();return &ctype_lower_tls;}
const int32_t **nvg___ctype_toupper_loc(void){if(!ctype_upper_tls&&!ctype_ready())ctype_fatal();return &ctype_upper_tls;}
/* gettext with no message catalog bound (and LC_MESSAGES C) returns its argument */
char *nvg_gettext(const char *msgid){return (char*)msgid;}
/* glibc gmtime: UTC, tm_zone "GMT" (Darwin says "UTC"), result in storage the next call reuses */
static _Thread_local struct nvg_tm gm_result;
struct nvg_tm *nvg_gmtime_r(const int64_t *seconds,struct nvg_tm *out){
    if(!seconds||!out){fail(14);return NULL;}
    time_t t=(time_t)*seconds;struct tm n={0};
    int saved=errno;errno=0;struct tm *v=gmtime_r(&t,&n);int e=errno;errno=saved;
    if(!v){fail(e==EOVERFLOW?75:e?err(e):75);return NULL;}
    struct nvg_tm g={n.tm_sec,n.tm_min,n.tm_hour,n.tm_mday,n.tm_mon,n.tm_year,n.tm_wday,n.tm_yday,0,0,0,"GMT"};
    memcpy(out,&g,sizeof g);return out;
}
struct nvg_tm *nvg_gmtime(const int64_t *seconds){
    if(!seconds){fail(14);return NULL;}
    time_t t=(time_t)*seconds;struct tm n={0};
    int saved=errno;errno=0;struct tm *v=gmtime_r(&t,&n);int e=errno;errno=saved;
    if(!v){fail(e==EOVERFLOW?75:e?err(e):75);return NULL;}
    struct nvg_tm g={n.tm_sec,n.tm_min,n.tm_hour,n.tm_mday,n.tm_mon,n.tm_year,n.tm_wday,n.tm_yday,0,0,0,"GMT"};
    memcpy(&gm_result,&g,sizeof g);return &gm_result;
}
/* wide strings: Linux and Darwin x86-64 share a 4-byte signed wchar_t, so these are plain copies */
void *nvg_malloc(size_t);
wchar_t *nvg_wcsdup(const wchar_t *s){
    size_t n=wcslen(s)+1;
    if(n>SIZE_MAX/sizeof(wchar_t)){fail(12);return NULL;}
    wchar_t *d=nvg_malloc(n*sizeof(wchar_t));
    if(d)memcpy(d,s,n*sizeof(wchar_t));
    return d;
}
/* C locale case folding is ASCII only (same rule as nvg___towlower_l) */
int nvg_wcsncasecmp(const wchar_t *a,const wchar_t *b,size_t n){
    for(size_t i=0;i<n;i++){
        uint32_t x=(uint32_t)a[i],y=(uint32_t)b[i];
        if(between(x,'A','Z'))x+=32;
        if(between(y,'A','Z'))y+=32;
        if(x!=y)return (int)(x-y);   /* glibc: the difference of the folded wint_t values */
        if(!x)return 0;
    }
    return 0;
}
size_t nvg_mbstowcs(wchar_t *out,const char *s,size_t n){
    const char *p=s;return nvg_mbsnrtowcs(out,&p,SIZE_MAX,n,NULL);
}
size_t nvg_wcsrtombs(char *out,const wchar_t **src,size_t n,void *state){
    return nvg_wcsnrtombs(out,src,SIZE_MAX,n,state);
}
/* glibc timegm: normalizes the fields like mktime but in UTC; tm_zone becomes "GMT" */
int64_t nvg_timegm(struct nvg_tm *g){
    struct tm n;
    if(calendar_native(g,&n))return -1;
    n.tm_isdst=0;
    int saved=errno;errno=0;time_t t=timegm(&n);int e=errno;errno=saved;
    if(t==(time_t)-1&&e){fail(e==EOVERFLOW?75:err(e));return -1;}
    struct nvg_tm r={n.tm_sec,n.tm_min,n.tm_hour,n.tm_mday,n.tm_mon,n.tm_year,n.tm_wday,n.tm_yday,0,0,0,"GMT"};
    memcpy(g,&r,sizeof r);return (int64_t)t;
}
