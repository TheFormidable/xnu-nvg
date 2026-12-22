#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include "../calendar_abi.h"
#include <assert.h>
#include <time.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
int *nvg_errno_location(void);
void *nvg___newlocale(int,const char *,void *);
int main(void){
    int *e=nvg_errno_location();int64_t seconds=1704067200;
    struct {uint64_t before;struct nvg_tm tm;uint64_t after;} g={.before=123,.after=456};
    time_t t=(time_t)seconds;struct tm host;
    *e=77;
    assert(localtime_r(&t,&host));
    assert(nvg_localtime_r(&seconds,&g.tm)==&g.tm);
    assert(g.before==123&&g.after==456&&*e==77);
    assert(g.tm.year==host.tm_year&&g.tm.mon==host.tm_mon&&g.tm.mday==host.tm_mday);
    assert(g.tm.hour==host.tm_hour&&g.tm.min==host.tm_min&&g.tm.sec==host.tm_sec);
    assert(g.tm.isdst==host.tm_isdst&&g.tm.gmtoff==host.tm_gmtoff);
    assert(g.tm.zone&&host.tm_zone&&!strcmp(g.tm.zone,host.tm_zone));
    assert(nvg_localtime(&seconds)->gmtoff==host.tm_gmtoff);
    struct nvg_tm fixed={.year=124,.mon=1,.mday=29,.hour=12,.min=34,.sec=56,
        .wday=4,.yday=59,.isdst=0,.gmtoff=0,.zone="UTC"};
    char b[80]={0};wchar_t w[80]={0};
    const char *expected="2024-02-29 12:34:56 Thu";
    const char *fmt="%Y-%m-%d %H:%M:%S %a";
    void *l=nvg___newlocale(0x1fbf,"C",NULL);assert(l);
    assert(nvg_strftime(b,sizeof(b),fmt,&fixed)==strlen(expected)&&!strcmp(b,expected));
    assert(nvg___strftime_l(b,sizeof(b),fmt,&fixed,l)==strlen(expected)&&!strcmp(b,expected));
    assert(nvg___wcsftime_l(w,80,L"%Y-%m-%d %H:%M:%S %a",&fixed,l)==strlen(expected));
    assert(!wcscmp(w,L"2024-02-29 12:34:56 Thu"));
    char small[3]={0,0,99};assert(!nvg_strftime(small,2,"%Y",&fixed)&&small[2]==99);
    assert(!nvg_strftime(b,sizeof(b),"%-d",&fixed)&&*e==95);
    assert(!nvg___strftime_l(b,sizeof(b),fmt,&fixed,NULL)&&*e==22);
    assert(!nvg_localtime_r(NULL,&g.tm)&&*e==14);
    {   /* mktime is localtime_r's inverse and normalizes in place; difftime is the plain difference */
        struct nvg_tm m;assert(nvg_localtime_r(&seconds,&m)==&m);
        assert(nvg_mktime(&m)==seconds);
        m.sec+=90;m.wday=m.yday=-1;assert(nvg_mktime(&m)==seconds+90&&m.sec>=0&&m.sec<60&&m.wday>=0&&m.yday>=0);
        assert(nvg_mktime(NULL)==-1&&*e==14);
        assert(nvg_difftime(seconds+90,seconds)==90.0);
    }
    puts("CALENDAR_ABI_FIXTURE PASS: Linux tm layout, native timezone, C locale formatting, wide output and bounds");
}
